import test from "node:test";
import assert from "node:assert/strict";

import { App } from "../../page/js/app/app.js";
import { STYLE, STYLE_STORAGE_KEY, DEFAULT_ZOOM } from "../../page/js/config.js";
import {
  makeCanvasElement,
  makeClassList,
  makeElement,
} from "./helpers.js";

function createApp(t, options = {}) {
  const previousDoc = globalThis.document;
  const previousWin = globalThis.window;
  const previousRaf = globalThis.requestAnimationFrame;
  const previousStorage = Object.getOwnPropertyDescriptor(globalThis, "localStorage");

  const store = options.store || new Map();
  const queue = [];
  let rafId = 0;
  const raf = (fn) => {
    queue.push(fn);
    return ++rafId;
  };

  const elements = {
    map: makeCanvasElement(),
    empty: makeElement(),
    emptyTitle: makeElement(),
    emptySub: makeElement(),
    playerMarker: makeElement(),
    styleBtn: makeElement(),
    followBtn: makeElement(),
  };

  const document = {
    body: { classList: makeClassList() },
    documentElement: { clientWidth: 538, clientHeight: 405 },
    getElementById(id) {
      return elements[id] || null;
    },
    createElement(tag) {
      assert.equal(tag, "canvas");
      return makeCanvasElement();
    },
  };

  const window = {
    innerWidth: 538,
    innerHeight: 405,
    devicePixelRatio: 1,
    visualViewport: null,
    addEventListener() {},
    setInterval() {
      return 1;
    },
    clearInterval() {},
    requestAnimationFrame: raf,
  };

  const localStorage = {
    getItem(key) {
      return store.has(key) ? store.get(key) : null;
    },
    setItem(key, value) {
      store.set(key, value);
    },
  };

  globalThis.document = document;
  globalThis.window = window;
  globalThis.requestAnimationFrame = raf;
  Object.defineProperty(globalThis, "localStorage", {
    value: localStorage,
    configurable: true,
    writable: true,
  });

  const app = new App(document);
  const flushFrame = () => {
    assert.ok(queue.length > 0, "expected queued animation frame");
    const fn = queue.shift();
    return fn(1000);
  };

  t.after(() => {
    if (previousDoc === undefined) delete globalThis.document;
    else globalThis.document = previousDoc;
    if (previousWin === undefined) delete globalThis.window;
    else globalThis.window = previousWin;
    if (previousRaf === undefined) delete globalThis.requestAnimationFrame;
    else globalThis.requestAnimationFrame = previousRaf;
    if (previousStorage) Object.defineProperty(globalThis, "localStorage", previousStorage);
    else delete globalThis.localStorage;
  });

  return { app, elements, document, window, queue, store, raf, flushFrame };
}

test("App: constructor wires initial state from stored style", (t) => {
  const store = new Map([[STYLE_STORAGE_KEY, "painted"]]);
  const { app } = createApp(t, { store });
  assert.equal(app.style, STYLE.PAINTED);
  assert.equal(app.camera.zoom, DEFAULT_ZOOM.painted);
  assert.equal(app.mapMask, null);
  assert.equal(app.mapLen, 6719);
  assert.equal(app.cols, 106);
  assert.deepEqual(app.markerItems, []);
  assert.equal(app.state, null);
  assert.equal(app.assetsReady, false);
  assert.equal(app.renderQueued, false);
  assert.equal(app.renderer.viewW, 538);
  assert.equal(app.renderer.viewH, 405);
});

test("App: handleLine dispatches protocol messages and ignores malformed lines", (t) => {
  const { app, queue } = createApp(t);

  app.handleLine("not json");
  app.handleLine("null");
  assert.equal(app.state, null);
  assert.equal(app.mapMask, null);
  assert.equal(queue.length, 0);

  app.handleLine(JSON.stringify({ type: "hello", status: "live", capabilities: {} }));
  assert.equal(app.backendInfo.status, "live");

  // Use a synthetic map length that passes validation.
  const mask = "00022002";
  app.handleLine(JSON.stringify({ type: "map", map: { mask, len: 8, cols: 4 } }));
  assert.equal(app.mapMask, mask);
  assert.equal(app.cols, 4);
  assert.equal(app.mapLen, 8);

  app.handleLine(JSON.stringify({ type: "markers", items: [{ key: "1,2", x: 1, y: 2 }] }));
  assert.deepEqual(app.markerItems, [{ key: "1,2", x: 1, y: 2 }]);

  app.handleLine(JSON.stringify({ type: "state", map_marker_clamped: { x: 50, y: 25 } }));
  assert.equal(app.state.map_marker_clamped.x, 50);
  assert.deepEqual(app.playerTarget, { x: 50 * 24, y: 25 * 16 });

  // Unknown message types are ignored.
  app.handleLine(JSON.stringify({ type: "unknown", value: 1 }));
  assert.equal(app.state.map_marker_clamped.y, 25);
});

test("App: handleMap validates masks, computes bbox and avoids redundant renders", (t) => {
  const { app, queue, flushFrame } = createApp(t);

  app.handleMap({ mask: "bad", len: 5, cols: 4 });
  assert.equal(app.mapMask, null);

  const mask = "0002" + "2000";
  app.handleMap({ mask, len: 8, cols: 4 });
  assert.equal(app.mapMask, mask);
  assert.equal(app.cols, 4);
  assert.equal(app.mapLen, 8);
  assert.deepEqual(app.mapBBox, {
    x0: 0,
    y0: 0,
    x1: 4 * 24,
    y1: 2 * 16,
  });
  assert.equal(app.gridLayer.dirty, true);
  assert.equal(queue.length, 1);
  flushFrame();
  assert.equal(app.renderQueued, false);

  app.gridLayer.dirty = false;
  app.handleMap({ mask, len: 8, cols: 4 });
  assert.equal(app.gridLayer.dirty, false);
  assert.equal(queue.length, 0);

  // Missing cols keeps the previous column count.
  const mask2 = "2".repeat(12);
  app.handleMap({ mask: mask2, len: 12 });
  assert.equal(app.mapMask, mask2);
  assert.equal(app.cols, 4);
  assert.equal(app.mapLen, 12);
  assert.equal(queue.length, 1);
});

test("App: handleMarkers uses complete snapshots and deduplicates identical lists", (t) => {
  const { app, queue, flushFrame } = createApp(t);

  app.handleMarkers({ items: [{ key: "a", x: 1, y: 2 }] });
  assert.deepEqual(app.markerItems, [{ key: "a", x: 1, y: 2 }]);
  assert.equal(queue.length, 1);
  flushFrame();
  assert.equal(queue.length, 0);

  app.handleMarkers({ items: [{ key: "a", x: 1, y: 2 }] });
  assert.equal(queue.length, 0);

  app.handleMarkers({ markers: [{ key: "b", x: 3, y: 4 }] });
  assert.deepEqual(app.markerItems, [{ key: "b", x: 3, y: 4 }]);
  assert.equal(queue.length, 1);
  flushFrame();

  app.handleMarkers({});
  assert.deepEqual(app.markerItems, []);
  assert.equal(queue.length, 1);
});

test("App: handleHello updates deduplicated backend info and timestamp", (t) => {
  const { app } = createApp(t);
  const info = { type: "hello", status: "live", capabilities: { state: true } };
  app.handleHello(info);
  assert.equal(app.backendInfo, info);
  assert.ok(app.backendInfoAt > 0);

  app.backendInfoAt = 123;
  const copy = { ...info, capabilities: { ...info.capabilities } };
  app.handleHello(copy);
  assert.equal(app.backendInfo, copy);
  assert.equal(app.backendInfoAt, 123);

  app.handleHello({ ...copy, status: "searching_map" });
  assert.ok(app.backendInfoAt > 123);
  assert.equal(app.backendInfo.status, "searching_map");
});

test("App: initial state centers on player and enables smooth target", (t) => {
  const { app, document, queue } = createApp(t);
  const state = { map_marker_clamped: { x: 50, y: 25 } };
  app.handleState(state);
  assert.equal(app.state, state);
  assert.deepEqual(app.playerTarget, { x: 1200, y: 400 });
  assert.deepEqual(app.smoothPlayer, { x: 1200, y: 400 });
  assert.equal(app.initialCentered, true);
  assert.equal(app.camera.x, 1200);
  assert.equal(app.camera.y, 400);
  assert.equal(document.body.classList.contains("snapping"), true);
  assert.equal(queue.length, 2); // snapOverlay + requestRender
});

test("App: following state triggers animation and updates player target", (t) => {
  const { app, queue } = createApp(t);
  app.camera.follow = true;
  app.handleState({ map_marker_clamped: { x: 50, y: 25 } });
  assert.deepEqual(app.playerTarget, { x: 1200, y: 400 });
  assert.deepEqual(app.smoothPlayer, { x: 1200, y: 400 });
  assert.equal(app.animFrame != null, true);
  assert.equal(queue.length, 1);

  app.handleState({ map_marker_clamped: { x: 55, y: 27 } });
  assert.deepEqual(app.playerTarget, { x: 55 * 24, y: 27 * 16 });
  assert.deepEqual(app.smoothPlayer, { x: 1200, y: 400 });
  assert.equal(queue.length, 1);
});

test("App: centerAndFollow targets player, bbox or world center", (t) => {
  const { app, elements, queue } = createApp(t);

  app.state = { map_marker_clamped: { x: 50, y: 25 } };
  app.toggleStyle();
  assert.equal(app.style, STYLE.PAINTED);
  app.setStyle(STYLE.GRID);
  app.camera.x = 100;
  app.camera.y = 100;
  queue.length = 0;
  app.renderQueued = false;

  app.centerAndFollow();
  assert.equal(app.camera.follow, true);
  assert.deepEqual(app.playerTarget, { x: 1200, y: 400 });
  assert.deepEqual(app.smoothPlayer, { x: 1200, y: 400 });
  assert.equal(app.camera.x, 1200);
  assert.equal(app.camera.y, 400);
  assert.equal(app.initialCentered, true);
  assert.equal(elements.followBtn.getAttribute("aria-pressed"), "true");
  assert.equal(elements.followBtn.classList.contains("active"), true);
  assert.equal(queue.length, 2);

  app.disableFollow();
  assert.equal(app.camera.follow, false);
  assert.equal(app.smoothPlayer, null);
  assert.equal(elements.followBtn.getAttribute("aria-pressed"), "false");
  assert.equal(elements.followBtn.classList.contains("active"), false);

  // Map bbox center when no player is available.
  app.state = null;
  app.mapBBox = { x0: 100, y0: 50, x1: 300, y1: 250 };
  app.camera.zoom = 4;
  queue.length = 0;
  app.centerAndFollow();
  assert.equal(app.camera.x, 200);
  assert.equal(app.camera.y, 150);

  // World center fallback.
  app.mapBBox = null;
  app.camera.x = 0;
  app.camera.y = 0;
  app.centerAndFollow();
  assert.equal(app.camera.x, 2580 / 2);
  assert.equal(app.camera.y, 900 / 2);
});

test("App: toggleStyle persists preference, matches default zoom and clamps touched zoom", (t) => {
  const { app, elements, queue, store, document } = createApp(t);

  app.setStyle(STYLE.GRID);
  assert.equal(queue.length, 0);
  assert.equal(app.style, STYLE.GRID);

  app.toggleStyle();
  assert.equal(app.style, STYLE.PAINTED);
  assert.equal(app.camera.zoom, DEFAULT_ZOOM.painted);
  assert.equal(store.get(STYLE_STORAGE_KEY), STYLE.PAINTED);
  assert.equal(elements.styleBtn.getAttribute("data-style"), "painted");
  assert.equal(document.body.classList.contains("snapping"), true);
  assert.equal(queue.length, 2);

  queue.length = 0;
  app.camera.touched = true;
  app.camera.zoom = 5;
  app.setStyle(STYLE.GRID);
  assert.equal(app.style, STYLE.GRID);
  assert.equal(app.camera.zoom, 4.5);
  assert.equal(store.get(STYLE_STORAGE_KEY), STYLE.GRID);
  assert.equal(elements.styleBtn.getAttribute("data-style"), "grid");

  app.camera.zoom = 0.01;
  app.setStyle(STYLE.PAINTED);
  assert.equal(app.style, STYLE.PAINTED);
  assert.equal(app.camera.zoom, 0.15);

  app.camera.zoom = 0.5;
  app.setStyle(STYLE.GRID);
  assert.equal(app.camera.zoom, 0.5);
});

test("App: stepFollowAnim interpolates, settles and handles inactive states", (t) => {
  const { app, queue } = createApp(t);

  app.camera.follow = false;
  app.playerTarget = { x: 1200, y: 400 };
  app.smoothPlayer = { x: 1000, y: 300 };
  app.animFrame = null;
  app.stepFollowAnim(1000);
  assert.deepEqual(app.smoothPlayer, { x: 1000, y: 300 });
  assert.equal(app.animFrame, null);

  app.camera.follow = true;
  app.playerTarget = { x: 1200, y: 400 };
  app.smoothPlayer = { x: 1100, y: 350 };
  app.lastAnimTs = 1000;
  app.stepFollowAnim(1100);
  assert.ok(app.smoothPlayer.x > 1100 && app.smoothPlayer.x < 1200);
  assert.ok(app.smoothPlayer.y > 350 && app.smoothPlayer.y < 400);
  assert.equal(app.camera.x, app.smoothPlayer.x);
  assert.equal(app.camera.y, app.smoothPlayer.y);
  assert.equal(app.animFrame != null, true);
  assert.equal(queue.length, 2); // requestRender + follow animation frame

  // Close enough: snap exactly to the target and stop animating.
  app.animFrame = null;
  app.lastAnimTs = 1000;
  app.smoothPlayer = { x: 1199.99, y: 399.99 };
  app.stepFollowAnim(2000);
  assert.deepEqual(app.smoothPlayer, { x: 1200, y: 400 });
  assert.equal(app.camera.x, 1200);
  assert.equal(app.camera.y, 400);
  assert.equal(app.animFrame, null);

  // startFollowAnim only schedules one frame at a time.
  queue.length = 0;
  app.lastAnimTs = 999;
  app.startFollowAnim();
  assert.equal(app.animFrame != null, true);
  assert.equal(app.lastAnimTs, 0);
  assert.equal(queue.length, 1);
  const scheduled = app.animFrame;
  app.startFollowAnim();
  assert.equal(app.animFrame, scheduled);
  assert.equal(queue.length, 1);
});

test("App: worldSize and styleReady reflect loaded artwork", (t) => {
  const { app } = createApp(t);
  assert.deepEqual(app.worldSize(), { width: 2580, height: 900 });
  assert.equal(app.styleReady(), false);

  app.assetsReady = true;
  app.artwork = {
    width: 100,
    height: 80,
    paintedPages: [{}, {}, {}],
  };
  assert.deepEqual(app.worldSize(), { width: 100, height: 80 });
  app.style = STYLE.GRID;
  assert.equal(app.styleReady(), true);
  app.style = STYLE.PAINTED;
  assert.equal(app.styleReady(), true);
  app.artwork.paintedPages = [{}, {}];
  assert.equal(app.styleReady(), false);
});

test("App: loadArtwork failure sets error state and overlay text", async (t) => {
  const { app, window, elements } = createApp(t);
  window.fetch = async () => ({ ok: false, status: 404 });
  app.loadArtwork();
  await new Promise((resolve) => setImmediate(resolve));
  assert.equal(app.assetsReady, false);
  assert.equal(app.assetsError, "data.win is not readable (404)");
  assert.equal(elements.emptyTitle.textContent, "Map artwork failed to load");
  assert.ok(elements.emptySub.textContent.includes("data.win is not readable (404)."));
});
