# Well Dweller backend — `WINMM.dll` proxy

`WINMM.dll` is the game-side backend of the Well Dweller Map DroidDeck
companion. It is an x86-64 Windows PE proxy DLL placed in the game folder by
the package (`install.files`) and loaded through `WINEDLLOVERRIDES=winmm=n,b`
(`install.env`).

It implements the six `WINMM.dll` functions imported by `WellDweller.exe`, and
in a worker thread reads the live game state from the game process's memory and
streams newline-delimited JSON to DroidDeck's listening link.

Tested game build: **Well Dweller 1.0 (v. 9.30.2026)**, Windows build under
Wine/Proton. Memory offsets and signatures are build-specific; see
[Compatibility and limitations](#compatibility-and-limitations).

## Files

| Path | Purpose |
| --- | --- |
| `native/well_dweller_proxy.c` | Complete backend source (single C file, no dependencies beyond Win32/Winsock2). |
| `native/build.sh` | Cross-compiles `WINMM.dll` and copies it to `game/WINMM.dll`. |
| `native/WINMM.dll` | Local build output (git-ignored). |
| `game/WINMM.dll` | Package payload installed next to `WellDweller.exe`. Built from the source above. |
| `docs/PROTOCOL.md` | Wire protocol emitted by the DLL and consumed by the page. |

## Build

### Requirements

- `mingw-w64` cross-compiler for x86-64 Windows.
  - macOS (Homebrew): `brew install mingw-w64`
  - Debian/Ubuntu: `sudo apt install gcc-mingw-w64-x86-64`
- A POSIX shell (`sh`).

### Build command

From anywhere in the repository:

```sh
sh native/build.sh
```

The script uses `x86_64-w64-mingw32-gcc` by default (override with
`MINGW_CC=/path/to/compiler`) and runs:

```sh
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -shared -static-libgcc \
  -o native/WINMM.dll native/well_dweller_proxy.c -lws2_32
cp -f native/WINMM.dll game/WINMM.dll
```

Output:

- `native/WINMM.dll` — build artifact (ignored by git).
- `game/WINMM.dll` — the file packed into the `.ddcompanion` archive.

`game/WINMM.dll` is committed so the package can be packed without a local
toolchain. After changing the C source, rebuild and commit the updated
`game/WINMM.dll`. Rebuilding is deterministic for the same compiler/toolchain;
verify on a real game run if you change the source.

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

`WellDweller.exe` imports only six functions from `WINMM.dll`; all six are
implemented:

| Export | Behaviour |
| --- | --- |
| `timeGetTime` | Returns `GetTickCount()`. |
| `timeGetDevCaps` | Reports period range `1..1000000`, returns success. |
| `timeBeginPeriod` / `timeEndPeriod` | No-ops returning success. |
| `joyGetPos` / `joyGetPosEx` | Return `JOYERR_UNPLUGGED` (167). |

Only the joystick exports are stubs; the game's normal timing calls work.
Physical winmm joysticks were not tested (DroidDeck's virtual input works
through its own path). Forwarding to the real `winmm` is possible if needed.

### Network channel

- On `DLL_PROCESS_ATTACH`, `DllMain` starts a worker thread (`CreateThread`).
- The worker reads `DROIDDECK_COMPANION_PORT` (default `27341`) and
  `DROIDDECK_COMPANION_TOKEN`.
- It connects to `127.0.0.1:<port>` over TCP, retrying every 500 ms while
  DroidDeck is not listening or after a disconnect.
- The first line sent on every connection is the token
  (`DROIDDECK_COMPANION_TOKEN` + `\n`). If the token environment variable is
  missing, the DLL closes the connection instead of talking unauthenticated.
- Incoming lines are read only to detect a closed connection; page commands
  are currently ignored. This is why the package requests no `commands`
  permission.
- TCP_NODELAY is set, and each JSON message is sent as one line terminated by
  `\n`. Send timeout is 1 second.

### Memory reading

All addresses below are for Well Dweller 1.0 (v. 9.30.2026) and are read with
`ReadProcessMemory` from inside the game process:

- **Player position**: doubles at `0x5ef5e8` (x) and `0x5ef5f8` (y), with
  filtered (`player`) and raw (`raw_player`) values. Zero/non-finite spikes are
  filtered out of `player`.
- **Live globals block**: located by a packed-constant signature (anchor `A`),
  because the block can move between launches. Relative offsets:
  - `A - 0x1f0` — `currency` (double)
  - `A - 0x40` — `gametime` (double)
  - `A - 0x10` — `saved_room` (RValue string)
  - `A + 0x40` / `A + 0x50` — room map origin `cur_y` / `cur_x`
  - `A + 0x70` / `A + 0x80` — clamped map marker `zoom_y` / `zoom_x`
- **`map_full`**: live YYString of length 6719 (`0` hidden, `1` rim, `2` drawn
  cell), found by scanning committed RW memory below `0x60000000`. Among
  candidates of length 6719 with bytes in `0 1 2`, the reader prefers the live
  string (max non-zero cells; tie-break by refcount and lowest descriptor). It
  polls the RValue slots that point at the string's descriptor and increments
  `rev` whenever the 6719-byte mask changes.
- **`_map_mark_wrapper`**: live hash table, located by allocator header magic
  `0xdeadc0de` plus size and a non-zero owner pointer; table data starts at
  `magic + 0x28`. The reader walks buckets, decodes each marker struct from its
  0x200-byte field hash table (GameMaker field-name IDs), and emits the full
  marker list on first read and whenever any field changes.

Readiness and rescans:

- The globals anchor may exist before the save is loaded. The worker waits for
  `state_ready` (finite non-zero player x/y, `gametime > 0`, valid `saved_room`
  and room origin), then waits 1 second before the first map scan.
- If the first map scan selects a save snapshot (`rc = 1`), the worker
  re-scans up to 10 times every 2 seconds while `rc < 2` and switches to the
  live string when it appears.
- The map object and marker table are re-discovered if their slots/table become
  invalid (for example, after a room transition or reload).
- Scanning is limited to low RW memory (`< 0x60000000`). Under FEX, a full RW
  scan took ~19 seconds and blocked the thread, so the low scan is intentional.
  If a future game build moves these objects above `0x60000000`, raise
  `LOW_LIMIT` or move a full scan to a separate low-frequency path.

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
`wd_proxy.log`. The log records load/port/token presence, connection attempts,
anchor discovery, game-ready state, map scans/verification/changes and marker
changes. It never logs the token value (only `present`/`MISSING` and length).

## Protocol

The DLL emits three line-delimited JSON message types:

- `state` — every ~200 ms (5 Hz)
- `map` — on first read and when the 6719-char mask changes (always the full mask)
- `markers` — on first read and when the complete marker list changes

See [`docs/PROTOCOL.md`](../docs/PROTOCOL.md) for field-level documentation and
examples. The page must treat every `map` and `markers` message as a complete
state for that topic, never as a diff.

## Testing locally

### Desktop preview (no game)

The preview server serves the package and replays `preview/sample.txt` through a
stand-in bridge:

```sh
python3 tools/preview.py .
# open http://127.0.0.1:8765/
```

The bundled page is currently a diagnostic placeholder; it should show
`Connected`, `Opened cells: 42`, `Map markers: 2` and the synthetic player cell
from the sample.

### Device

With DroidDeck's debugging tools enabled on the device:

```sh
droiddeckctl companion push . --app 3699590
```

Then fully restart Well Dweller. Useful checks:

- bottom-screen Companion panel shows the page and status `Connected`;
- the log file (path above) shows `env: port=27341 token=present`, `connected
  to 127.0.0.1:27341, token sent`, `globals anchor=...`, `game ready: ...`,
  `map changed: ...` and `markers changed: ...`;
- `droiddeckctl companion disable 3699590` removes `WINMM.dll` and the
  launch env record (a game restart is required to unload it).

To inspect the page's WebView with `chrome://inspect` (or
`../../tools/cdp_eval.js` from the parent research workspace), the stub exposes
`window.__wd` with `status`, `messages`, `types`, `state`, `map`, `markers`,
`mapMaskOk`, `openedCells` and `markerCount`.

## Compatibility and limitations

- **Game version**: memory layout and field IDs target Well Dweller 1.0
  (v. 9.30.2026). A game update can invalidate the player address, globals
  signature or field IDs. Re-check the log (`globals anchor not found yet`,
  `map_full not found yet`, missing markers) after any update.
- **No commands**: the DLL does not accept page commands yet; all incoming
  data is ignored.
- **Reconnect behaviour**: `map` and `markers` are sent on first discovery and
  on change. If the WebView/page reloads while the game is running, a new
  connection is established, but `map`/`markers` are not re-sent until the next
  change; `state` continues at 5 Hz. A fresh game launch always delivers the
  current `map` and `markers`. Fixing this (re-sending cached `map` and
  `markers` on reconnect) is a planned backend improvement.
- **Input**: `joyGetPos`/`joyGetPosEx` are stubs. DroidDeck's virtual gamepad
  path works; a physical winmm joystick was not verified.
- **Pause/menus**: `gametime` may not tick while paused or in menus; this is
  game behaviour, not a channel failure.
- **First discovery latency**: map scan starts after the game reports ready
  plus 1 second, and marker discovery retries every 2 seconds. Under FEX the
  initial low-memory scan can take a moment; `state` lines start as soon as the
  globals anchor is found.

## License / credits

Backend source and package: MIT, see [`../LICENSE`](../LICENSE).
