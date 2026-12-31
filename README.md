# Well Dweller Map — DroidDeck companionf

Bottom-screen companion package for **Well Dweller** (Steam AppID `3699590`) on
DroidDeck dual-screen handhelds.

This repository is the complete companion project: the game-side backend
(`WINMM.dll` proxy), the DroidDeck package manifest and the map frontend page.
It builds the installable `.ddcompanion` archive and keeps the documentation
needed to rebuild and extend both sides.

- **Package id:** `well-dweller-ds`
- **Game:** Well Dweller, Steam AppID `3699590` (tested build: 1.0, v. 9.30.2026)
- **Link:** `tcp://127.0.0.1:27341`, lines framing, token required
- **Status:** backend and map page work with the real grid and painted map
  artwork and marker sprites from the probe companion (`page/assets/`).

## What the companion shows

The live explored map of Well Dweller in two modes (Cell/grid and Painted),
with the player's position, the current cell and live in-game map markers.
Both modes support pinch zoom and free panning of the whole map. A control
toolbar provides map-mode switching and a single center/follow-player button
(panning the map resets follow). Player and followed-map movement are smoothed;
the page keeps a clean UI with no status indicator, debug overlays, counters or
`window.__wd` diagnostics.

## Repository layout

```
.
├── companion.json          DroidDeck package manifest
├── page/
│   ├── index.html          live map page
│   └── assets/             grid/painted map sprites and marker icons
├── game/
│   └── WINMM.dll           built game-side backend payload (x86-64 PE)
├── preview/
│   └── sample.txt          synthetic protocol sample for desktop preview
├── native/
│   ├── well_dweller_proxy.c  backend source (Win32 + Winsock2)
│   ├── build.sh            cross-compile script (mingw-w64)
│   └── README.md           backend build + runtime documentation
├── docs/
│   ├── PROTOCOL.md         wire protocol and map geometry
│   └── FRONTEND.md         map page implementation and controls
├── tools/
│   ├── preview.py          local preview server with stand-in bridge
│   ├── preview-bridge.js   stand-in for /droiddeck/bridge.js
│   ├── pack.py             builds dist/<id>-<version>.ddcompanion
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

Migration note: the earlier research probe package used id
`well-dweller-probe` and the same port/DLL. Disable and remove that probe
package before enabling `well-dweller-ds`, otherwise both packages write
`WINMM.dll` and compete for the link.

## Backend

The backend is the `WINMM.dll` proxy in `native/well_dweller_proxy.c`:

- exports the six WinMM functions imported by `WellDweller.exe`;
- finds the live globals block by signature, reads player coordinates, room
  map origin, saved room, currency and the clamped map marker;
- locates the live 6719-character `map_full` YYString and the live
  `_map_mark_wrapper` marker hash table in the game process's memory;
- connects to DroidDeck's listening link on `127.0.0.1:27341`, authenticates
  with the `DROIDDECK_COMPANION_TOKEN` first line, and streams `state`, `map`
  and `markers` JSON lines;
- logs to `%LOCALAPPDATA%\WellDweller\wd_proxy.log` inside the game's Wine
  prefix.

### Build the backend

Requires `mingw-w64` (`brew install mingw-w64` on macOS; on Debian/Ubuntu
`sudo apt install gcc-mingw-w64-x86-64`).

```sh
sh native/build.sh
```

This compiles:

```sh
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -shared -static-libgcc \
  -o native/WINMM.dll native/well_dweller_proxy.c -lws2_32
cp -f native/WINMM.dll game/WINMM.dll
```

The package payload `game/WINMM.dll` is committed so the archive can be built
without the toolchain; rebuild and commit it after changing the C source.
Override the compiler with `MINGW_CC=/path/to/x86_64-w64-mingw32-gcc`.

Full backend documentation (runtime flow, memory layout, log, troubleshooting,
limitations): [`native/README.md`](native/README.md).
Wire protocol: [`docs/PROTOCOL.md`](docs/PROTOCOL.md).

## Frontend

`page/index.html` is the map page (plain HTML/CSS/JS, Chromium 109,
touch-friendly for the 538×405 bottom panel and portrait boxes). It loads
`/droiddeck/bridge.js` and renders the live explored map from the `map` mask
using the real game map artwork:

- **Cell (grid)** mode uses `s_map_small.png` masked by the live mask and
  starts at a lower zoom, showing more locations at once;
- **Painted** mode uses the three `s_map_zoom*.webp` pages laid side by side,
  clipped to the opened cells, and starts at a higher zoom;
- pinch zoom (touch only) and drag/touch pan work in both modes across the
  whole map; cell mode has a lower minimum zoom limit (`0.08`) than painted
  (`0.15`);
- switching mode preserves the current viewport focus and, after manual
  pan/zoom, the exact canonical viewport;
- toolbar buttons switch the mode (saved in `localStorage` under
  `wd_map_style`) and center + follow the player in one button (panning the
  map resets follow). Buttons use inline SVG icons; there are no zoom buttons.

Marker sprites and metadata live in `page/assets/markers/`. The page has no
status badge and requests no permissions (`permissions: []`). No debug data is
exposed.

Preview locally with synthetic sample data (no game or device needed):

```sh
python3 tools/preview.py .
# open http://127.0.0.1:8765/
```

The preview bridge replays `preview/sample.txt` and logs page `send()` calls.
The sample is synthetic (a small generated mask, fake room/positions/markers),
not extracted from the game.

Implementation notes and controls: [`docs/FRONTEND.md`](docs/FRONTEND.md).

## Package the companion

```sh
python3 tools/pack.py .
# -> dist/well-dweller-ds-0.1.0.ddcompanion
```

`tools/pack.py` includes only the runtime package: `companion.json`, `page/`
and `game/`. Development files (`preview/`, `native/`, `docs/`, `tools/`,
`README.md`, license and dotfiles) stay in the repository and are not packed.
`dist/` is git-ignored.

Resulting archive layout:

```
companion.json
page/index.html
game/WINMM.dll
```

Test on a device (DroidDeck's debugging tools enabled, device connected):

```sh
droiddeckctl companion push . --app 3699590
# fully restart Well Dweller afterwards
```

### Device workflow in the research workspace

This repository lives at `packages/well-dweller/` inside the Well Dweller
research workspace, next to `packages/well-dweller-probe/`. Device helpers from
the parent workspace stay available at `../../tools/wd.py` and
`../../tools/cdp_eval.js`:

```sh
# from packages/well-dweller
../../tools/wd.py lease acquire --purpose "well dweller map companion"
droiddeckctl companion push . --app 3699590
../../tools/wd.py quit && ../../tools/wd.py launch --slot 1
../../tools/wd.py screenshot /tmp/bottom.png
```

The research workspace's `tools/wd.py`, `tools/cdp_eval.js` and
`../droiddeck-kit` are not needed to build or pack this repository; they are
used for device runs, log inspection and WebView debugging during development.

A release zip should be attached to a tagged GitHub release and listed in
`DroidDeck-Companions` following that repository's contribution rules.

## Bundled map assets

`page/assets/` contains the map artwork used by the page (copied from the
probe companion package):

- `s_map_small.png` — grid map sprite;
- `s_map_zoom.webp`, `s_map_zoom2.webp`, `s_map_zoom3.webp` — painted map
  pages (0.5× WebP);
- `markers/` — marker sprite PNGs and `markers.json` metadata.

`preview/sample.txt` remains synthetic test data.

## Known limitations

- Backend memory offsets/signatures are for Well Dweller 1.0 (v. 9.30.2026);
  a game update may require locating new offsets.
- After a page/WebView reload while the game is running, `map` and `markers`
  are not re-sent until they change (a fresh game launch always delivers them).
  This is a planned backend improvement.
- The backend ignores incoming commands; no `commands` permission is used.

## Credits and license

- This project is MIT licensed — see [`LICENSE`](LICENSE).
- `tools/preview.py`, `tools/preview-bridge.js` and the packaging approach are
  based on [DroidDeck-Companion-Template](https://github.com/Droid-Deck/DroidDeck-Companion-Template)
  (MIT, Copyright (c) 2026 Droid-Deck); its license is kept in
  [`tools/LICENSE`](tools/LICENSE).
- Well Dweller and its assets belong to their respective authors; the map
  sprites are included for the companion display.
