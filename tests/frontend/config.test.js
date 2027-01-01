import test from "node:test";
import assert from "node:assert/strict";

import {
  STYLE,
  GRID,
  PAINTED,
  DEFAULT_ZOOM,
  MIN_ZOOM,
  MAX_ZOOM,
  MARKER_SCALE,
  STYLE_STORAGE_KEY,
  DATA_WIN_URL,
  GRID_SPRITE,
  MAP_SPRITES,
  PLAYER_SPRITES,
  PLAYER_ICON_SPRITE,
  PLAYER_RING_SPRITE,
  MARKER_SPRITE_RX,
  REQUIRED_SPRITES,
} from "../../page/js/config.js";

test("config: geometry and style constants", () => {
  assert.deepEqual(STYLE, { GRID: "grid", PAINTED: "painted" });
  assert.equal(Object.isFrozen(STYLE), true);
  assert.equal(Object.isFrozen(GRID), true);
  assert.deepEqual(GRID, {
    cellW: 24,
    cellH: 16,
    originX: 3,
    originY: 3,
    cols: 106,
    mapLen: 6719,
    spriteW: 2580,
    spriteH: 900,
  });
  assert.equal(PAINTED.pageW, 3440);
  assert.equal(PAINTED.pageH, 3520);
  assert.equal(PAINTED.scale, 4);
  assert.deepEqual(
    PAINTED.pages.map((p) => [p.name, p.x]),
    [
      ["s_map_zoom", 0],
      ["s_map_zoom2", 3440],
      ["s_map_zoom3", 6880],
    ]
  );
  assert.equal(MARKER_SCALE, 0.25);
  assert.equal(STYLE_STORAGE_KEY, "wd_map_style");
  assert.equal(DATA_WIN_URL, "/game/data.win");
  assert.equal(DEFAULT_ZOOM.grid, 0.9);
  assert.equal(DEFAULT_ZOOM.painted, 3.0);
  assert.ok(MIN_ZOOM.grid < MIN_ZOOM.painted);
  assert.equal(MAX_ZOOM.grid, 4.5);
  assert.equal(MAX_ZOOM.painted, 4.5);
});

test("config: sprite lists and marker regex", () => {
  assert.equal(GRID_SPRITE, "s_map_small");
  assert.deepEqual(MAP_SPRITES, [
    "s_map_small",
    "s_map_zoom",
    "s_map_zoom2",
    "s_map_zoom3",
    "s_map_grid",
  ]);
  assert.deepEqual(PLAYER_SPRITES, ["s_player_map_ic", "s_marker_map_zoom2"]);
  assert.equal(PLAYER_ICON_SPRITE, "s_player_map_ic");
  assert.equal(PLAYER_RING_SPRITE, "s_marker_map_zoom2");

  for (const name of [
    "s_star",
    "s_star1",
    "s_star42",
    "s_lockicon",
    "s_lockicon2",
    "s_marker_map_save",
    "s_marker_map_zoom2",
    "s_map_major_mark",
    "s_map_major_mark2",
    "s_item_marker_1",
    "s_pearl_map",
    "s_spirits_icon",
    "s_castle_icon",
  ]) {
    assert.equal(MARKER_SPRITE_RX.test(name), true, name);
  }
  for (const name of [
    "s_map_small",
    "s_player_map_ic",
    "s_star1x",
    "x_s_star",
    "s_item",
    "",
  ]) {
    assert.equal(MARKER_SPRITE_RX.test(name), false, name);
  }

  for (const name of [
    "s_map_small",
    "s_map_zoom",
    "s_map_zoom2",
    "s_map_zoom3",
    "s_player_map_ic",
    "s_marker_map_zoom2",
  ]) {
    assert.ok(REQUIRED_SPRITES.includes(name));
  }
});
