# Well Dweller Map — DroidDeck companion

Bottom-screen companion package for **Well Dweller** (Steam AppID `3699590`) on
DroidDeck dual-screen handhelds.

This repository is the complete companion project: the game-side backend
(`WINMM.dll` proxy), the DroidDeck package manifest and the map frontend page.
It builds the installable `.ddcompanion` archive and keeps the documentation
needed to rebuild and extend both sides.

![Well Dweller game on the top screen and the map companion on the bottom screen](screenshots/game_top_bottom.png)

*Top screen: Well Dweller gameplay; bottom screen: the live map companion.*

- **Package id:** `well-dweller-ds`
- **Game:** Well Dweller, Steam AppID `3699590` (tested build: 1.0, v. 9.30.2026)
- **Link:** `tcp://127.0.0.1:27341`, lines framing, token required
- **Status:** backend and map page work; all map artwork and marker sprites
  are extracted at runtime from the installed game's `data.win` (the package
  ships no game assets).

## What the companion shows

The live explored map of Well Dweller in two modes (Cell/grid and Painted),
over the same faint tiled background grid the game draws behind its map
screen, with the player's position and live in-game map markers. Holding a save-tent
marker (the purple tent icon) for ~3 seconds triggers fast travel to that
tent, with a small progress ring around the marker and a brief error toast if
the game rejects it. Both modes support pinch zoom and free panning of the
whole map. A control
toolbar provides map-mode switching and a single center/follow-player button
(panning the map resets follow). Player and followed-map movement are smoothed;
the page keeps a clean UI with no status indicator, debug overlays, counters or
`window.__wd` diagnostics. If the game build does not match the bundled
profile, the waiting overlay shows a short hint to update the companion.

## Repository layout

```
.
├── .github/
│   └── workflows/
│       └── release.yml     tag-triggered build + GitHub Release
├── companion.json          DroidDeck package manifest
├── page/
│   ├── index.html          map page shell (markup + module bootstrap)
│   ├── styles/             CSS layers: tokens, layout, controls, overlays
│   └── js/                 ES modules, no build step (Chromium 109 compatible)
│       ├── main.js         page bootstrap
│       ├── config.js       geometry, zoom limits, sprite specs
│       ├── core/           math, binary readers, streaming file cursor
│       ├── protocol/       bridge line parser
│       ├── domain/         camera, map mask, player position, markers, travel, style preference
│       ├── assets/         runtime data.win parser and sprite extraction
│       ├── render/         canvas layers: grid, painted, markers, renderer
│       ├── input/          pointer pan/pinch gestures, hold-to-travel
│       ├── ui/             toolbar, waiting overlay, player marker, travel ring, toast
│       └── app/            App controller: state, protocol dispatch, follow animation
├── game/                   build output directory (git-ignored)
│   └── WINMM.dll           built game-side backend payload (x86-64 PE)
├── preview/
│   └── sample.txt          synthetic protocol sample for desktop preview
├── native/
│   ├── well_dweller_proxy.c  DLL entry point (DllMain)
│   ├── src/platform/       Win32 layer: logs, memory, scanner, sockets, SHA-256
│   ├── src/game/           memory model: profile, RValues, globals, player, map, markers
│   ├── src/protocol/       JSON helpers and protocol line builders
│   ├── src/app/            backend status, background scans, worker loop
│   ├── src/winmm_proxy.c   six real WinMM exports
│   ├── winmm_stubs.c       extra WinMM export stubs
│   ├── profiles/           per-game-build memory layout profiles (JSON)
│   ├── gen_profiles.py     generates wd_profiles.h from profiles/
│   ├── wd_profiles.h       generated embedded profile table
│   ├── build.sh            cross-compile script (mingw-w64)
│   └── README.md           backend build + runtime documentation
├── docs/
│   ├── PROTOCOL.md         wire protocol and map geometry
│   └── FRONTEND.md         map page implementation and controls
├── tools/
│   ├── preview.py          local preview server with stand-in bridge
│   ├── preview-bridge.js   stand-in for /droiddeck/bridge.js
│   ├── pack.py             builds dist/<id>-<version>.ddcompanion
│   ├── release.sh          bumps version, commits, tags and pushes a release
│   └── LICENSE             MIT license of the template tools (Droid-Deck)
├── LICENSE                 MIT license of this project
└── README.md
```

## Install (players)

1. Install the release `.ddcompanion` file from the DroidDeck Packages list
   (or import the file) and enable **Well Dweller Map** for Well Dweller.
2. Start Well Dweller. Enabling the package installs `WINMM.dll` next to
   `WellDweller.exe` and sets `WINEDLLOVERRIDES=winmm=n,b` for the launch.
3. The game must be **fully restarted** after enabling, updating or disabling
   the package (the DLL and environment are read at process start).
4. Turning the package off removes the installed `WINMM.dll` and the launch
   environment entry; it does not modify the game's own files.

## Backend

The backend is the `WINMM.dll` proxy built from `native/well_dweller_proxy.c`
and the layered modules under `native/src/`:

- exports the six WinMM functions imported by `WellDweller.exe`, plus stubs
  for the remaining common WinMM exports so an updated game that imports an
  extra entry point still loads;
- selects a memory-layout profile by the SHA-256 of `WellDweller.exe`
  (falling back to the default profile and logging the actual hash);
- finds the live globals block by profile signature, reads player coordinates
  (with dynamic recovery from the globals-derived map position if the profile
  player address becomes stale), room map origin, saved room, currency and the
  clamped map marker;
- locates the live `map_full` YYString in the game process's memory using the
  profile's fast scan range (no background full-range scans);
- resolves the live `_map_mark_wrapper` DS map through the runtime handle at
  `globals anchor + markers.handle_offset` and the GameMaker DS handle array
  pointer from the module base + profile RVA (no magic-block guessing);
  marker discovery is enabled in the bundled profile and walks each bucket's
  collision chain, decoding static/const marker strings whose length field
  carries the `0x80000000` flag;
- accepts line-buffered page commands (package permission `commands`); the
  `travel` command validates a live save-tent marker and triggers the game's
  own fast-travel path on `o_Game_Control`, replying with a `travel_result`
  line;
- connects to DroidDeck's listening link on `127.0.0.1:27341`, sends the token
  as the first line, then a `hello` capability snapshot and live `state`,
  `map` and `markers` JSON lines (re-sending cached map/markers on reconnect);
- logs to `%LOCALAPPDATA%\WellDweller\wd_proxy.log` inside the game's Wine
  prefix.

### Build the backend

Requires `mingw-w64` (`brew install mingw-w64` on macOS; on Debian/Ubuntu
`sudo apt install gcc-mingw-w64-x86-64`) and `python3` for profile generation.

```sh
sh native/build.sh
```

This script regenerates `native/wd_profiles.h` from `native/profiles/*.json`
and compiles `native/well_dweller_proxy.c`, the modules under `native/src/` and
`native/winmm_stubs.c` into `game/WINMM.dll`. The package payload
`game/WINMM.dll` is a build artifact and is git-ignored, so build it with
`sh native/build.sh` before packing the archive. Override the compiler with
`MINGW_CC=/path/to/x86_64-w64-mingw32-gcc`.

Full backend documentation (runtime flow, profiles, memory layout, log,
troubleshooting, limitations): [`native/README.md`](native/README.md).
Wire protocol: [`docs/PROTOCOL.md`](docs/PROTOCOL.md).

## Frontend

`page/index.html` is the map page shell; its plain HTML/CSS/JS is split into
CSS layers (`page/styles/`) and ES modules (`page/js/`) with no build step,
Chromium 109 compatible, touch-friendly for the 538×405 bottom panel and
portrait boxes. It loads `/droiddeck/bridge.js` and renders the live explored
map from the `map` mask using the real game map artwork, extracted at runtime
from the installed game's `data.win` through `/game/data.win`
(`game-files:read`):

- **Cell (grid)** mode uses `s_map_small` from `data.win` masked by the live
  mask and starts at a lower zoom (`0.9`), showing more locations at once;
- **Painted** mode uses the three `s_map_zoom*` pages from `data.win` laid
  side by side, clipped to the opened cells, and starts at a higher zoom
  (`3.0`);
- pinch zoom (touch only) and drag/touch pan work in both modes across the
  whole map; cell mode has a lower minimum zoom limit (`0.08`) than painted
  (`0.15`);
- switching mode preserves the current viewport focus and, after manual
  pan/zoom, the exact canonical viewport;
- toolbar buttons switch the mode (saved in `localStorage` under
  `wd_map_style`) and center + follow the player in one button (panning the
  map resets follow). Buttons use inline SVG icons; there are no zoom buttons.

A faint tiled background grid behind the map uses `s_map_grid` extracted from
the same `data.win` texture pages; it is aligned in canonical map coordinates
so it pans and zooms with the map. Marker sprites are extracted from the same
pages by sprite name, together with the player icon (`s_player_map_ic`) and
ring (`s_marker_map_zoom2`); unknown sprite names fall back to a drawn dot. The
page has no status badge and exposes no debug data. The package requests
`game-files:read` (runtime artwork extraction) and `commands` (fast-travel
command channel) in `companion.json`; holding a save-tent marker
(`s_marker_map_save`) for 3 seconds sends `{"type":"travel","key":...,"room":...}`
with `window.droiddeck.send` and shows a short toast on `travel_result` errors
(or when the command channel is unavailable). It consumes `hello` for the
waiting overlay wording and accepts the `cols`/`len` fields of `map` messages.

Preview locally with synthetic sample data:

```sh
python3 tools/preview.py . --game-dir "/path/to/Well Dweller"
# open http://127.0.0.1:8765/
```

`--game-dir` serves the game folder read-only at `/game/` so the page can
extract the real artwork from `data.win`; the path is only read locally and
is never packed. Without it the overlay reports that `data.win` is not
readable because the package deliberately contains no game art.

The preview bridge replays `preview/sample.txt` and logs page `send()` calls.
The sample is synthetic (a small generated mask, fake room/positions/markers),
not extracted from the game.

Implementation notes and controls: [`docs/FRONTEND.md`](docs/FRONTEND.md).

## Tests

Unit tests cover the portable backend modules (C, compiled on the host with
stubbed platform/profile layers) and the frontend ES modules (Node's built-in
test runner, no npm dependencies).

```sh
npm test                # frontend + backend
npm run test:frontend   # page/js modules
npm run test:backend    # native/src modules (needs a host C compiler)
```

The frontend test files live in `tests/frontend/`, the backend harness in
`tests/backend/`.

## Package the companion

```sh
sh native/build.sh
python3 tools/pack.py .
# -> dist/well-dweller-ds-0.2.1.ddcompanion
```

`tools/pack.py` includes only the runtime package: `companion.json`, `page/`
and `game/`. Development files (`preview/`, `native/`, `docs/`, `tools/`,
`README.md`, license and dotfiles) stay in the repository and are not packed.
`dist/` is git-ignored.

Resulting archive layout:

```
companion.json
page/index.html
page/styles/*.css
page/js/**/*.js
game/WINMM.dll
```

Test on a device (DroidDeck's debugging tools enabled, device connected):

```sh
droiddeckctl companion push . --app 3699590
# fully restart Well Dweller afterwards
```

## Release

Releases are created from the command line by pushing a version tag. The
GitHub Actions workflow first runs the frontend and backend unit tests; only
after they pass does it rebuild `game/WINMM.dll`, pack the archive and create
the GitHub Release with the `.ddcompanion` file attached.

```sh
tools/release.sh --fix     # 0.2.1 -> 0.2.2
tools/release.sh --minor   # 0.2.1 -> 0.3.0
tools/release.sh --major   # 0.2.1 -> 1.0.0
tools/release.sh --minor --dry-run
```

Exactly one of `--fix`, `--minor`, `--major` is required, along with a clean
`main` branch. The script bumps `version` in `companion.json`, commits with
`chore(release): v<version>`, creates the annotated tag `v<version>` and pushes
the commit and tag to `origin` (use `--remote <name>` for another remote). On
that tag push, `.github/workflows/release.yml` verifies the tag matches
`companion.json`, builds the backend on Ubuntu with `mingw-w64`, packs
`dist/<id>-<version>.ddcompanion` and publishes the GitHub Release with
generated notes and the archive attached. See `tools/release.sh --help` for
all options.

The published package can then be listed in `DroidDeck-Companions` following
that repository's contribution rules.

## Game artwork (runtime extraction)

No game assets or sprites are stored in this repository or packed into the
`.ddcompanion` archive. The frontend (`page/js/assets/`) streams the installed
`data.win` from `/game/data.win` (`game-files:read`), parses the GameMaker
chunks `SPRT`, `TPAG`, `STRG` and `TXTR`, and crops these sprites from the
game's texture pages in the WebView:

- `s_map_small` — grid map sprite (2580×900);
- `s_map_grid` — 100×100 tiled map-backdrop grid sprite;
- `s_map_zoom`, `s_map_zoom2`, `s_map_zoom3` — painted map pages
  (3440×3520, cropped at 0.5× for display);
- `s_player_map_ic`, `s_marker_map_zoom2` — player icon and ring;
- marker sprites matching
  `^(s_star\d*|s_lockicon\d*|s_marker_map.*|s_map_major_mark.*|s_item_marker.*|s_pearl_map|s_spirits_icon|s_castle_icon)$`.

The parser targets the bundled profile's GameMaker 2024.14 `data.win` layout;
if the game updates its file layout, extraction fails visibly in the overlay
instead of falling back to shipped art. `preview/sample.txt` remains
synthetic test data.

## Known limitations

- Backend memory offsets/signatures are build-specific. The bundled profile
  targets Well Dweller 1.0 (v. 9.30.2026); a game update may require adding a
  new profile under `native/profiles/` and rebuilding `game/WINMM.dll`.
- Marker discovery resolves the live `_map_mark_wrapper` DS map through the
  global handle and the GameMaker DS map registry (`markers.enabled: true` in
  the bundled profile). It does not scan for `0xdeadc0de` blocks. If a future
  build changes the DS handle layout or global offset, update the profile
  (`handle_offset`, `ds_maps_ptr_rva`) or parsing code.
- Page commands are supported on the backend: `travel` fast-travels to a live
  save-tent marker (`s_marker_map_save`) via the game's `o_Game_Control`
  alarm path and replies with `travel_result`. The page triggers it by
  holding a save-tent marker for ~3 seconds; see
  [`docs/FRONTEND.md`](docs/FRONTEND.md) and [`docs/PROTOCOL.md`](docs/PROTOCOL.md).

## Credits and license

- This project is MIT licensed — see [`LICENSE`](LICENSE).
- `tools/preview.py`, `tools/preview-bridge.js` and the packaging approach are
  based on [DroidDeck-Companion-Template](https://github.com/Droid-Deck/DroidDeck-Companion-Template)
  (MIT, Copyright (c) 2026 Droid-Deck); its license is kept in
  [`tools/LICENSE`](tools/LICENSE).
- Well Dweller and its assets belong to their respective authors; the
  companion reads the map artwork from the installed game at runtime and
  does not redistribute game assets.
