# Well Dweller backend — `WINMM.dll` proxy

`WINMM.dll` is the game-side backend of the Well Dweller Map DroidDeck
companion. It is an x86-64 Windows PE proxy DLL placed in the game folder by
the package (`install.files`) and loaded through `WINEDLLOVERRIDES=winmm=n,b`
(`install.env`).

On `DLL_PROCESS_ATTACH` it starts a worker thread that selects a memory-layout
profile for the running game executable, reads live state from the game
process's memory, and streams newline-delimited JSON to DroidDeck's listening
link.

Tested game build: **Well Dweller 1.0 (v. 9.30.2026)**, Windows build under
Wine/Proton. Memory offsets, signatures and field IDs are build-specific and
live in profiles under `native/profiles/`; see
[Profiles and game updates](#profiles-and-game-updates).

## Files

| Path | Purpose |
| --- | --- |
| `native/well_dweller_proxy.c` | Thin DLL entry point (`DllMain`, starts the worker thread). |
| `native/src/platform/` | Win32 layer: logging, memory reads/writes, pattern scanning, loopback sockets, line buffering, SHA-256, time. |
| `native/src/game/` | Game memory layer: profile selection, GML RValues, globals block, player filter, `map_full`, markers, fast travel. |
| `native/src/protocol/` | JSON helpers, page command parsing/dispatch and line builders for `hello`, `state`, `map`, `markers`, `travel_result`. |
| `native/src/app/` | Application layer: backend status, background full scans, worker loop. |
| `native/src/winmm_proxy.c` | The six real WinMM exports imported by `WellDweller.exe`. |
| `native/winmm_stubs.c` | Stub exports for the rest of the WinMM API so the DLL still loads if an updated game imports another entry point. |
| `native/profiles/*.json` | Per-game-build memory layout profiles. |
| `native/gen_profiles.py` | Validates `profiles/*.json` and generates `wd_profiles.h`. |
| `native/wd_profiles.h` | Generated C table of embedded profiles (committed for direct compilation). |
| `native/build.sh` | Generates profiles, cross-compiles `WINMM.dll` and copies it to `game/WINMM.dll`. |
| `native/WINMM.dll` | Local build output (git-ignored). |
| `game/WINMM.dll` | Package payload installed next to `WellDweller.exe`. Built from the source above. |
| `docs/PROTOCOL.md` | Wire protocol emitted by the DLL and consumed by the page. |

## Build

### Requirements

- `mingw-w64` cross-compiler for x86-64 Windows.
  - macOS (Homebrew): `brew install mingw-w64`
  - Debian/Ubuntu: `sudo apt install gcc-mingw-w64-x86-64`
- Python 3 (standard library only) to generate `wd_profiles.h`.
- A POSIX shell (`sh`).

### Build command

From anywhere in the repository:

```sh
sh native/build.sh
```

The script uses `x86_64-w64-mingw32-gcc` by default (override with
`MINGW_CC=/path/to/compiler`), runs `python3 gen_profiles.py`, and compiles:

```sh
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -shared -static-libgcc \
  -Wl,--no-insert-timestamp -I. -Isrc \
  -o native/WINMM.dll native/well_dweller_proxy.c \
  native/src/*/*.c native/src/winmm_proxy.c native/winmm_stubs.c -lws2_32
cp -f native/WINMM.dll game/WINMM.dll
```

Output:

- `native/wd_profiles.h` — regenerated embedded profile table.
- `native/WINMM.dll` — build artifact (ignored by git).
- `game/WINMM.dll` — the file packed into the `.ddcompanion` archive.

`game/WINMM.dll` is a git-ignored build artifact; build it with
`sh native/build.sh` before packing the package. After changing the C source
or a profile, rebuild it (which also regenerates `native/wd_profiles.h`, whose
updated copy is committed). Verify on a real game run if you change the source
or a profile.

## How the package loads it

`companion.json`:

```json
{
  "link": {
    "listen": "tcp://127.0.0.1:27341",
    "framing": "lines",
    "token": true
  },
  "install": {
    "files": [
      { "from": "game/WINMM.dll", "to": "WINMM.dll" }
    ],
    "env": {
      "WINEDLLOVERRIDES": "winmm=n,b"
    }
  }
}
```

When the package is enabled, DroidDeck:

1. copies `game/WINMM.dll` into the game's install folder as `WINMM.dll`;
2. sets `WINEDLLOVERRIDES=winmm=n,b` for the game launch, so Wine loads the
   proxy instead of its built-in `winmm`;
3. injects `DROIDDECK_COMPANION_TOKEN` and `DROIDDECK_COMPANION_PORT` into the
   game process environment;
4. listens on `127.0.0.1:27341` (lines framing) for the page bridge.

The game must be fully restarted after enabling, disabling or updating the
package: the running process does not reload the DLL or reread the
environment.

## Runtime behaviour

### WinMM exports

`WellDweller.exe` imports six functions from `WINMM.dll`; all six have real
implementations:

| Export | Behaviour |
| --- | --- |
| `timeGetTime` | Returns `GetTickCount()`. |
| `timeGetDevCaps` | Reports period range `1..1000000`, returns success. |
| `timeBeginPeriod` / `timeEndPeriod` | No-ops returning success. |
| `joyGetPos` / `joyGetPosEx` | Return `JOYERR_UNPLUGGED` (167). |

`winmm_stubs.c` additionally exports the documented WinMM entry points not
implemented by the proxy. They keep the DLL loadable if an update imports an
additional WinMM function and return failure/error values rather than false
success (`MMRESULT`/`MCIERROR` functions return an error code, `BOOL` and
handle/pointer functions return 0). The six functions above remain functional.
If a future build depends on a newly imported WinMM API for real behaviour,
replace that stub with a real implementation or forwarder.

The proxy only loads because the game imports `WINMM.dll`. If a future game
build stops importing it, the package needs another load mechanism.

### Build fingerprint and profiles

At worker startup the DLL computes the SHA-256 and size of the main module
(`WellDweller.exe`) and selects an embedded profile:

1. exact match on `match.exe_sha256` (and `match.exe_size` if non-zero);
2. otherwise the profile with `match.default: true` (fallback);
3. otherwise the first profile.

The chosen profile and the actual executable hash/size are written to the log
and reported in the `hello` message (`profile`, `profile_source`,
`profile_match`, `exe_sha256`, `exe_size`). A `fallback` selection is normal
for the initial profile (its hash was not recorded). When updating the
companion for a new game build, add a profile with the new executable hash.

### Network channel

- On `DLL_PROCESS_ATTACH`, `DllMain` starts the worker thread (`CreateThread`).
- The worker reads `DROIDDECK_COMPANION_PORT` (default `27341`) and
  `DROIDDECK_COMPANION_TOKEN`.
- It connects to `127.0.0.1:<port>` over TCP, retrying every 500 ms while
  DroidDeck is not listening or after a disconnect.
- The first line on every connection is the token
  (`DROIDDECK_COMPANION_TOKEN` + `\n`). If the token environment variable is
  missing, the DLL closes the connection instead of talking unauthenticated.
- Immediately after the token the DLL sends `hello`: DLL/protocol version,
  selected profile, executable fingerprint, current status
  (`waiting_for_game`, `loading_save`, `searching_map`, `live_no_markers`,
  `live`) and `capabilities` (`state`, `map`, `markers`, `commands`).
  `hello` is re-sent whenever that capability/status state changes.
- On reconnect the cached `map` line is re-sent immediately and `markers` are
  re-sent on the next poll. Because DroidDeck keeps the game TCP link open
  across a WebView reload, the worker also refreshes the complete cached
  `hello`/`map`/`markers` snapshots every ~5 seconds; unchanged `map`/`markers`
  snapshots are idempotent (`markers.rev` increases only when content
  changes). A reloaded page therefore recovers without a game restart or a
  new TCP connection. `state` continues at ~5 Hz.
- Incoming page commands are line-buffered in `platform/linebuf.c`: multiple
  lines in one `recv` chunk and a line split across chunks are both handled,
  and overlong lines are dropped up to the next newline. The worker drains
  complete lines each tick and dispatches them (`protocol/commands.c`). The
  package requests the `commands` permission; the current command is `travel`
  (see below). `travel_result` lines are sent back on the same link.
- TCP_NODELAY is set, and each JSON message is sent as one line terminated by
  `\n`. Send timeout is 1 second.
- Logs never contain the token value (only `present`/`MISSING` and length).

### Memory reading

All layout constants come from the selected profile. For the bundled
`well-dweller-1.0-2026.09.30` profile (Well Dweller 1.0, v. 9.30.2026):

- **Player position**: profile `player` locator (`base: absolute` or `image`,
  plus `x`/`y` addresses). Doubles are read from x and y; zero/non-finite
  spikes are filtered out of `player`, `raw_player` keeps the unfiltered pair.
  At load/readiness the worker also derives the expected player coordinates
  from the dynamically located globals block (`room_origin + player/(2560,1440)`
  is `clamped_x/y`) and, when the profile address is missing or stale, scans RW
  memory for the live double pair `(x, y)` 16 bytes apart, validates both
  values and caches the discovered addresses (`player: resolved dynamically
  ...` in the log). The profile address remains a fallback for cases where the
  map marker is clamped at map edges.
- **Live globals block**: located by the profile signature and checked against
  its anchor checks, because the block can move between launches. Offsets
  relative to anchor `A` for build 1.0:
  - `A - 0x1f0` — `currency` (double)
  - `A - 0x40` — `gametime` (double)
  - `A - 0x10` — `saved_room` (RValue string)
  - `A + 0x40` / `A + 0x50` — room map origin `cur_y` / `cur_x`
  - `A + 0x70` / `A + 0x80` — clamped map marker `zoom_y` / `zoom_x`
- **`map_full`**: live YYString with length `map.len` (6719 for build 1.0,
  `map` mask bytes `0` hidden, `1` rim, `2` drawn cell), found by scanning
  memory for the length descriptor. Among candidates the reader prefers the
  live string (max non-zero cells; tie-break by refcount and lowest
  descriptor). It polls the RValue slots that point at the string's descriptor
  and increments `rev` whenever the mask changes. Profile `map.columns` (106
  for build 1.0) is sent as `cols` in the `map` message.
- **`_map_mark_wrapper`**: live DS map, resolved through the game's runtime
  handle table (not by scanning memory for allocator magic):
  - `A + markers.handle_offset` (anchor-relative, `96` for build 1.0) is an
    RValue `kind=15` with payload `0x02000002_00000000 | handle`;
  - `*(uint64_t *)(main_module_base + markers.ds_maps_ptr_rva)` (`0x42e1180`
    for build 1.0) points to the DS handle array; `array[handle]` gives a
    slot, `slot[0]` gives a record, `record[0]` gives the table data pointer;
  - `data_ptr - 0x18` must contain the allocator header
    `table_magic_0000_size`; 16-byte buckets start at
    `magic_addr + data_offset`. Each bucket holds `{head, tail}` pointers to a
    doubly-linked collision list (`node+0` previous, `node+8` next); the
    reader walks the full chain from the head, so colliding keys in the same
    bucket are not lost (for example the `AD_244416,2336` lock shares a bucket
    with a star marker);
  - marker key/room/sprite strings can be static/const YYStrings whose
    descriptor length has the `0x80000000` flag bit set (e.g. the
    `custom78,30` major marker). String decoding masks that flag before
    checking the byte length.
  The chain is resolved on every read, so table reallocation and handle
  changes (save reload/new game) are followed automatically. Stale magic
  blocks, hidden/teleport wrappers and save JSON maps in memory are ignored.
  The reader walks buckets, decodes each marker struct from its field hash
  table using the profile's `markers.field_ids`, and emits the full marker
  list on first read and whenever any field changes. The field table is
  read using the live hash mask (`gc + 0x08`): exactly `mask + 1` 16-byte
  entries are read from the entries pointer (`gc + 0x10`), clamped to 64
  entries, so smaller struct tables do not bleed into adjacent allocations.
  The `_room` field's live RValue pointer is kept on the decoded marker for
  fast travel.
- **Fast travel** (`game/fast_travel.c`): the game's own fast-travel path is
  triggered by `{"type":"travel","key":"49,23","room":"AN_04"}` from the page.
  The backend validates the target against live markers (`sprite` or
  `sprite_zoom` == `s_marker_map_save`, matching `room`, optional `key`, valid
  kind-1 string room RValue), locates the unique live `o_Game_Control` by
  scanning RW memory for the CInstance vtable at
  `module_base + fast_travel.cinstance_vtable_rva` and checking its variable
  hash contains both `tel_room` and `load_text` variable IDs (read at runtime
  from the profile .data slot RVAs), then:
  1. increments the marker room YYString refcount (`descriptor + 8`),
  2. copies the marker's room RValue into the instance `tel_room` RValue,
  3. writes `load_text = 1.0` (real RValue),
  4. writes `alarm[1] = 2` at `instance + fast_travel.alarm_offset + 4`.
  The instance pointer is cached and re-validated before each write; a stale
  cache triggers a rescan. The old `tel_room` string is not decremented (small
  one-time leak per travel, avoiding GC-thread races). Failures return a
  `travel_result` error and never write partial state before validation.

Readiness and rescans:

- The globals anchor may exist before the save is loaded. The worker waits for
  `state_ready` (finite non-zero player x/y, `gametime > 0`, valid `saved_room`
  and room origin), then waits 1 second before the first map scan.
- If the first map scan selects a save snapshot (`rc = 1`), the worker
  re-scans up to 10 times every 2 seconds while `rc < 2` and switches to the
  live string when it appears.
- The map object is re-discovered if its slots become invalid (for example,
  after a room transition or reload). Marker reads re-resolve the live handle
  and table pointer on every poll; only an invalid handle/table triggers
  rediscovery.

### Scan ranges and address checks

- Pointer validation accepts the full user-mode range instead of a fixed
  `< 0x70000000` cap.
- Scans first use the profile's `map.fast_scan_limit` (low memory,
  `0x60000000` for build 1.0) to keep latency low under FEX. If a structure is
  not found there, the worker starts one background thread that scans the
  remaining user-mode RW memory while the worker keeps streaming `state`.
- If `map_full` is found above the fast range, the slot scan for its RValue
  pointers also falls back to the full range.
- A changed profile `map.fast_scan_limit` can tune the fast path; the full
  fallback no longer requires hard-coded low/high caps.

### Logging

The worker logs to:

```
%LOCALAPPDATA%\WellDweller\wd_proxy.log
```

Inside a Proton prefix for Steam AppID `3699590` this is typically:

```
.../steamapps/compatdata/3699590/pfx/drive_c/users/steamuser/AppData/Local/WellDweller/wd_proxy.log
```

If `LOCALAPPDATA` is missing, the log is written next to `WINMM.dll` as
`wd_proxy.log`. The log records load/version, selected profile and executable
SHA-256/size, connection attempts, anchor discovery, fast/full scan starts and
results, game-ready state, map scans/verification/changes and marker changes.
Marker resolution failures log the anchor, handle offset, runtime image base
and resolved DS-maps pointer address. It never logs the token value.

## Profiles and game updates

A profile JSON contains everything that normally moves between game builds:

- `id`, `display_name`, `game_version`, `game_build`;
- `match`: `exe_sha256` (64 hex chars or `null`), `exe_size` (required with a
  hash), `default` (fallback when no exact hash matches);
- `player`: `base` (`absolute` or `image`), `x`, `y`;
- `globals`: `signature_offset`, `signature_value`, `anchor_checks`,
  `read_start`, `read_length`, and relative offsets for `currency`,
  `gametime`, `saved_room`, `origin_x/y`, `clamped_x/y`;
- `map`: `len`, `columns`, `fast_scan_limit`, `allow_full_scan` (false in the
  bundled profile: stability over completeness — no background full-range
  scans);
- `markers`: `enabled` (true in the bundled profile), `table_magic`,
  `handle_offset` (relative to globals anchor), `ds_maps_ptr_rva` (RVA in
  `WellDweller.exe` `.data` holding the DS handle array pointer; added to the
  runtime main module base),
  `data_offset`, `min_table_size`, `size_alignment`, `max_table_size`,
  `max_entries`, `field_ids`;
- `fast_travel`: `enabled`, `cinstance_vtable_rva`, `tel_room_var_rva`,
  `load_text_var_rva`, `alarm_offset`, `alarm_index`, `alarm_value`,
  `scan_limit`, `hash_ptr_offset`, `hash_mask_offset`, `hash_entries_offset`,
  `hash_max_entries` (all added to the bundled profile: vtable RVA
  `0x3914410`, `tel_room` slot RVA `0x4265780`, `load_text` slot RVA
  `0x4264f50`, alarm offset `0x130` / index `1` / value `2`, scan limit
  `0x60000000`, hash pointer offset `8`, mask offset `8`, entries offset
  `16`).

`native/gen_profiles.py` validates ranges and duplicates and generates
`native/wd_profiles.h`. Run it directly with `--check` to validate profiles
without writing.

Typical update procedure after a game patch:

1. Launch the updated game with the current companion and read
   `profile: ...` plus `exe sha256=...` / `exe size=...` from the log (or the
   `hello` message). The old profile will usually be selected as a fallback
   and may fail to find data.
2. Copy the closest profile JSON under `native/profiles/`, give it a new `id`,
   update `game_version`/`game_build`, set `match.exe_sha256` and
   `match.exe_size`, and make it `default: true` (only one profile may be
   default). Pin or remove the old fallback flags as appropriate.
3. Re-derive the changed constants (player locator, globals signature/offsets,
   map length/columns, marker field IDs) and put them in the new JSON — no C
   changes are needed if only these values changed.
4. Run `sh native/build.sh`, verify the log shows `exact match`, test state,
   map and markers, then commit the new JSON, `wd_profiles.h` and
   `game/WINMM.dll` and bump the package version.
5. For a GameMaker engine upgrade that changes RValue/GC/hash-table layouts
   or allocator magic semantics, the parsing code in `src/game/` also needs
   updating; the profile still centralizes the constants.

While the game is running, the log and `hello.status`/`capabilities` make it
clear which stage failed: `waiting_for_game` (anchor not found),
`loading_save` (anchor found, save not ready), `searching_map` (game ready,
map not found yet) or `live_no_markers` (map works, marker table not found).

## Protocol

The DLL emits five line-delimited JSON message types:

- `hello` — on connect and when status/capabilities change
- `state` — every ~200 ms (5 Hz) once the globals anchor is known
- `map` — on first read, on mask change, and on reconnect
- `markers` — on first read, on change, and after reconnect
- `travel_result` — after each `travel` command (success or error)

The page can send newline-delimited JSON commands back over the same link.
Currently `travel` is supported:

```json
{"type":"travel","key":"49,23","room":"AN_04"}
```

→ `{"type":"travel_result","ok":true,"room":"AN_04"}` or
`{"type":"travel_result","ok":false,"room":"AN_04","error":"unknown_tent"}`.
Malformed lines are logged and ignored; unknown command types return
`error:"unknown_command"`. See [`docs/PROTOCOL.md`](../docs/PROTOCOL.md) for
field-level documentation, validation rules and the full error list. The page
treats every `map` and `markers` message as a complete state for that topic,
never as a diff.

## Testing locally

### Desktop preview (no game)

The preview server serves the package and replays `preview/sample.txt` through a
stand-in bridge:

```sh
python3 tools/preview.py . --game-dir "/path/to/Well Dweller"
# open http://127.0.0.1:8765/
```

The preview server serves the package and replays `preview/sample.txt`
through a stand-in bridge; `--game-dir` additionally exposes the game's
`data.win` read-only at `/game/` so the page can extract the real artwork at
runtime. Without it the page cannot draw the map because it ships no game
assets. The page should show the synthetic map, player and markers from the
sample over the artwork read from `data.win`.

### Device

With DroidDeck's debugging tools enabled on the device:

```sh
droiddeckctl companion push . --app 3699590
```

Then fully restart Well Dweller. Useful checks:

- bottom-screen Companion panel shows the page and live map/player/markers;
- the log file (path above) shows the selected profile and executable hash,
  `env: port=27341 token=present`, `connected to 127.0.0.1:27341, token sent`,
  anchor discovery, `game ready: ...`, map changes and marker changes;
- `droiddeckctl companion disable 3699590` removes `WINMM.dll` and the launch
  env record (a game restart is required to unload it).

## Compatibility and limitations

- **Game version**: the bundled profile targets Well Dweller 1.0
  (v. 9.30.2026). Add a profile for a new build and rebuild `WINMM.dll` if the
  player locator, globals signature/offsets, map length/columns or marker field
  IDs change.
- **Fallback profile**: a build without an exact `exe_sha256` uses the default
  profile. Its `profile_match` is `false`; the page shows a delayed hint if no
  live map appears.
- **Markers**: enabled in the bundled profile; `markers` messages are sent
  and `hello.capabilities.markers` is `true` once the live marker table is
  found. Set `markers.enabled: false` in a profile if the table layout is not
  verified for that build.
- **Commands**: the DLL accepts page commands (`travel` via fast travel) and
  requests the `commands` permission. Fast travel requires the live marker
  table, a loaded save and the fast-travel block in the active profile; it
  writes directly into the game's `o_Game_Control` alarm path, so verify it
  after a game update. Other command types return `unknown_command`.
- **Reconnect behaviour**: cached `map` and `markers` are re-sent on reconnect;
  `state` continues at 5 Hz. A page reload does not require restarting the
  game.
- **Input**: `joyGetPos`/`joyGetPosEx` are stubs. DroidDeck's virtual gamepad
  path works; a physical winmm joystick was not verified.
- **Other WinMM APIs**: additional exports are zero-returning stubs for load
  safety; they are not full WinMM implementations.
- **Pause/menus**: `gametime` may not tick while paused or in menus; this is
  game behaviour, not a channel failure.
- **First discovery latency**: the fast map scan starts after the game reports
  ready plus 1 second, and marker discovery retries every 2 seconds. If an
  object is outside the fast range, a background full scan runs while `state`
  lines continue.

## License / credits

Backend source and package: MIT, see [`../LICENSE`](../LICENSE).
