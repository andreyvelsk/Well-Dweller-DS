// Shared configuration constants.
//
// Canonical world units are grid-map pixels (24x16 per cell). Painted map
// pages are 4x larger (96x64 per cell) and are drawn scaled by 1/4 into the
// same canonical coordinate system, so both styles share one camera.

export const STYLE = Object.freeze({
  GRID: "grid",
  PAINTED: "painted",
});

export const GRID = Object.freeze({
  cellW: 24,
  cellH: 16,
  originX: 3,
  originY: 3,
  cols: 106,
  mapLen: 6719,
  spriteW: 2580,
  spriteH: 900,
});

export const PAINTED = Object.freeze({
  pageW: 3440,
  pageH: 3520,
  scale: 4,
  pages: Object.freeze([
    Object.freeze({ name: "s_map_zoom", x: 0 }),
    Object.freeze({ name: "s_map_zoom2", x: 3440 }),
    Object.freeze({ name: "s_map_zoom3", x: 6880 }),
  ]),
});

export const DEFAULT_ZOOM = Object.freeze({ grid: 0.9, painted: 3.0 });
export const MIN_ZOOM = Object.freeze({ grid: 0.08, painted: 0.15 });
export const MAX_ZOOM = Object.freeze({ grid: 4.5, painted: 4.5 });

export const MARKER_SCALE = 0.25; // marker sprite px -> canonical px
export const MAP_EDGE_FEATHER = 6; // canonical px soft fade outside explored cells
export const MAP_EDGE_ALPHA = 0.55; // alpha at the explored edge, fading to 0
export const STYLE_STORAGE_KEY = "wd_map_style";
export const DATA_WIN_URL = "/game/data.win";

// Fast travel via save-tent markers (hold on the tent icon ~2 s, like holding
// A in the in-game map).
export const TRAVEL_SPRITE = "s_marker_map_save";
export const TRAVEL_HOLD_MS = 2000;
export const TRAVEL_HOLD_SCALE = 2; // held tent sprite + progress outline scale
export const TRAVEL_MOVE_TOLERANCE = 12; // CSS px of finger movement before hold cancels
export const TRAVEL_HIT_PADDING = 8; // CSS px added around the marker sprite
export const TRAVEL_HIT_MIN_SIZE = 36; // CSS px minimum touch target side

export const GRID_SPRITE = "s_map_small";
// Faint tiled background grid behind the map (same sprite the game draws
// behind its map screen). The game tiles the 100x100 sprite at 2/3 scale in
// map/world coordinates, so one tile spans 66.667 canonical px and pans/zooms
// with the map.
export const GRID_BACKDROP = Object.freeze({
  sprite: "s_map_grid",
  tile: 200 / 3,
  opacity: 0.35,
});
export const MAP_SPRITES = Object.freeze([
  "s_map_small",
  "s_map_zoom",
  "s_map_zoom2",
  "s_map_zoom3",
  GRID_BACKDROP.sprite,
]);
export const PLAYER_SPRITES = Object.freeze([
  "s_player_map_ic",
  "s_marker_map_zoom2",
]);
export const PLAYER_ICON_SPRITE = "s_player_map_ic";
export const PLAYER_RING_SPRITE = "s_marker_map_zoom2";
export const MARKER_SPRITE_RX = /^(s_star\d*|s_lockicon\d*|s_marker_map.*|s_map_major_mark.*|s_item_marker.*|s_pearl_map|s_spirits_icon|s_castle_icon)$/;
export const REQUIRED_SPRITES = Object.freeze([
  GRID_SPRITE,
  "s_map_zoom",
  "s_map_zoom2",
  "s_map_zoom3",
  GRID_BACKDROP.sprite,
  PLAYER_ICON_SPRITE,
  PLAYER_RING_SPRITE,
]);
