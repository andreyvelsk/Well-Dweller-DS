# Companion protocol

The game-side backend connects to DroidDeck's loopback link and writes UTF-8
JSON objects, one per line (`\n` terminated). The page receives each line as a
string via `droiddeck.onMessage(fn)`.

- Link: `tcp://127.0.0.1:27341`, framing `lines`, `token: true`.
- On connect the backend's **first line is the token** (`DROIDDECK_COMPANION_TOKEN`
  followed by `\n`); DroidDeck closes the connection if that is not received
  within 3 seconds.
- The port can be overridden with `DROIDDECK_COMPANION_PORT`; the default is
  27341.
- All messages are **complete snapshots** for their topic. Never treat a `map`
  or `markers` line as a diff.
- Messages are produced by the backend modules under `native/src/`; field-level
  details of the memory reading are in [`native/README.md`](../native/README.md).

Game-to-page message types are `hello`, `state`, `map`, `markers` and
`travel_result`. Page-to-game commands are JSON lines described under
[Commands (page → game)](#commands-page--game).

## `hello`

Identity and capability snapshot sent right after the token, again whenever
the backend state changes or `map`/`markers` are (re)discovered, and as part
of the backend's periodic snapshot refresh (~5 s, same content).

```json
{"type":"hello","dll":"0.6.0","protocol":1,
 "profile":"well-dweller-1.0-2026.09.30",
 "profile_name":"Well Dweller 1.0 (v. 9.30.2026)",
 "game_version":"1.0","game_build":"9.30.2026",
 "profile_source":"fallback","profile_match":false,
 "exe_sha256":"<64 hex chars or empty>","exe_size":12345678,
 "status":"waiting_for_game",
 "capabilities":{"state":false,"map":false,"markers":false,"commands":true}}
```

| Field | Type | Meaning |
| --- | --- | --- |
| `dll` | string | Backend DLL version. |
| `protocol` | integer | Wire protocol version (`1`). |
| `profile` | string | Selected memory-layout profile id. |
| `profile_name` | string | Human-readable profile name. |
| `game_version`, `game_build` | string | Game version targeted by the profile. |
| `profile_source` | string | `exact` when the executable SHA-256 matched a profile, otherwise `fallback`. |
| `profile_match` | boolean | `true` only for an exact executable hash match. |
| `exe_sha256`, `exe_size` | string, integer | Fingerprint of `WellDweller.exe` (useful in diagnostics when `profile_match` is false). |
| `status` | string | One of `waiting_for_game`, `loading_save`, `searching_map`, `live_no_markers`, `live`. The steady state with live markers is `live`. |
| `capabilities.state` | boolean | Globals anchor is known and `state` lines are being produced. |
| `capabilities.map` | boolean | Live `map_full` mask is available. |
| `capabilities.markers` | boolean | Live marker table is available (enabled in the bundled profile). |
| `capabilities.commands` | boolean | Backend accepts page commands (`travel`); true when the profile enables both fast travel and markers. A command still fails with `not_ready`/`unknown_tent` until live gameplay data is available. |

The page treats `hello` as an informational snapshot. A `fallback` profile is
normal for builds shipped before the executable hash was recorded; after a
while without live data the page shows a hint to update the companion.

## `state`

Sent every ~200 ms (5 Hz) once the globals anchor is found. Values that could
not be read are `null`.

```json
{"type":"state","t":1798656911.800,"pid":304,"globals_anchor":"0x20708220",
 "player":{"x":1637.0,"y":1561.99},
 "raw_player":{"x":1637.0,"y":1561.99},
 "room_origin":{"x":48.0,"y":22.0},
 "saved_room":"AN_04",
 "map_pos":{"x":48.639453125,"y":23.084670766},
 "map_marker_clamped":{"x":48.639,"y":23.084},
 "cell":[48,23],
 "gametime":1585500.0,"currency":67.0,"map_rev":2}
```

| Field | Type | Meaning |
| --- | --- | --- |
| `t` | number | Unix time in seconds (millisecond precision). |
| `pid` | integer | Windows PID inside the Wine prefix (not the Linux `/proc` PID). |
| `globals_anchor` | string | Address of the located globals block (`0x...`, diagnostic). |
| `player` | `{x,y}` / `null` | Live player coordinates in the current room after zero-spike filtering. |
| `raw_player` | `{x,y}` / `null` | Unfiltered player coordinates as read from memory. |
| `room_origin` | `{x,y}` / `null` | Live map origin (`cur_x`/`cur_y`) of the current room. |
| `saved_room` | string / `null` | Room name from the loaded save snapshot (not updated on every room transition). |
| `map_pos` | `{x,y}` / `null` | Map coordinates: `room_origin + player / (2560, 1440)`. |
| `map_marker_clamped` | `{x,y}` / `null` | Game's clamped map marker position (from the globals block at `+0x70/+0x80`), used for the player marker in both map styles. |
| `cell` | `[col,row]` / `null` | `[floor(map_pos.x), floor(map_pos.y)]` — cell in the 106-column `map_full` grid. |
| `gametime` | number / `null` | In-game time value; may stop ticking while paused or in menus. |
| `currency` | number / `null` | In-game currency. |
| `map_rev` | integer | Revision of the `map_full` string known to the backend. |

Geometry used by `state`:

- `map_pos = room_origin + player / (2560, 1440)`;
- `cell = [floor(map_pos.x), floor(map_pos.y)]`, index `row * 106 + col` in the
  map mask.

## `map`

Sent on first read of the live `map_full` string, whenever the mask changes,
on reconnect, and in the periodic snapshot refresh (~5 s). The full mask is
always included; identical periodic snapshots do not change `rev`.

```json
{"type":"map","map":{
 "len":6719,"cols":106,"rev":2,"nz":77,
 "hash":"4c829feb8bc05e7f",
 "desc":"0x1b4840e0",
 "slots":["0x121bdf0","0x1bc70cd0","0x1f478e10"],
 "mask":"000...6719 characters of 0/1/2..."}}
```

| Field | Type | Meaning |
| --- | --- | --- |
| `len` | integer | Length of `mask` (from the active profile; 6719 for build 1.0). |
| `cols` | integer | Grid columns used to index `mask` (106 for build 1.0). |
| `rev` | integer | Monotonic revision; increases on mask changes (and may increase when the live object is re-adopted without a mask change — compare the mask itself). |
| `nz` | integer | Number of non-`0` characters in the mask (diagnostic). |
| `hash` | string | 16-hex FNV-1a 64 hash of the mask in the DLL (diagnostic; not the MD5 of the save). |
| `desc` | string | Descriptor address of the adopted GameMaker string (diagnostic). |
| `slots` | string[] | RValue slot addresses that point at the descriptor (diagnostic; may contain a false match). |
| `mask` | string | Full `map_full` mask: `0` hidden, `1` rim, `2` cell drawn by the game map. One character per cell, 106 columns, `row * 106 + col`; the last row is partial. |

Rendering-relevant rules (verified against the in-game map; kept here for the
future map page):

- The game draws explored cells (`mask[row*106 + col] === '2'`) fully opaque.
  Neighbouring map art just outside the explored boundary remains faintly
  visible and fades out over roughly 6 canonical px (a soft edge), which the
  companion reproduces with a feathered mask. `'1'` marks rim cells of the
  explored region in the mask data and `'0'` is hidden; neither is drawn as a
  full cell.
- The map has 106 columns and up to 64 rows (6719 characters total; the last
  row has 41 cells).

## `markers`

Sent on first read of the live `_map_mark_wrapper` table, whenever the
complete list changes (marker added, removed or edited in the in-game map),
and in the periodic snapshot refresh (~5 s). Identical refreshes keep the same
`rev`. Read from live game memory, not the save file.

```json
{"type":"markers","rev":1,"count":5,"items":[
  {"key":"49,23","room":"AN_04",
   "sprite":"s_marker_map_save","sprite_zoom":"s_marker_map_save",
   "x":49,"y":23,"x_zoom":49,"y_zoom":22.5,
   "wave":false,"animate":true,"animate_small":false,"destroy":false,
   "image_index":0}
]}
```

| Field | Type | Meaning |
| --- | --- | --- |
| `rev` | integer | Revision of the marker list known to the backend. |
| `count` | integer | Number of items in `items`. |
| `items` | array | Complete current marker list, sorted by `key`. |
| `items[].key` | string | Marker key (for example `49,23` or a custom key). |
| `items[].room` | string | Room identifier stored in the marker. |
| `items[].sprite` | string | Sprite name used for the grid map style. |
| `items[].sprite_zoom` | string | Sprite name used for the painted map style. |
| `items[].x`, `y` | number | Coordinates for the grid map style. |
| `items[].x_zoom`, `y_zoom` | number | Coordinates for the painted map style. |
| `items[].wave`, `animate`, `animate_small`, `destroy` | boolean | Sprite/behaviour flags from the game's marker struct. |
| `items[].image_index` | number | Sprite frame index (`0` when unavailable). |

Unknown sprite names should fall back to a simple drawn marker/dot on the
page.

## Map style geometry (used by the frontend camera)

These are the verified coordinates of the game's two map styles. **Art is not
shipped in this package**; the future page must obtain any game artwork from
the game at runtime (see [`FRONTEND.md`](FRONTEND.md)).

- **Grid style**
  - Cell `(col,row)` maps to a 24×16 px cell starting at `(3 + col*24, 3 + row*16)`
    in the game's grid map sprite (room art is inset 3 px).
  - Player marker uses `map_marker_clamped` at `(x*24, y*16)` px (origin `(0,0)`).
  - Marker sprites are drawn at `(marker.x*24, marker.y*16)` and scaled ×0.25
    relative to the painted sprite scale.
- **Painted style**
  - Three pages laid side by side at `x = 0, 3440, 6880` (world 10320×3520).
  - Cell `(col,row)` maps to `(col*96, row*64)` (96×64 px, origin `(0,0)`),
    clipped to the same `'2'` cells.
  - Page seams (`3440/96` is not an integer) cut a few cells; draw all pages
    together at their offsets into one clip rather than per-cell crops.
  - Player marker uses `map_marker_clamped` at `(x*96, y*64)` px.
  - Marker sprites use `marker.x_zoom/y_zoom` and `marker.sprite_zoom` at scale
    ×1.0.

In both styles the view auto-fits the bounding box of the opened (`'2'`) cells
to the visible area (reference max scale: 2.0 grid, 0.75 painted).

## Commands (page → game)

The page may send UTF-8 JSON objects, one per line (`\n`-terminated), over the
same loopback link. The package requests the `commands` permission for this
(alongside `game-files:read` for runtime artwork extraction). Incoming data is
line-buffered in the DLL across `recv` chunks; multiple lines in one chunk and
a line split across chunks are handled. Empty lines are ignored. Malformed
JSON lines are logged and ignored; a valid command with an unknown `type`
returns an error result.

### `travel`

Fast-travel to a save-tent marker on the live in-game map (the "hold A on a
tent" fast-travel action), without opening the map:

```json
{"type":"travel","key":"49,23","room":"AN_04"}
```

| Field | Type | Meaning |
| --- | --- | --- |
| `type` | string | Must be `"travel"`. |
| `room` | string | Required target room from the tent marker, e.g. `"AN_04"`. |
| `key` | string | Optional marker key, e.g. `"49,23"`; when present it must match too. |

The backend validates the target against the live `markers` list before
writing anything: the marker must have `sprite` or `sprite_zoom` equal to
`s_marker_map_save`, its `room` must equal the requested room (and `key` when
provided), and its live room RValue must be a valid non-empty string. It then
locates the live `o_Game_Control` instance (cached, rescanned on validation
failure), sets `tel_room` to the marker's room string (retaining the YYString
reference), sets `load_text = 1.0` and `alarm[1] = 2`, which makes the game run
its own room transition. The current game must be loaded and ready; commands
are rejected otherwise.

### `travel_result`

Sent to the page for every `travel` attempt and for valid commands with an
unknown type:

```json
{"type":"travel_result","ok":true,"room":"AN_04"}
{"type":"travel_result","ok":false,"room":"AN_04","error":"unknown_tent"}
```

| Field | Type | Meaning |
| --- | --- | --- |
| `ok` | boolean | `true` when the travel was triggered. |
| `room` | string | Matched room on success; the requested room (or `""`) on failure. |
| `error` | string | Present only when `ok` is `false`. |

Error codes:

| `error` | Meaning |
| --- | --- |
| `invalid_command` | Reserved for malformed commands (currently malformed lines are ignored). |
| `unknown_command` | Valid JSON command with a `type` other than `"travel"`. |
| `missing_room` | `travel` command without a non-empty `room`. |
| `not_ready` | Game save is not ready (intro/loading/no live gameplay yet). |
| `markers_unavailable` | Live `_map_mark_wrapper` marker table could not be read. |
| `unknown_tent` | No live save-tent marker matched `room` (and `key`), or its room RValue is invalid. |
| `travel_disabled` | Active profile has fast travel disabled. |
| `game_control_unavailable` | Live `o_Game_Control` or its variable hash could not be found. |
| `write_failed` | Writing the game memory (string refcount, `tel_room`, `load_text`, alarm) failed. |

Page behaviour: the page sends `travel` only after the user holds a save-tent
marker (`s_marker_map_save` in `sprite` or `sprite_zoom`) on the map for
~2 seconds (touch or mouse), once per press, and only when the bridge exposes
`droiddeck.send` with the `commands` permission and the backend has not
reported `capabilities.commands: false`. On `travel_result` `ok:true` it just
clears the hold indicator; on `ok:false` it clears the indicator and shows a
short toast describing the error (for example `unknown_tent` → "Save tent is
no longer available."). If the bridge or permission is missing, or `send()`
returns `false`/throws, the page shows "Fast travel unavailable." instead of
retrying.

## Connection notes

- The backend reconnects every 500 ms if the listener is absent or the
  connection closes.
- Every connection starts with the token, then `hello`.
- `state` lines continue on every connection once the anchor is known.
- Cached `hello`/`map`/`markers` snapshots are re-sent on reconnect and
  refreshed every ~5 seconds on the existing connection, so a page/WebView
  reload recovers without a game restart (and without waiting for a new TCP
  connection, which DroidDeck keeps open across page reloads).
- Page-to-game commands are accepted (package permission `commands`); `travel`
  is handled as described above. The link framing stays newline-delimited in
  both directions.
