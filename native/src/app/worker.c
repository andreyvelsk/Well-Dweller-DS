#include "common.h"
#include "app/backend.h"
#include "app/high_scan.h"
#include "app/worker.h"
#include "game/globals.h"
#include "game/map.h"
#include "game/markers.h"
#include "game/profile.h"
#include "platform/log.h"
#include "platform/net.h"
#include "protocol/json.h"
#include "protocol/messages.h"

static wd_anchor_ctx g_high_anchor_ctx;
static wd_map_cand g_high_map_ctx;
static wd_markers_scan_ctx g_high_markers_ctx;

static uint64_t fast_scan_resume_start(void) {
    uint64_t lim = wd_profile_current()->map_fast_scan_limit;
    return lim > 64 ? lim - 64 : lim;
}

static void reconnect_with_delay(char *connect_state_logged) {
    wd_net_close();
    strcpy(connect_state_logged, "init");
    Sleep(500);
}

DWORD WINAPI wd_worker_thread(LPVOID arg) {
    HMODULE self = (HMODULE)(uintptr_t)arg;
    Sleep(500);
    wd_log_init(self);
    wd_log_line("=== WINMM proxy %s loaded (pid=%lu, port env/default) ===",
                WD_DLL_VERSION, (unsigned long)GetCurrentProcessId());

    wd_profile_select();
    if (!wd_map_init() || !wd_map_cand_init(&g_high_map_ctx)) {
        wd_log_line("initialization failed: map buffers could not be allocated");
        return 0;
    }

    uint16_t port = WD_DEFAULT_PORT;
    char env_port[32];
    DWORD np = GetEnvironmentVariableA("DROIDDECK_COMPANION_PORT", env_port, sizeof(env_port));
    if (np > 0 && np < sizeof(env_port)) {
        int p = atoi(env_port);
        if (p > 0 && p < 65536) port = (uint16_t)p;
    }
    char token[256];
    DWORD nt = GetEnvironmentVariableA("DROIDDECK_COMPANION_TOKEN", token, sizeof(token));
    int have_token = (nt > 0 && nt < sizeof(token));
    if (have_token) {
        while (nt > 0 && (token[nt - 1] == '\n' || token[nt - 1] == '\r')) token[--nt] = 0;
    }
    wd_log_line("env: port=%u token=%s (len=%lu)", (unsigned)port,
                have_token ? "present" : "MISSING", (unsigned long)nt);

    if (!wd_net_startup()) wd_log_line("WSAStartup failed");

    wd_backend backend = {0, 0, 0};
    uint64_t anchor = 0;
    uint64_t last_anchor_try = 0;
    uint64_t last_map_try = 0;
    uint64_t last_invalid_poll = 0;
    uint64_t last_map_verify = 0;
    uint64_t last_ready_check = 0;
    uint64_t last_markers_try = 0;
    uint64_t last_markers_refresh = 0;
    uint64_t last_snapshot_resend = 0;
    int map_verify_attempts = 0;
    int anchor_settled_at = 0;
    char connect_state_logged[16] = "init";

    for (;;) {
        uint64_t tick_start = GetTickCount64();
        uint64_t now = tick_start;
        if (!wd_net_active()) {
            if (wd_net_connect(port)) {
                if (have_token) {
                    char tokline[300];
                    _snprintf(tokline, sizeof(tokline), "%s\n", token);
                    if (wd_net_send(tokline, strlen(tokline))) {
                        wd_log_line("connected to 127.0.0.1:%u, token sent", (unsigned)port);
                        strcpy(connect_state_logged, "ok");
                        wd_msg_on_connected();
                        if (!wd_msg_maybe_hello(&backend)) {
                            wd_log_line("send hello failed; reconnecting");
                            wd_net_close();
                            continue;
                        }
                        if (wd_map_scanned() && !wd_msg_send_map()) {
                            wd_log_line("resend map failed; reconnecting");
                            wd_net_close();
                            continue;
                        }
                    } else {
                        wd_log_line("connected but token send failed");
                        wd_net_close();
                    }
                } else {
                    wd_log_line("connected to 127.0.0.1:%u but token env is missing; closing",
                                (unsigned)port);
                    wd_net_close();
                }
            } else {
                if (strcmp(connect_state_logged, "wait") != 0) {
                    wd_log_line("waiting for DroidDeck listener on 127.0.0.1:%u", (unsigned)port);
                    strcpy(connect_state_logged, "wait");
                }
                Sleep(500);
                continue;
            }
        }

        if (!wd_net_alive()) {
            wd_log_line("connection closed by peer");
            reconnect_with_delay(connect_state_logged);
            continue;
        }

        wd_high_job_kind done = wd_high_scan_collect();
        if (done == WD_HIGH_JOB_ANCHOR) {
            last_anchor_try = now;
            if (!backend.anchor_found && g_high_anchor_ctx.found) {
                anchor = g_high_anchor_ctx.addr;
                backend.anchor_found = 1;
                last_ready_check = 0;
                wd_log_line("globals anchor=0x%llx (full scan)", (unsigned long long)anchor);
            } else if (!backend.anchor_found) {
                wd_log_line("globals anchor not found in full scan");
            }
        } else if (done == WD_HIGH_JOB_MAP) {
            last_map_try = now;
            if (!wd_map_scanned() && g_high_map_ctx.found) {
                if (wd_map_adopt(&g_high_map_ctx, "scan-full")) {
                    last_map_verify = GetTickCount64();
                    map_verify_attempts = 0;
                    if (!wd_msg_send_map()) {
                        wd_log_line("send map failed; reconnecting");
                        reconnect_with_delay(connect_state_logged);
                        continue;
                    }
                }
            } else if (!wd_map_scanned()) {
                wd_log_line("map_full not found in full scan");
            }
        } else if (done == WD_HIGH_JOB_MARKERS) {
            last_markers_try = now;
            if (!wd_markers_found() && g_high_markers_ctx.found &&
                wd_markers_accept(&g_high_markers_ctx)) {
                int mr = wd_msg_poll_markers();
                if (mr == 0) {
                    wd_log_line("send markers failed; reconnecting");
                    reconnect_with_delay(connect_state_logged);
                    continue;
                } else if (mr < 0) {
                    wd_log_line("markers table became invalid right after full discover");
                    wd_markers_mark_invalid();
                }
            } else if (!wd_markers_found()) {
                wd_log_line("markers table not found in full scan");
            }
        }

        if (!backend.anchor_found && now - last_anchor_try >= 2000 && !wd_high_scan_active()) {
            last_anchor_try = now;
            anchor = wd_globals_locate_low();
            if (anchor) {
                backend.anchor_found = 1;
                last_ready_check = 0;
                wd_log_line("globals anchor=0x%llx", (unsigned long long)anchor);
            } else {
                if (strcmp(connect_state_logged, "noanchor") != 0) {
                    wd_log_line("globals anchor not found yet");
                    strcpy(connect_state_logged, "noanchor");
                }
                uint8_t sig[8];
                uint64_t sigv = wd_profile_current()->globals_sig_value;
                memcpy(sig, &sigv, sizeof(sig));
                if (wd_profile_current()->map_allow_full_scan) {
                    g_high_anchor_ctx.addr = 0;
                    g_high_anchor_ctx.found = 0;
                    if (wd_high_scan_start(WD_HIGH_JOB_ANCHOR, sig, sizeof(sig),
                                           fast_scan_resume_start(), wd_globals_anchor_cb,
                                           &g_high_anchor_ctx)) {
                        wd_log_line("starting background full scan for globals anchor");
                    }
                }
            }
        }

        if (backend.anchor_found && !backend.game_ready && now - last_ready_check >= 500) {
            last_ready_check = now;
            char rroom[40];
            if (wd_globals_state_ready(anchor, rroom, sizeof(rroom))) {
                backend.game_ready = 1;
                backend.new_game_mode = (rroom[0] == 0);
                anchor_settled_at = (int)(GetTickCount64() + 3000);
                last_map_try = 0;
                last_snapshot_resend = now;
                wd_log_line("game ready: saved_room=%s", rroom[0] ? rroom : "(new game)");
            }
        }

        if (!wd_map_scanned()) {
            if (backend.game_ready && (int)GetTickCount64() >= anchor_settled_at &&
                now - last_map_try >= 2000 && !wd_high_scan_active()) {
                last_map_try = now;
                wd_map_cand mc;
                if (wd_map_cand_init(&mc)) {
                    if (wd_map_find_best(&mc)) {
                        if (wd_map_adopt(&mc, "scan")) {
                            last_map_verify = GetTickCount64();
                            map_verify_attempts = 0;
                            wd_map_cand_free(&mc);
                            if (!wd_msg_send_map()) {
                                wd_log_line("send map failed; reconnecting");
                                reconnect_with_delay(connect_state_logged);
                                continue;
                            }
                        }
                    } else {
                        if (strcmp(connect_state_logged, "nomap") != 0) {
                            wd_log_line("map_full not found in fast range; starting background full scan");
                            strcpy(connect_state_logged, "nomap");
                        }
                        if (wd_profile_current()->map_allow_full_scan) {
                            wd_map_cand_reset(&g_high_map_ctx);
                            uint32_t len_pat = wd_map_length();
                            wd_high_scan_start(WD_HIGH_JOB_MAP, (const uint8_t *)&len_pat,
                                               sizeof(len_pat), fast_scan_resume_start(),
                                               wd_map_cand_cb, &g_high_map_ctx);
                        }
                    }
                    wd_map_cand_free(&mc);
                } else {
                    wd_log_line("map scan skipped: out of memory");
                }
            }
        } else {
            /* If the first scan landed on a save snapshot (rc=1) before the
             * live string (rc=2) existed, verify a few times and switch to
             * the better candidate (live 0/1/2 string changes when it moves). */
            int skip_poll = 0;
            if (wd_map_rc() < 2 && map_verify_attempts < 10 && now - last_map_verify >= 2000) {
                last_map_verify = now;
                map_verify_attempts++;
                wd_map_cand mc;
                if (wd_map_cand_init(&mc)) {
                    if (wd_map_find_best(&mc)) {
                        int better = (mc.desc != wd_map_desc() ||
                                      mc.rc > (uint32_t)wd_map_rc() || mc.nz > wd_map_nz());
                        wd_log_line("map verify #%d: best desc=0x%llx rc=%u nz=%d (current 0x%llx rc=%u) better=%d",
                                    map_verify_attempts, (unsigned long long)mc.desc,
                                    (unsigned)mc.rc, mc.nz, (unsigned long long)wd_map_desc(),
                                    (unsigned)wd_map_rc(), better);
                        if (better && wd_map_adopt(&mc, "verify")) {
                            wd_map_cand_free(&mc);
                            if (!wd_msg_send_map()) {
                                wd_log_line("send map failed; reconnecting");
                                reconnect_with_delay(connect_state_logged);
                                continue;
                            }
                            skip_poll = 1;
                        }
                    }
                    wd_map_cand_free(&mc);
                }
            }
            if (!skip_poll) {
                int r = wd_map_poll();
                if (r == 1) {
                    wd_log_line("map changed: rev=%d nz=%d desc=0x%llx hash=%016llx",
                                wd_map_rev(), wd_map_nz(), (unsigned long long)wd_map_desc(),
                                (unsigned long long)wd_fnv1a64(wd_map_data(), wd_map_length()));
                    if (!wd_msg_send_map()) {
                        wd_log_line("send map failed; reconnecting");
                        reconnect_with_delay(connect_state_logged);
                        continue;
                    }
                } else if (r < 0) {
                    if (now - last_invalid_poll >= 2000) {
                        last_invalid_poll = now;
                        wd_log_line("map slots invalid; rescanning");
                        wd_map_mark_unscanned();
                        last_map_try = 0;
                    }
                }
            }
        }

        if (backend.game_ready && wd_profile_current()->markers_enabled && !backend.new_game_mode) {
            if (!wd_markers_found()) {
                if ((int)GetTickCount64() >= anchor_settled_at &&
                    now - last_markers_try >= 5000 && !wd_high_scan_active()) {
                    last_markers_try = now;
                    if (wd_markers_discover()) {
                        int mr = wd_msg_poll_markers();
                        if (mr == 0) {
                            wd_log_line("send markers failed; reconnecting");
                            reconnect_with_delay(connect_state_logged);
                            continue;
                        } else if (mr < 0) {
                            wd_log_line("markers table became invalid right after discover");
                            wd_markers_mark_invalid();
                        }
                    } else if (wd_profile_current()->map_allow_full_scan) {
                        if (strcmp(connect_state_logged, "nomarkers") != 0) {
                            wd_log_line("markers table not found in fast range; starting background full scan");
                            strcpy(connect_state_logged, "nomarkers");
                        }
                        memset(&g_high_markers_ctx, 0, sizeof(g_high_markers_ctx));
                        uint8_t magic_pat[4];
                        wd_markers_pattern(magic_pat);
                        wd_high_scan_start(WD_HIGH_JOB_MARKERS, magic_pat, sizeof(magic_pat),
                                           fast_scan_resume_start(), wd_markers_magic_cb,
                                           &g_high_markers_ctx);
                    } else if (strcmp(connect_state_logged, "nomarkers") != 0) {
                        wd_log_line("markers table not found in fast range");
                        strcpy(connect_state_logged, "nomarkers");
                    }
                }
            } else {
                if (now - last_markers_refresh >= 1000) {
                    last_markers_refresh = now;
                    wd_markers_refresh();
                }
                int mr = wd_msg_poll_markers();
                if (mr == 0) {
                    wd_log_line("send markers failed; reconnecting");
                    reconnect_with_delay(connect_state_logged);
                    continue;
                } else if (mr < 0) {
                    wd_log_line("markers table invalid; rediscovering");
                    wd_markers_mark_invalid();
                    last_markers_try = 0;
                    last_markers_refresh = 0;
                }
            }
        }

        /* The DroidDeck bridge keeps the game TCP link open across a
         * WebView reload, so periodically refresh the cached snapshots; a
         * reloaded page recovers without a game restart or reconnect. */
        if (backend.game_ready && now >= last_snapshot_resend &&
            now - last_snapshot_resend >= 5000) {
            last_snapshot_resend = now;
            if (wd_map_scanned() && !wd_msg_send_map()) {
                wd_log_line("resend map failed; reconnecting");
                reconnect_with_delay(connect_state_logged);
                continue;
            }
            if (wd_markers_found()) wd_msg_mark_markers_unsent();
            wd_msg_force_hello();
        }

        if (!wd_msg_maybe_hello(&backend)) {
            wd_log_line("send hello failed; reconnecting");
            reconnect_with_delay(connect_state_logged);
            continue;
        }

        if (backend.anchor_found) {
            if (!wd_msg_send_state(anchor)) {
                wd_log_line("send state failed; reconnecting");
                reconnect_with_delay(connect_state_logged);
                continue;
            }
        }

        uint64_t elapsed = GetTickCount64() - tick_start;
        if (elapsed < 200) Sleep((DWORD)(200 - elapsed));
        else Sleep(10);
    }
    return 0;
}
