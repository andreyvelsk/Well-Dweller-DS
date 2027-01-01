import test from "node:test";
import assert from "node:assert/strict";

import { App } from "../../page/js/app/app.js";
import { STYLE, STYLE_STORAGE_KEY, DEFAULT_ZOOM } from "../../page/js/config.js";
import {
  makeCanvasElement,
  makeClassList,
  makeElement,
  makePointerEvent,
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
    gridBackdrop: makeElement(),
    empty: makeElement(),
    emptyTitle: makeElement(),
    emptySub: makeElement(),
    playerMarker: makeElement(),
    travelIndicator: makeElement(),
    toast: makeElement(),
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
  assert.equal(queue.length, 1);
  flushFrame();
  assert.equal(app.renderQueued, false);

  app.handleMap({ mask, len: 8, cols: 4 });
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


function setupTravel(t, { send, commands = true, helloCommands = true } = {}) {
  const ctx = createApp(t);
  const { app, elements, window } = ctx;
  const sent = [];
  const haptics = [];
  const bridge = {
    info: { commands },
    send(line) {
      if (send) return send(line);
      sent.push(line);
      return true;
    },
    haptic(ms) {
      haptics.push(ms);
    },
  };
  window.droiddeck = bridge;
  app.backendInfo = { type: "hello", status: "live", capabilities: { commands: helloCommands } };
  app.artwork = {
    markerMeta: { s_marker_map_save: { w: 32, h: 32, ox: 16, oy: 16 } },
  };
  app.markerItems = [{
    key: "49,23",
    room: "AN_04",
    sprite: "s_marker_map_save",
    sprite_zoom: "s_marker_map_save",
    x: 49,
    y: 23,
    x_zoom: 49,
    y_zoom: 23,
    image_index: 0,
  }];
  const anchor = app.camera.worldToScreen(49 * 24, 23 * 16, 538, 405);
  return { ...ctx, bridge, sent, haptics, anchor };
}

test("App: holding a save tent for 2 s sends the travel command once", (t) => {
  t.mock.timers.enable({ apis: ["setTimeout"] });
  const s = setupTravel(t);
  const { app, elements, anchor, sent: sentLines, haptics } = s;

  const down = makePointerEvent({ id: 1, x: anchor.x, y: anchor.y });
  elements.map.emit("pointerdown", down);
  assert.equal(down.prevented, true);
  assert.equal(elements.map.classList.contains("dragging"), false);
  assert.equal(elements.travelIndicator.className, "visible charging");
  assert.equal(elements.travelIndicator.style.props["--travel-ms"], "2000ms");
  assert.equal(elements.travelIndicator.style.props["--travel-scale"], "2");
  assert.ok(elements.travelIndicator.style.transform.startsWith("translate("));

  t.mock.timers.tick(1999);
  assert.equal(sentLines.length, 0);
  t.mock.timers.tick(1);
  assert.equal(sentLines.length, 1);
  assert.equal(sentLines[0], '{"type":"travel","key":"49,23","room":"AN_04"}');
  assert.equal(elements.travelIndicator.className, "visible done");
  assert.deepEqual(haptics, [15]);

  // Holding longer does not send again; moving does not pan.
  elements.map.emit("pointermove", makePointerEvent({ id: 1, x: anchor.x + 60, y: anchor.y }));
  t.mock.timers.tick(5000);
  assert.equal(sentLines.length, 1);
  assert.equal(app.camera.x, 1290);

  elements.map.emit("pointerup", makePointerEvent({ id: 1, x: anchor.x + 60, y: anchor.y }));
  assert.equal(elements.travelIndicator.className, "");

  // ok:true finishes quietly.
  app.handleLine(JSON.stringify({ type: "travel_result", ok: true, room: "AN_04" }));
  assert.equal(elements.travelIndicator.className, "");
  assert.equal(elements.toast.className, "");
});

test("App: travel_result failure shows a short toast message", (t) => {
  t.mock.timers.enable({ apis: ["setTimeout"] });
  const { app, elements } = createApp(t);
  app.travelIndicator.start({ x: 10, y: 20 });
  app.handleLine(JSON.stringify({
    type: "travel_result", ok: false, room: "AN_04", error: "unknown_tent",
  }));
  assert.equal(elements.travelIndicator.className, "");
  assert.equal(elements.toast.className, "visible");
  assert.equal(elements.toast.textContent, "Save tent is no longer available.");

  app.handleLine(JSON.stringify({
    type: "travel_result", ok: false, room: "AN_04", error: "not_ready",
  }));
  assert.equal(elements.toast.textContent, "Game is not ready yet.");
});

test("App: travel hold cancels on movement and does not send", (t) => {
  t.mock.timers.enable({ apis: ["setTimeout"] });
  const s = setupTravel(t);
  const { app, elements, anchor } = s;

  elements.map.emit("pointerdown", makePointerEvent({ id: 1, x: anchor.x, y: anchor.y }));
  t.mock.timers.tick(1500);
  elements.map.emit("pointermove", makePointerEvent({
    id: 1, x: anchor.x + 20, y: anchor.y,
  }));
  assert.equal(elements.travelIndicator.className, "");
  t.mock.timers.tick(3000);
  assert.equal(s.sent.length, 0);
  assert.equal(app.camera.x, 1290);

  // The same drag now pans normally.
  elements.map.emit("pointermove", makePointerEvent({
    id: 1, x: anchor.x + 40, y: anchor.y,
  }));
  assert.ok(app.camera.x < 1290);
  elements.map.emit("pointerup", makePointerEvent({
    id: 1, x: anchor.x + 40, y: anchor.y,
  }));
});

test("App: travel hold unavailable without droiddeck, permission or capability", (t) => {
  t.mock.timers.enable({ apis: ["setTimeout"] });
  const cases = [
    { name: "no bridge", setup: (s) => { delete s.window.droiddeck; } },
    { name: "info.commands false", setup: (s) => { s.window.droiddeck.info.commands = false; } },
    { name: "hello commands false", setup: (s) => { s.app.backendInfo.capabilities.commands = false; } },
    { name: "send returns false", setup: (s) => { s.window.droiddeck.send = () => false; } },
    { name: "send throws", setup: (s) => { s.window.droiddeck.send = () => { throw new Error("boom"); }; } },
  ];
  for (const c of cases) {
    const s = setupTravel(t);
    c.setup(s);
    const hit = s.app.hitTravel(s.anchor);
    assert.ok(hit, c.name);
    assert.doesNotThrow(() => s.app.handleTravelHoldComplete(hit), c.name);
    assert.equal(s.elements.travelIndicator.className, "", c.name);
    assert.equal(s.elements.toast.className, "visible", c.name);
    assert.equal(s.elements.toast.textContent, "Fast travel unavailable.", c.name);
    assert.equal(s.sent.length, 0, c.name);
  }
});

test("App: style change cancels an active travel hold", (t) => {
  t.mock.timers.enable({ apis: ["setTimeout"] });
  const s = setupTravel(t);
  s.elements.map.emit("pointerdown", makePointerEvent({
    id: 1, x: s.anchor.x, y: s.anchor.y,
  }));
  assert.equal(s.elements.travelIndicator.className, "visible charging");
  s.app.toggleStyle();
  assert.equal(s.elements.travelIndicator.className, "");
  t.mock.timers.tick(4000);
  assert.equal(s.sent.length, 0);
  s.elements.map.emit("pointerup", makePointerEvent({
    id: 1, x: s.anchor.x, y: s.anchor.y,
  }));
});
