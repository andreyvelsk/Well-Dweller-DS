# Frontend

`page/index.html` is the shell of the Well Dweller live map page. The page is
plain HTML/CSS/JS split into CSS layers (`page/styles/`) and ES modules
(`page/js/`, relative imports, no build step), compatible with Chromium 109
(DroidDeck's WebView), touch-first, and fits the 538×405 CSS px bottom screen
as well as portrait boxes. It requests `game-files:read` to extract map,
marker and player artwork at runtime from the installed game's `data.win`
(`/game/data.win`); the package ships no game assets or sprites. Messaging
uses only `droiddeck.onMessage`.

## Code structure

```
page/
├── index.html              markup, SVG icons, stylesheets, module bootstrap
├── styles/
│   ├── tokens.css          CSS variables, reset, page typography/background
│   ├── layout.css          full-screen canvas and drag cursor
│   ├── controls.css        toolbar buttons, icons, active/style states
│   └── overlays.css        waiting overlay, player marker, travel outline, toast
│   (layout.css also positions the #gridBackdrop background layer)
└── js/
    ├── main.js             creates the App, wires droiddeck.onMessage, starts it
    ├── config.js           geometry, zoom limits, sprite names/patterns, URLs
    ├── core/               dependency-free helpers: math, binary reads, StreamCursor
    ├── protocol/           bridge line parsing (JSON object guard)
    ├── domain/             state and rules: Camera, map mask/bbox, player position,
    │                       marker list/geometry, fast-travel hit test and
    │                       command/error mapping, style preference
    ├── assets/             data.win parser (data-win.js -> stream-cursor/binary),
    │                       PNG decode/crop (artwork.js), loader orchestration
    ├── render/             canvas layers: GridLayer, drawPaintedMap, drawMarkers,
    │                       soft-mask (feathered explored mask cache),
    │                       MapRenderer (DPR sizing, frame transform, dispatch)
    ├── input/              MapGestures: pointer pan, pinch zoom, save-tent hold
    ├── ui/                 EmptyOverlay, MapToolbar, PlayerMarkerOverlay,
    │                       GridBackdrop, TravelIndicator, Toast, snapOverlay
    └── app/                App composition root: app state, protocol dispatch,
                            follow animation, render scheduling
```

Dependencies point inward: `core`, `config` and `domain` have no DOM/UI
dependencies; `assets`, `render`, `input` and `ui` are independent leaf layers;
`app/app.js` wires them together and is the only place that mutates app state.
All rendering functions take explicit scene/camera arguments, so layers can be
unit-tested or reused without the controller.

## What it renders

- **Background grid** — a faint tiled grid behind the map (canvas is
  transparent, so the `#gridBackdrop` layer shows through). It uses the
  runtime-extracted `s_map_grid` sprite (100×100, 1 px line at the top/left
  edge) tiled at 66.667 canonical px, i.e. the 2/3 sprite scale the game uses
  behind its map screen. Tiles are aligned in canonical map coordinates via
  `background-size`/`background-position`, so the grid pans and zooms with the
  camera; opacity is 0.35.
- **Cell (grid) mode** — `s_map_small` (2580×900) extracted from `data.win`,
  masked by the live `map_full` mask (`'2'` explored cells are opaque; just
  outside their boundary neighbouring art fades out over 6 canonical px).
  Cells are 24×16 canonical px at `(3 + col*24, 3 + row*16)`. Initial zoom
  `0.9` CSS px per canonical px, showing more locations at once.
- **Painted mode** — `s_map_zoom`, `s_map_zoom2`, `s_map_zoom3` (each
  3440×3520) extracted from `data.win`, cropped at 0.5× and drawn side by side
  as three 860×880 canonical pages (`x = 0, 860, 1720`, equivalent to
  `x = 0, 3440, 6880` painted px), masked by the same soft explored mask
  (opaque `'2'` cells plus a 6 canonical px outward fade), 96×64 px per cell
  in source space. Initial zoom `3.0` CSS px per canonical px, so the painted
  details are larger and sharper.
- The player marker uses `state.map_marker_clamped` (fallback `map_pos`):
  grid px `(x*24, y*16)`, painted px `(x*96, y*64)`, and is rendered with
  `s_player_map_ic` extracted from `data.win`. A spinning ring from
  `s_marker_map_zoom2` surrounds the icon; both are turned into data URLs
  from runtime-extracted canvases.
- Markers from `markers.items` use `marker.x/y` + `sprite` in cell mode and
  `marker.x_zoom/y_zoom` + `sprite_zoom` in painted mode, with sprites
  extracted from `data.win` at runtime. Names match
  `^(s_star\d*|s_lockicon\d*|s_marker_map.*|s_map_major_mark.*|s_item_marker.*|s_pearl_map|s_spirits_icon|s_castle_icon)$`;
  size and origin come from the game's `SPRT` entries. Unknown sprites fall
  back to a dot.
- Controls use inline SVG icons (UI only, not game assets). There is no
  status badge, no debug HUD, no counters and no `window.__wd`.

## Runtime artwork extraction

`loadGameArtwork()` (`page/js/assets/artwork-loader.js`) streams
`/game/data.win` with `fetch()` and the `StreamCursor`
(`page/js/core/stream-cursor.js`) (never loading the whole 408 MB file into JS
memory).
It reads the `FORM`/`GEN8` header and chunk table, keeps `SPRT`, `TPAG` and
`STRG`, then reads the `TXTR` table at its chunk offset. Besides the map,
player and marker sprites it extracts `s_map_grid` for the backdrop grid. Texture entries and
their PNG blobs are collected by absolute file offset via `StreamCursor`;
PNG pages are decoded with `Image` and cropped into canvases with
`sprite.width`/`height` and the `TPAG` source/target rectangles. Only the
five texture pages containing the map, player and marker sprites are read.
If the file is missing, unreadable, or lacks the expected chunks/sprites,
the overlay shows the extraction error.

## Camera and controls

The camera is defined in canonical map coordinates (grid sprite pixels, 24×16
per cell) with a center point and zoom. Both modes share it:

- **Zoom**: touch pinch only. Zoom is clamped to `0.08…4.5` CSS px per
  canonical px in cell mode and `0.15…4.5` in painted mode, zooming around the
  pinch midpoint.
- **Pan**: touch drag or mouse drag over the canvas; the camera is clamped to
  the map bounds with one cell of overscroll margin, and can be zoomed out far
  enough to view the whole map.
- **Style button** (`styleBtn`): switches Cell ↔ Painted, persisted in
  `localStorage` under `wd_map_style`. Switching keeps the canonical viewport
  center; if the user has not manually panned/zoomed it adopts the new mode's
  initial zoom, and after any manual pan/zoom it keeps the exact canonical
  viewport.
- **Center & follow button** (`followBtn`): centers the viewport on the player
  and enables continuous camera tracking; a manual map drag disables follow,
  while zooming preserves it. The button shows an active state.
- **Fast travel (hold on a save-tent marker)**: pressing a save-tent marker
  (single pointer) starts a 2 s hold instead of a pan. While held, the
  save-tent sprite is shown enlarged 2× with an accent progress outline that
  fills along its polygon edge (`#travelIndicator`, SVG/CSS animation, no
  status badge), so the progress stays visible around the finger, and follow
  is turned off so the target stays under the finger. Moving more than
  `TRAVEL_MOVE_TOLERANCE` (12 CSS px),
  lifting early, adding a second finger (pinch), switching map style or
  changing the pointer sequence cancels the hold; after a move past the
  tolerance the same pointer continues as a normal pan from its current
  position. Completing the hold sends the `travel` command once (only when
  `window.droiddeck.send` exists, the package has `commands` and the backend
  did not report `capabilities.commands: false`), gives a 15 ms haptic when
  available, and keeps the full outline until the finger lifts or
  `travel_result` arrives; it does not retrigger until the finger is released. A `travel_result`
  with `ok:true` clears the indicator; `ok:false` clears it and shows a short
  auto-hiding toast (`#toast`, e.g. `Save tent is no longer available.`).
  Missing bridge/permission or a `send()` failure shows `Fast travel
  unavailable.`. When no bridge is present (desktop preview without the
  stand-in) the map still pans/zooms normally and the hold simply reports the
  unavailable toast.
- **Smoothing**: the player marker uses a `0.18s linear` CSS transform
  transition and the followed camera eases toward the live player position
  each frame; transitions are disabled during direct touch pan/pinch and
  snapping camera changes.

The waiting/loading overlay is only shown until the map and style artwork are
available; there is no connection status badge. It uses `hello.status` for
`Loading save…` / `Searching for map data…` wording and, after a delay without
live map data, a short hint to update the companion if the game was updated.
There is no debug HUD and no `window.__wd`.

## Preview and test

```sh
python3 tools/preview.py . --game-dir "/path/to/Well Dweller"
# open http://127.0.0.1:8765/
```

`--game-dir` serves the game folder read-only at `/game/` so the page can
extract `data.win` artwork in a desktop browser. Without `--game-dir` the
page still receives the synthetic protocol sample, but the overlay reports
that `data.win` is not readable because the package ships no game art.

The preview bridge replays `preview/sample.txt` and logs page `send()` calls.
Lines that arrive before the page registers its `onMessage` listener (module
scripts are deferred) are queued and delivered once the listener attaches.
The sample is synthetic (a small generated mask, fake room/positions/markers),
not extracted from the game.

Test on a device with `droiddeckctl companion push . --app 3699590` after a
full game restart.

## Package rules

- Frontend files live in `page/` (`index.html`, `styles/*.css` and `js/**/*.js`
  ES modules; no bundled images, sprites, fonts or other game assets).
- Game artwork and marker sprites are read from the installed game at runtime
  through `/game/data.win`, which is why `companion.json` requests
  `game-files:read`.
- The only other runtime payload is `game/WINMM.dll` (`companion.json`
  `install.files`).
- `tools/pack.py` packs `companion.json`, `page/` and `game/` into the
  `.ddcompanion` zip; development files stay in the repository.
