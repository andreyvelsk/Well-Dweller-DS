#!/usr/bin/env python3
"""Generate native/wd_profiles.h from native/profiles/*.json.

Run manually or via native/build.sh. The generated header embeds build
profiles into WINMM.dll so the backend can select one at runtime by the
game executable's SHA-256.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

MAX_ANCHOR_CHECKS = 8
MAX_ANCHOR_BLOB = 1024


def fail(msg: str) -> "None":
    raise SystemExit(f"profile error: {msg}")


def parse_int(value, what: str) -> int:
    if isinstance(value, bool):
        fail(f"{what}: boolean is not an integer")
    if isinstance(value, int):
        return value
    if isinstance(value, str):
        try:
            return int(value, 0)
        except ValueError:
            pass
    fail(f"{what}: invalid integer {value!r}")


def parse_hex_bytes(value, what: str) -> list[int]:
    if value is None:
        return []
    if not isinstance(value, str) or not re.fullmatch(r"[0-9a-fA-F]{64}", value):
        fail(f"{what}: expected 64 hex characters")
    return [int(value[i:i + 2], 16) for i in range(0, 64, 2)]


def c_str(value: str) -> str:
    value = str(value)
    out = []
    for ch in value:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        elif ord(ch) < 32 or ord(ch) > 126:
            fail(f"unsupported character in string {value!r}")
        else:
            out.append(ch)
    return '"' + "".join(out) + '"'


def validate_profile(raw: dict, path: Path) -> dict:
    where = path.name
    for key in ("id", "display_name", "game_version", "game_build"):
        if not isinstance(raw.get(key), str) or not raw[key]:
            fail(f"{where}: missing string {key}")
        if any(ord(ch) < 32 or ch in '"\\' for ch in raw[key]):
            fail(f"{where}.{key}: control characters, quotes and backslashes are not allowed")
    pid = raw["id"]
    if not re.fullmatch(r"[A-Za-z0-9._-]+", pid):
        fail(f"{where}: id may contain only letters, digits, '.', '_' and '-'")

    match = raw.get("match") or {}
    sha = parse_hex_bytes(match.get("exe_sha256"), f"{where}.match.exe_sha256")
    size = parse_int(match.get("exe_size", 0), f"{where}.match.exe_size")
    if size < 0:
        fail(f"{where}.match.exe_size must be >= 0")
    is_default = bool(match.get("default", False))
    if sha and size == 0:
        fail(f"{where}.match: exe_size is required when exe_sha256 is set")
    if size and not sha:
        fail(f"{where}.match: exe_sha256 is required when exe_size is set")

    player = raw.get("player") or {}
    base = player.get("base", "absolute")
    if base not in ("absolute", "image"):
        fail(f"{where}.player.base must be 'absolute' or 'image'")
    player_x = parse_int(player.get("x"), f"{where}.player.x")
    player_y = parse_int(player.get("y"), f"{where}.player.y")

    glob = raw.get("globals") or {}
    sig_off = parse_int(glob.get("signature_offset", 0), f"{where}.globals.signature_offset")
    if sig_off < 0:
        fail(f"{where}.globals.signature_offset must be >= 0")
    sig_val = parse_int(glob.get("signature_value"), f"{where}.globals.signature_value")
    checks_in = glob.get("anchor_checks") or []
    if len(checks_in) > MAX_ANCHOR_CHECKS:
        fail(f"{where}.globals.anchor_checks: at most {MAX_ANCHOR_CHECKS} allowed")
    checks = []
    for i, item in enumerate(checks_in):
        off = parse_int(item.get("offset"), f"{where}.globals.anchor_checks[{i}].offset")
        val = parse_int(item.get("value"), f"{where}.globals.anchor_checks[{i}].value")
        checks.append((off, val))
    blob_len = max([sig_off + 8] + [off + 8 for off, _ in checks])
    if blob_len <= 0 or blob_len > MAX_ANCHOR_BLOB:
        fail(f"{where}.globals: anchor blob length {blob_len} out of range")
    for off, _ in checks:
        if off < 0:
            fail(f"{where}.globals.anchor_checks: negative offset {off}")

    read_start = parse_int(glob.get("read_start"), f"{where}.globals.read_start")
    read_length = parse_int(glob.get("read_length"), f"{where}.globals.read_length")
    if read_length <= 0 or read_length > 4096:
        fail(f"{where}.globals.read_length out of range")
    offsets = {}
    for name in ("currency_offset", "gametime_offset", "saved_room_offset",
                 "origin_y_offset", "origin_x_offset", "clamped_y_offset", "clamped_x_offset"):
        off = parse_int(glob.get(name), f"{where}.globals.{name}")
        width = 16 if name == "saved_room_offset" else 8
        if off < read_start or off + width > read_start + read_length:
            fail(f"{where}.globals.{name} ({off}) outside read span")
        offsets[name] = off

    map_cfg = raw.get("map") or {}
    map_len = parse_int(map_cfg.get("len"), f"{where}.map.len")
    map_cols = parse_int(map_cfg.get("columns"), f"{where}.map.columns")
    fast_limit = parse_int(map_cfg.get("fast_scan_limit", "0x60000000"), f"{where}.map.fast_scan_limit")
    allow_full_scan = bool(map_cfg.get("allow_full_scan", False))
    if map_len <= 0 or map_len > 1048576:
        fail(f"{where}.map.len out of range")
    if map_cols <= 0 or map_cols > 4096:
        fail(f"{where}.map.columns out of range")
    if fast_limit <= 0 or fast_limit >= 0x7FFFFFFF0000:
        fail(f"{where}.map.fast_scan_limit out of range")

    markers = raw.get("markers") or {}
    markers_enabled = bool(markers.get("enabled", True))
    marker_magic = parse_int(markers.get("table_magic"), f"{where}.markers.table_magic")
    handle_offset = parse_int(markers.get("handle_offset"), f"{where}.markers.handle_offset")
    ds_maps_ptr_rva = parse_int(markers.get("ds_maps_ptr_rva"), f"{where}.markers.ds_maps_ptr_rva")
    data_offset = parse_int(markers.get("data_offset"), f"{where}.markers.data_offset")
    max_table = parse_int(markers.get("max_table_size"), f"{where}.markers.max_table_size")
    min_table = parse_int(markers.get("min_table_size"), f"{where}.markers.min_table_size")
    table_align = parse_int(markers.get("size_alignment"), f"{where}.markers.size_alignment")
    max_entries = parse_int(markers.get("max_entries"), f"{where}.markers.max_entries")
    if not (0 <= marker_magic <= 0xFFFFFFFF):
        fail(f"{where}.markers.table_magic out of range")
    if max_table <= 0 or max_table > 4 * 1024 * 1024:
        fail(f"{where}.markers.max_table_size out of range")
    if max_table % 16 != 0:
        fail(f"{where}.markers.max_table_size must be a multiple of 16")
    if min_table <= 0 or min_table > max_table or min_table % 16 != 0:
        fail(f"{where}.markers.min_table_size out of range")
    if table_align <= 0 or table_align > max_table or (table_align & (table_align - 1)) != 0:
        fail(f"{where}.markers.size_alignment must be a power of two")
    if max_entries <= 0 or max_entries > 4096:
        fail(f"{where}.markers.max_entries out of range")
    if handle_offset < read_start or handle_offset + 16 > read_start + read_length:
        fail(f"{where}.markers.handle_offset outside globals read span")
    if ds_maps_ptr_rva < 0x10000 or ds_maps_ptr_rva >= 0x100000000:
        fail(f"{where}.markers.ds_maps_ptr_rva out of range")
    if data_offset <= 0:
        fail(f"{where}.markers.data_offset must be positive")
    fids_in = markers.get("field_ids") or {}
    field_names = ("wave", "xpos", "xpos_zoom", "ypos", "ypos_zoom", "room",
                   "sprite_zoom", "destroy", "key", "sprite", "animate",
                   "animate_small", "image_index")
    field_ids = {}
    seen = {}
    for name in field_names:
        if name not in fids_in:
            fail(f"{where}.markers.field_ids.{name} is required")
        val = parse_int(fids_in[name], f"{where}.markers.field_ids.{name}")
        if val <= 0 or val > 0xFFFFFFFF:
            fail(f"{where}.markers.field_ids.{name} out of range")
        if val in seen:
            fail(f"{where}.markers.field_ids: {name} duplicates {seen[val]}")
        seen[val] = name
        field_ids[name] = val

    ft_raw = raw.get("fast_travel")
    ft = {
        "enabled": 0,
        "cinstance_vtable_rva": 0,
        "tel_room_var_rva": 0,
        "load_text_var_rva": 0,
        "alarm_offset": 0,
        "alarm_index": 0,
        "alarm_value": 0,
        "scan_limit": 0,
        "hash_ptr_offset": 0,
        "hash_mask_offset": 0,
        "hash_entries_offset": 0,
        "hash_max_entries": 0,
    }
    if ft_raw is not None:
        if not isinstance(ft_raw, dict):
            fail(f"{where}.fast_travel: object expected")
        ft_enabled = bool(ft_raw.get("enabled", False))
        vtable_rva = parse_int(ft_raw.get("cinstance_vtable_rva"),
                               f"{where}.fast_travel.cinstance_vtable_rva")
        tel_rva = parse_int(ft_raw.get("tel_room_var_rva"),
                            f"{where}.fast_travel.tel_room_var_rva")
        load_rva = parse_int(ft_raw.get("load_text_var_rva"),
                             f"{where}.fast_travel.load_text_var_rva")
        for label, rva in (("cinstance_vtable_rva", vtable_rva),
                           ("tel_room_var_rva", tel_rva),
                           ("load_text_var_rva", load_rva)):
            if rva < 0x10000 or rva >= 0x100000000:
                fail(f"{where}.fast_travel.{label} out of range")
        alarm_offset = parse_int(ft_raw.get("alarm_offset"),
                                 f"{where}.fast_travel.alarm_offset")
        alarm_index = parse_int(ft_raw.get("alarm_index"),
                                f"{where}.fast_travel.alarm_index")
        alarm_value = parse_int(ft_raw.get("alarm_value"),
                                f"{where}.fast_travel.alarm_value")
        if alarm_offset < 0 or alarm_offset > 0x2000:
            fail(f"{where}.fast_travel.alarm_offset out of range")
        if alarm_index < 0 or alarm_index > 11:
            fail(f"{where}.fast_travel.alarm_index must be 0..11")
        if alarm_value < 0 or alarm_value > 1000000:
            fail(f"{where}.fast_travel.alarm_value out of range")
        scan_limit = parse_int(ft_raw.get("scan_limit", "0x60000000"),
                               f"{where}.fast_travel.scan_limit")
        if scan_limit <= 0 or scan_limit >= 0x7FFFFFFF0000:
            fail(f"{where}.fast_travel.scan_limit out of range")
        hash_ptr_offset = parse_int(ft_raw.get("hash_ptr_offset"),
                                    f"{where}.fast_travel.hash_ptr_offset")
        hash_mask_offset = parse_int(ft_raw.get("hash_mask_offset"),
                                     f"{where}.fast_travel.hash_mask_offset")
        hash_entries_offset = parse_int(ft_raw.get("hash_entries_offset"),
                                        f"{where}.fast_travel.hash_entries_offset")
        for label, off in (("hash_ptr_offset", hash_ptr_offset),
                           ("hash_mask_offset", hash_mask_offset),
                           ("hash_entries_offset", hash_entries_offset)):
            if off < 0 or off > 0x100:
                fail(f"{where}.fast_travel.{label} out of range")
        hash_max_entries = parse_int(ft_raw.get("hash_max_entries"),
                                     f"{where}.fast_travel.hash_max_entries")
        if hash_max_entries < 16 or hash_max_entries > 65536:
            fail(f"{where}.fast_travel.hash_max_entries out of range")
        ft = {
            "enabled": 1 if ft_enabled else 0,
            "cinstance_vtable_rva": vtable_rva,
            "tel_room_var_rva": tel_rva,
            "load_text_var_rva": load_rva,
            "alarm_offset": alarm_offset,
            "alarm_index": alarm_index,
            "alarm_value": alarm_value,
            "scan_limit": scan_limit,
            "hash_ptr_offset": hash_ptr_offset,
            "hash_mask_offset": hash_mask_offset,
            "hash_entries_offset": hash_entries_offset,
            "hash_max_entries": hash_max_entries,
        }

    return {
        "id": pid,
        "display_name": raw["display_name"],
        "game_version": raw["game_version"],
        "game_build": raw["game_build"],
        "sha": sha,
        "size": size,
        "is_default": is_default,
        "player_base": 1 if base == "image" else 0,
        "player_x": player_x,
        "player_y": player_y,
        "sig_off": sig_off,
        "sig_val": sig_val,
        "checks": checks,
        "blob_len": blob_len,
        "read_start": read_start,
        "read_length": read_length,
        "offsets": offsets,
        "map_len": map_len,
        "map_cols": map_cols,
        "fast_limit": fast_limit,
        "allow_full_scan": allow_full_scan,
        "markers_enabled": markers_enabled,
        "marker_magic": marker_magic,
        "handle_offset": handle_offset,
        "ds_maps_ptr_rva": ds_maps_ptr_rva,
        "data_offset": data_offset,
        "max_table": max_table,
        "min_table": min_table,
        "table_align": table_align,
        "max_entries": max_entries,
        "field_ids": field_ids,
        "fast_travel": ft,
    }


def emit_header(profiles: list[dict]) -> str:
    lines = [
        "/* Generated by native/gen_profiles.py from native/profiles JSON files. */",
        "/* Do not edit manually; update the JSON profile and rebuild. */",
        "#ifndef WD_PROFILES_H",
        "#define WD_PROFILES_H",
        "",
        "#include <stdint.h>",
        "",
        f"#define WD_PROFILE_MAX_ANCHOR_CHECKS {MAX_ANCHOR_CHECKS}",
        f"#define WD_PROFILE_MAX_ANCHOR_BLOB {MAX_ANCHOR_BLOB}",
        "#define WD_PLAYER_BASE_ABSOLUTE 0",
        "#define WD_PLAYER_BASE_IMAGE 1",
        "",
        "typedef struct {",
        "    int64_t offset;",
        "    uint64_t value;",
        "} wd_anchor_check;",
        "",
        "typedef struct {",
        "    const char *id;",
        "    const char *display_name;",
        "    const char *game_version;",
        "    const char *game_build;",
        "    int has_exe_sha256;",
        "    uint8_t exe_sha256[32];",
        "    uint64_t exe_size;",
        "    int is_default;",
        "    int player_base;",
        "    uint64_t player_x;",
        "    uint64_t player_y;",
        "    int64_t globals_sig_offset;",
        "    uint64_t globals_sig_value;",
        "    int globals_check_count;",
        "    wd_anchor_check globals_checks[WD_PROFILE_MAX_ANCHOR_CHECKS];",
        "    uint32_t globals_anchor_blob_len;",
        "    int64_t globals_read_start;",
        "    uint32_t globals_read_length;",
        "    int64_t globals_currency_offset;",
        "    int64_t globals_gametime_offset;",
        "    int64_t globals_saved_room_offset;",
        "    int64_t globals_origin_y_offset;",
        "    int64_t globals_origin_x_offset;",
        "    int64_t globals_clamped_y_offset;",
        "    int64_t globals_clamped_x_offset;",
        "    uint32_t map_len;",
        "    uint32_t map_columns;",
        "    uint64_t map_fast_scan_limit;",
        "    int map_allow_full_scan;",
        "    int markers_enabled;",
        "    uint32_t marker_table_magic;",
        "    int64_t marker_handle_offset;",
        "    uint64_t marker_ds_maps_ptr_rva;",
        "    int64_t marker_data_offset;",
        "    uint32_t marker_min_table_size;",
        "    uint32_t marker_max_table_size;",
        "    uint32_t marker_size_alignment;",
        "    uint32_t marker_max_entries;",
        "    uint32_t fid_wave;",
        "    uint32_t fid_xpos;",
        "    uint32_t fid_xpos_zoom;",
        "    uint32_t fid_ypos;",
        "    uint32_t fid_ypos_zoom;",
        "    uint32_t fid_room;",
        "    uint32_t fid_sprite_zoom;",
        "    uint32_t fid_destroy;",
        "    uint32_t fid_key;",
        "    uint32_t fid_sprite;",
        "    uint32_t fid_animate;",
        "    uint32_t fid_animate_small;",
        "    uint32_t fid_image_index;",
        "    int fast_travel_enabled;",
        "    uint64_t ft_cinstance_vtable_rva;",
        "    uint64_t ft_tel_room_var_rva;",
        "    uint64_t ft_load_text_var_rva;",
        "    int64_t ft_alarm_offset;",
        "    uint32_t ft_alarm_index;",
        "    int32_t ft_alarm_value;",
        "    uint64_t ft_scan_limit;",
        "    uint64_t ft_hash_ptr_offset;",
        "    uint64_t ft_hash_mask_offset;",
        "    uint64_t ft_hash_entries_offset;",
        "    uint32_t ft_hash_max_entries;",
        "} wd_profile;",
        "",
    ]
    if not profiles:
        fail("no profiles found")
    lines.append("static const wd_profile WD_PROFILES[] = {")
    for p in profiles:
        sha = p["sha"]
        sha_init = "{" + ", ".join(f"0x{b:02x}" for b in sha) + "}" if sha else "{0}"
        checks = p["checks"]
        checks_init = []
        for off, val in checks:
            checks_init.append(f"{{{off}LL, {val}ULL}}")
        while len(checks_init) < MAX_ANCHOR_CHECKS:
            checks_init.append("{0, 0}")
        offs = p["offsets"]
        fids = p["field_ids"]
        lines.extend([
            "    {",
            f"        {c_str(p['id'])},",
            f"        {c_str(p['display_name'])},",
            f"        {c_str(p['game_version'])},",
            f"        {c_str(p['game_build'])},",
            f"        {1 if sha else 0},",
            f"        {sha_init},",
            f"        {p['size']}ULL,",
            f"        {1 if p['is_default'] else 0},",
            f"        {p['player_base']},",
            f"        {p['player_x']}ULL,",
            f"        {p['player_y']}ULL,",
            f"        {p['sig_off']}LL,",
            f"        {p['sig_val']}ULL,",
            f"        {len(checks)},",
            f"        {{{', '.join(checks_init)}}},",
            f"        {p['blob_len']}U,",
            f"        {p['read_start']}LL,",
            f"        {p['read_length']}U,",
            f"        {offs['currency_offset']}LL,",
            f"        {offs['gametime_offset']}LL,",
            f"        {offs['saved_room_offset']}LL,",
            f"        {offs['origin_y_offset']}LL,",
            f"        {offs['origin_x_offset']}LL,",
            f"        {offs['clamped_y_offset']}LL,",
            f"        {offs['clamped_x_offset']}LL,",
            f"        {p['map_len']}U,",
            f"        {p['map_cols']}U,",
            f"        {p['fast_limit']}ULL,",
            f"        {1 if p['allow_full_scan'] else 0},",
            f"        {1 if p['markers_enabled'] else 0},",
            f"        {p['marker_magic']}U,",
            f"        {p['handle_offset']}LL,",
            f"        {p['ds_maps_ptr_rva']}ULL,",
            f"        {p['data_offset']}LL,",
            f"        {p['min_table']}U,",
            f"        {p['max_table']}U,",
            f"        {p['table_align']}U,",
            f"        {p['max_entries']}U,",
            f"        {fids['wave']}U,",
            f"        {fids['xpos']}U,",
            f"        {fids['xpos_zoom']}U,",
            f"        {fids['ypos']}U,",
            f"        {fids['ypos_zoom']}U,",
            f"        {fids['room']}U,",
            f"        {fids['sprite_zoom']}U,",
            f"        {fids['destroy']}U,",
            f"        {fids['key']}U,",
            f"        {fids['sprite']}U,",
            f"        {fids['animate']}U,",
            f"        {fids['animate_small']}U,",
            f"        {fids['image_index']}U,",
            f"        {1 if p['fast_travel']['enabled'] else 0},",
            f"        {p['fast_travel']['cinstance_vtable_rva']}ULL,",
            f"        {p['fast_travel']['tel_room_var_rva']}ULL,",
            f"        {p['fast_travel']['load_text_var_rva']}ULL,",
            f"        {p['fast_travel']['alarm_offset']}LL,",
            f"        {p['fast_travel']['alarm_index']}U,",
            f"        {p['fast_travel']['alarm_value']},",
            f"        {p['fast_travel']['scan_limit']}ULL,",
            f"        {p['fast_travel']['hash_ptr_offset']}ULL,",
            f"        {p['fast_travel']['hash_mask_offset']}ULL,",
            f"        {p['fast_travel']['hash_entries_offset']}ULL,",
            f"        {p['fast_travel']['hash_max_entries']}U,",
            "    },",
        ])
    lines.extend([
        "};",
        "",
        f"#define WD_PROFILES_COUNT ((int)(sizeof(WD_PROFILES) / sizeof(WD_PROFILES[0])))",
        "",
        "#endif",
        "",
    ])
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--profiles-dir", default=str(Path(__file__).with_name("profiles")))
    parser.add_argument("--output", default=str(Path(__file__).with_name("wd_profiles.h")))
    parser.add_argument("--check", action="store_true", help="validate only, do not write output")
    args = parser.parse_args()

    profiles_dir = Path(args.profiles_dir)
    if not profiles_dir.is_dir():
        fail(f"profiles directory not found: {profiles_dir}")
    paths = sorted(profiles_dir.glob("*.json"))
    loaded = []
    seen_ids = set()
    for path in paths:
        try:
            raw = json.loads(path.read_text(encoding="utf-8"))
        except Exception as exc:
            fail(f"{path.name}: {exc}")
        if not isinstance(raw, dict):
            fail(f"{path.name}: top-level JSON object expected")
        prof = validate_profile(raw, path)
        if prof["id"] in seen_ids:
            fail(f"{path.name}: duplicate id {prof['id']}")
        seen_ids.add(prof["id"])
        loaded.append(prof)
    defaults = [p["id"] for p in loaded if p["is_default"]]
    if len(defaults) > 1:
        fail(f"more than one default profile: {', '.join(defaults)}")
    if loaded and not defaults:
        fail("a default profile is required for builds without an exact hash match")

    text = emit_header(loaded)
    if args.check:
        print(f"profiles valid: {len(loaded)}")
        return 0
    out = Path(args.output)
    old = out.read_text(encoding="utf-8") if out.exists() else None
    if text != old:
        with open(out, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(text)
        print(f"wrote {out} ({len(loaded)} profile(s))")
    else:
        print(f"{out} up to date ({len(loaded)} profile(s))")
    return 0


if __name__ == "__main__":
    sys.exit(main())
