import test from "node:test";
import assert from "node:assert/strict";

import { GRID, STYLE, STYLE_STORAGE_KEY } from "../../page/js/config.js";
import { Camera } from "../../page/js/domain/camera.js";
import {
  isDrawnCell,
  computeMapBBox,
  validateMapMessage,
} from "../../page/js/domain/map-model.js";
import { extractMarkerItems } from "../../page/js/domain/markers.js";
import {
  validMapPos,
  getPlayerMapPos,
  getPlayerWorld,
} from "../../page/js/domain/player.js";
import {
  normalizeStyle,
  loadStylePreference,
  saveStylePreference,
} from "../../page/js/domain/style.js";

test("Camera: starts centered on the grid map with given zoom", () => {
  const cam = new Camera(1.5);
  assert.equal(cam.x, GRID.spriteW / 2);
  assert.equal(cam.y, GRID.spriteH / 2);
  assert.equal(cam.zoom, 1.5);
  assert.equal(cam.follow, false);
  assert.equal(cam.touched, false);
});

test("Camera: world and screen transforms are inverses", () => {
  const cam = new Camera(2);
  cam.x = 400;
  cam.y = 250;
  const viewW = 538;
  const viewH = 405;

  const screen = cam.worldToScreen(500, 300, viewW, viewH);
  assert.deepEqual(screen, {
    x: viewW / 2 + 200,
    y: viewH / 2 + 100,
  });
  const world = cam.screenToWorld(screen.x, screen.y, viewW, viewH);
  assert.ok(Math.abs(world.x - 500) < 1e-9);
  assert.ok(Math.abs(world.y - 300) < 1e-9);
});

test("Camera: clampTo allows one cell of overscroll and clamps the view", () => {
  const cam = new Camera(1);
  const worldW = 2580;
  const worldH = 900;
  const viewW = 538;
  const viewH = 405;

  const halfW = viewW / 2;
  const halfH = viewH / 2;
  const minX = halfW - GRID.cellW;
  const minY = halfH - GRID.cellH;
  const maxX = worldW - halfW + GRID.cellW;
  const maxY = worldH - halfH + GRID.cellH;

  cam.x = -10000;
  cam.y = -10000;
  cam.clampTo(worldW, worldH, viewW, viewH);
  assert.equal(cam.x, minX);
  assert.equal(cam.y, minY);

  cam.x = 10000;
  cam.y = 10000;
  cam.clampTo(worldW, worldH, viewW, viewH);
  assert.equal(cam.x, maxX);
  assert.equal(cam.y, maxY);

  cam.x = 1000;
  cam.y = 400;
  cam.clampTo(worldW, worldH, viewW, viewH);
  assert.equal(cam.x, 1000);
  assert.equal(cam.y, 400);
});

test("Camera: when the whole map fits, clampTo centers the camera", () => {
  const cam = new Camera(0.08);
  cam.x = 0;
  cam.y = 0;
  cam.clampTo(2580, 900, 538, 405);
  assert.equal(cam.x, 2580 / 2);
  assert.equal(cam.y, 900 / 2);
  assert.equal(cam.zoom, 0.08);
});

test("map-model: isDrawnCell only accepts mask '2'", () => {
  const mask = "0122x";
  assert.equal(isDrawnCell(mask, 0), false);
  assert.equal(isDrawnCell(mask, 1), false);
  assert.equal(isDrawnCell(mask, 2), true);
  assert.equal(isDrawnCell(mask, 3), true);
  assert.equal(isDrawnCell(mask, 4), false);
  assert.equal(isDrawnCell(mask, 99), false);
});

test("map-model: computeMapBBox covers drawn cells only", () => {
  assert.equal(computeMapBBox("0000111", 4), null);
  assert.equal(computeMapBBox("00000000", 4), null);

  const mask = "0000" + "0120" + "0000" + "0022";
  const bbox = computeMapBBox(mask, 4);
  assert.deepEqual(bbox, {
    x0: 2 * GRID.cellW,
    y0: 1 * GRID.cellH,
    x1: 4 * GRID.cellW,
    y1: 4 * GRID.cellH,
  });

  assert.deepEqual(computeMapBBox("12", 1, 10, 20), {
    x0: 0,
    y0: 20,
    x1: 10,
    y1: 40,
  });
});

test("map-model: validateMapMessage checks mask length and optional cols", () => {
  assert.equal(validateMapMessage(null, 3), null);
  assert.equal(validateMapMessage(undefined, 3), null);
  assert.equal(validateMapMessage({ mask: 123, len: 3 }, 3), null);

  assert.deepEqual(validateMapMessage({ mask: "012", len: 3, cols: 106 }, 4), {
    mask: "012",
    cols: 106,
    len: 3,
  });
  assert.deepEqual(validateMapMessage({ mask: "012", cols: 4 }, 3), {
    mask: "012",
    cols: 4,
    len: 3,
  });
  assert.deepEqual(validateMapMessage({ mask: "012", len: 0, cols: 0 }, 3), {
    mask: "012",
    cols: null,
    len: 3,
  });
  assert.deepEqual(validateMapMessage({ mask: "012", len: "3", cols: "4" }, 3), {
    mask: "012",
    cols: null,
    len: 3,
  });
  assert.equal(validateMapMessage({ mask: "012", len: 4 }, 3), null);
  assert.equal(validateMapMessage({ mask: "012", cols: 4 }, 4), null);
});

test("markers: extractMarkerItems supports items and markers alias", () => {
  assert.deepEqual(extractMarkerItems(null), []);
  assert.deepEqual(extractMarkerItems(undefined), []);
  assert.deepEqual(extractMarkerItems({}), []);
  assert.deepEqual(extractMarkerItems({ items: "bad" }), []);

  const items = [{ key: "1,2" }];
  const alias = [{ key: "3,4" }];
  assert.equal(extractMarkerItems({ items }), items);
  assert.equal(extractMarkerItems({ markers: alias }), alias);
  assert.equal(extractMarkerItems({ items, markers: alias }), items);
  assert.equal(extractMarkerItems({ items: "bad", markers: alias }), alias);
});

test("player: validMapPos rejects zero origin and non-finite values", () => {
  assert.equal(validMapPos(1, 2), true);
  assert.equal(validMapPos(0, 2.5), true);
  assert.equal(validMapPos(2.5, 0), true);
  assert.equal(validMapPos(0, 0), false);
  assert.equal(validMapPos(NaN, 1), false);
  assert.equal(validMapPos(1, Infinity), false);
  assert.equal(validMapPos("1", 2), false);
  assert.equal(validMapPos(null, 2), false);
});

test("player: getPlayerMapPos prefers clamped marker, then map_pos, then derivation", () => {
  assert.equal(getPlayerMapPos(null), null);
  assert.equal(getPlayerMapPos({}), null);

  assert.deepEqual(
    getPlayerMapPos({
      map_marker_clamped: { x: 48.5, y: 23.25 },
      map_pos: { x: 1, y: 2 },
      room_origin: { x: 10, y: 20 },
      player: { x: 2560, y: 1440 },
    }),
    { x: 48.5, y: 23.25 }
  );

  assert.deepEqual(
    getPlayerMapPos({
      map_marker_clamped: { x: 0, y: 0 },
      map_pos: { x: 10, y: 20 },
      room_origin: { x: 1, y: 2 },
      player: { x: 2560, y: 1440 },
    }),
    { x: 10, y: 20 }
  );

  assert.deepEqual(
    getPlayerMapPos({
      map_pos: { x: 0, y: 0 },
      room_origin: { x: 10, y: 20 },
      player: { x: 2560, y: 1440 },
    }),
    { x: 11, y: 21 }
  );

  assert.deepEqual(
    getPlayerMapPos({
      map_marker_clamped: { x: NaN, y: 5 },
      map_pos: { x: null, y: 5 },
      room_origin: { x: 0.5, y: 0.25 },
      player: { x: 1280, y: 720 },
    }),
    { x: 1, y: 0.75 }
  );

  assert.equal(
    getPlayerMapPos({
      room_origin: { x: 1, y: "2" },
      player: { x: 1, y: 2 },
    }),
    null
  );
  assert.equal(
    getPlayerMapPos({
      room_origin: { x: NaN, y: 2 },
      player: { x: 1, y: 2 },
    }),
    null
  );
});

test("player: getPlayerWorld scales fractional cells to canonical pixels", () => {
  assert.equal(getPlayerWorld(null), null);
  const world = getPlayerWorld({ map_marker_clamped: { x: 48.5, y: 23.25 } });
  assert.deepEqual(world, {
    x: 48.5 * GRID.cellW,
    y: 23.25 * GRID.cellH,
  });
});

test("style: normalizeStyle only accepts painted", () => {
  assert.equal(normalizeStyle("painted"), STYLE.PAINTED);
  assert.equal(normalizeStyle("grid"), STYLE.GRID);
  assert.equal(normalizeStyle("cell"), STYLE.GRID);
  assert.equal(normalizeStyle("PAINTED"), STYLE.GRID);
  assert.equal(normalizeStyle(null), STYLE.GRID);
  assert.equal(normalizeStyle(undefined), STYLE.GRID);
});

test("style: preferences load, save and tolerate storage failures", (t) => {
  const store = new Map();
  const fakeStorage = {
    getItem(key) {
      return store.has(key) ? store.get(key) : null;
    },
    setItem(key, value) {
      store.set(key, value);
    },
  };
  const previous = Object.getOwnPropertyDescriptor(globalThis, "localStorage");
  t.after(() => {
    if (previous) Object.defineProperty(globalThis, "localStorage", previous);
    else delete globalThis.localStorage;
  });
  Object.defineProperty(globalThis, "localStorage", {
    value: fakeStorage,
    configurable: true,
    writable: true,
  });

  assert.equal(loadStylePreference(), STYLE.GRID);

  store.set(STYLE_STORAGE_KEY, "painted");
  assert.equal(loadStylePreference(), STYLE.PAINTED);

  store.set(STYLE_STORAGE_KEY, "grid");
  assert.equal(loadStylePreference(), STYLE.GRID);

  store.set(STYLE_STORAGE_KEY, "cell");
  assert.equal(loadStylePreference(), STYLE.GRID);

  store.set(STYLE_STORAGE_KEY, "unknown");
  assert.equal(loadStylePreference(), STYLE.GRID);

  saveStylePreference(STYLE.PAINTED);
  assert.equal(store.get(STYLE_STORAGE_KEY), STYLE.PAINTED);
  saveStylePreference(STYLE.GRID);
  assert.equal(store.get(STYLE_STORAGE_KEY), STYLE.GRID);

  Object.defineProperty(globalThis, "localStorage", {
    value: {
      getItem() {
        throw new Error("blocked");
      },
      setItem() {
        throw new Error("blocked");
      },
    },
    configurable: true,
    writable: true,
  });
  assert.equal(loadStylePreference(), STYLE.GRID);
  assert.doesNotThrow(() => saveStylePreference(STYLE.PAINTED));
});
