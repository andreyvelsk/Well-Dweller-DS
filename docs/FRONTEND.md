# Frontend status and plan

## Current state: placeholder page

`page/index.html` is a deliberately small diagnostic stub. It proves the
package installs, the backend connects, and the three protocol lines arrive.
It does not draw a map and ships no images.

The stub:

- loads `/droiddeck/bridge.js` and uses only `droiddeck.onStatus` and
  `droiddeck.onMessage`;
- is plain HTML/CSS/JS compatible with Chromium 109 (DroidDeck's WebView);
- fits the 538×405 CSS px bottom screen and switches to a 2-column layout in
  portrait/narrow boxes;
- shows connection status, player cell, map position, saved room, opened cell
  count (characters `'2'` in the latest mask), marker count, packet counter and
  map/marker revisions;
- exposes `window.__wd` for debugging (`status`, `messages`, `types`, `state`,
  `map`, `markers`, `mapMaskOk`, `openedCells`, `markerCount`).

Preview it in a desktop browser with the synthetic sample data:

```sh
python3 tools/preview.py .
# open http://127.0.0.1:8765/
```

The page requests no permissions yet (`permissions: []`).

## Planned map page

The real frontend will be built from the working probe page (live map in grid
and painted styles, style switch saved in `localStorage`, auto-fit of the
opened-cell bbox, player marker/highlight from `map_marker_clamped`, live map
markers, waiting/connected states). Its protocol and geometry are documented
in [`PROTOCOL.md`](PROTOCOL.md).

Before replacing the stub, decide and implement how the map page gets its
visuals **without bundling game assets**:

- The package must not contain extracted game sprites, marker icons, map pages,
  screenshots, saves, `data.win` or other game-derived art. The probe package
  used extracted `s_map_small` / `s_map_zoom*` WebP files and marker PNGs; those
  must not be copied here.
- Allowed options for the future page:
  - read art from the game folder at runtime via `droiddeck.gameFileUrl()` /
    `droiddeck.readGameFile()` and add the `game-files:read` permission if the
    required files are available loose in the game folder;
  - have the game-side backend expose/generate the needed map and marker data
    (for example a local endpoint or files written inside the game prefix),
    keeping original artwork out of the package archive;
  - draw a fully procedural/schematic map from the `map_full` mask, player
    position and marker list without using game artwork (this already looks
    useful with only the `'2'` cell mask).
- Any new `install.files` payload must not include game assets either.
- Check the DroidDeck catalog rules and template `AGENTS.md` before publishing:
  pages must not rely on network access beyond the bridge, must stay within
  the 64 MiB / 4000 entry package limits, and must request only permissions
  they actually use.

Other follow-ups for the real page:

- render grid and painted styles from the live `map` mask (only `'2'` cells);
- use `state.map_marker_clamped` for the player marker at `(x*24, y*16)` grid
  or `(x*96, y*64)` painted, and highlight the current cell;
- draw markers from `markers.items` with `marker.x/y` + `sprite` (grid,
  scale ×0.25) or `marker.x_zoom/y_zoom` + `sprite_zoom` (painted, scale ×1.0),
  falling back to a dot for unknown sprites;
- keep a clear waiting state and never assume `map`/`markers` arrived before
  the page loaded (see the reconnect note in `PROTOCOL.md`);
- preview with `preview/sample.txt` and test on a device with
  `droiddeckctl companion push . --app 3699590` after a full game restart.

## Package rules recap

- No game assets anywhere in the package archive. `preview/sample.txt` is
  synthetic test data, not game data.
- Frontend files live in `page/`; the only runtime payload besides the page is
  `game/WINMM.dll` (`companion.json` `install.files`).
- `tools/pack.py` packs only `companion.json`, `page/` and `game/` into the
  `.ddcompanion` zip; development files stay in the repository.
