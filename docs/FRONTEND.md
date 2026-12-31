# Frontend

`page/index.html` is the Well Dweller live map page. It is plain HTML/CSS/JS
compatible with Chromium 109 (DroidDeck's WebView), touch-first, and fits the
538×405 CSS px bottom screen as well as portrait boxes. It requests no page
permissions (`permissions: []`) and uses only `droiddeck.onMessage`.

## What it renders

- **Cell (grid) mode** — `assets/s_map_small.png` masked per cell by the live
  `map_full` mask (`'2'` drawn, `'1'` rim and `'0'` hidden stay invisible);
  24×16 canonical cells at `(3 + col*24, 3 + row*16)`. Initial zoom `1.25` CSS
  px per canonical px, showing more locations at once.
- **Painted mode** — `assets/s_map_zoom.webp`, `s_map_zoom2.webp`,
  `s_map_zoom3.webp` laid side by side (`x = 0, 3440, 6880` painted px),
  clipped to the same `'2'` cells, 96×64 per cell. Initial zoom `3.0` CSS px
  per canonical px, so the painted details are larger and sharper.
- The player marker uses `state.map_marker_clamped` (fallback `map_pos`):
  grid px `(x*24, y*16)`, painted px `(x*96, y*64)`, and is rendered with
  the `assets/markers/s_player_map_ic.png` sprite. A spinning
  `assets/markers/s_marker_map_zoom2.png` ring surrounds the icon.
- Markers from `markers.items` use `marker.x/y` + `sprite` in cell mode and
  `marker.x_zoom/y_zoom` + `sprite_zoom` in painted mode, with PNG sprites and
  metadata from `assets/markers/`. Unknown sprites fall back to a dot.
- Controls use inline SVG icons. There is no status badge, no debug HUD, no
  counters and no `window.__wd`.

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
python3 tools/preview.py .
# open http://127.0.0.1:8765/
```

The preview bridge replays `preview/sample.txt` and logs page `send()` calls.
The sample is synthetic (a small generated mask, fake room/positions/markers),
not extracted from the game.

Test on a device with `droiddeckctl companion push . --app 3699590` after a
full game restart.

## Package rules

- Frontend files live in `page/`; `page/assets/` contains the bundled map and
  marker sprites.
- The only other runtime payload is `game/WINMM.dll` (`companion.json`
  `install.files`).
- `tools/pack.py` packs `companion.json`, `page/` and `game/` into the
  `.ddcompanion` zip; development files stay in the repository.
