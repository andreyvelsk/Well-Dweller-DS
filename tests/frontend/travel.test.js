import test from "node:test";
import assert from "node:assert/strict";

import {
  GRID,
  MARKER_SCALE,
  STYLE,
  TRAVEL_HIT_MIN_SIZE,
  TRAVEL_HIT_PADDING,
  TRAVEL_HOLD_MS,
  TRAVEL_HOLD_SCALE,
  TRAVEL_MOVE_TOLERANCE,
  TRAVEL_SPRITE,
} from "../../page/js/config.js";
import { Camera } from "../../page/js/domain/camera.js";
import {
  markerStylePos,
  markerSpriteName,
} from "../../page/js/domain/markers.js";
import {
  markerIsSaveTent,
  isTravelMarker,
  buildTravelCommand,
  formatTravelCommand,
  markerHitRect,
  hitTestTravelMarker,
  travelErrorMessage,
} from "../../page/js/domain/travel.js";
import { MapGestures } from "../../page/js/input/map-gestures.js";
import { TravelIndicator } from "../../page/js/ui/travel-indicator.js";
import { Toast } from "../../page/js/ui/toast.js";
import {
  makeCanvasElement,
  makeClassList,
  makeElement,
  makePointerEvent,
} from "./helpers.js";

const TENT = {
  key: "49,23",
  room: "AN_04",
  sprite: TRAVEL_SPRITE,
  sprite_zoom: TRAVEL_SPRITE,
  x: 49,
  y: 23,
  x_zoom: 49,
  y_zoom: 23,
  image_index: 0,
};

function makeTimers() {
  let nextId = 1;
  const pending = new Map();
  return {
    setTimer(fn, ms) {
      const id = nextId++;
      pending.set(id, { fn, ms });
      return id;
    },
    clearTimer(id) {
      pending.delete(id);
    },
    pending() {
      return [...pending.values()];
    },
    flush() {
      const items = [...pending.values()];
      pending.clear();
      for (const item of items) item.fn();
    },
  };
}

test("travel config: hold and hit-target constants", () => {
  assert.equal(TRAVEL_SPRITE, "s_marker_map_save");
  assert.equal(TRAVEL_HOLD_MS, 2000);
  assert.equal(TRAVEL_HOLD_SCALE, 2);
  assert.equal(TRAVEL_MOVE_TOLERANCE, 12);
  assert.equal(TRAVEL_HIT_PADDING, 8);
  assert.equal(TRAVEL_HIT_MIN_SIZE, 36);
});

test("markers helpers: style position and sprite fallbacks", () => {
  const m = { x: 1, y: 2, x_zoom: 3, y_zoom: 4, sprite: "a", sprite_zoom: "b" };
  assert.deepEqual(markerStylePos(m, STYLE.GRID), { x: 1, y: 2 });
  assert.deepEqual(markerStylePos(m, STYLE.PAINTED), { x: 3, y: 4 });
  assert.deepEqual(markerStylePos({ x_zoom: 5, y_zoom: 6 }, STYLE.GRID), { x: 5, y: 6 });
  assert.deepEqual(markerStylePos({ x: 5, y: 6 }, STYLE.PAINTED), { x: 5, y: 6 });
  assert.equal(markerStylePos({ x: NaN, y: 1 }, STYLE.GRID), null);
  assert.equal(markerStylePos(null, STYLE.GRID), null);
  assert.equal(markerSpriteName(m, STYLE.GRID), "a");
  assert.equal(markerSpriteName(m, STYLE.PAINTED), "b");
  assert.equal(markerSpriteName({ sprite: "a" }, STYLE.PAINTED), "a");
  assert.equal(markerSpriteName({ sprite_zoom: "b" }, STYLE.GRID), "b");
  assert.equal(markerSpriteName(null, STYLE.GRID), "");
});

test("travel domain: only save-tent markers with a room are targets", () => {
  assert.equal(markerIsSaveTent(TENT), true);
  assert.equal(markerIsSaveTent({ sprite: TRAVEL_SPRITE }), true);
  assert.equal(markerIsSaveTent({ sprite_zoom: TRAVEL_SPRITE }), true);
  assert.equal(markerIsSaveTent({ sprite: "s_star" }), false);
  assert.equal(markerIsSaveTent(null), false);

  assert.equal(isTravelMarker(TENT), true);
  assert.equal(isTravelMarker({ sprite: TRAVEL_SPRITE, room: "" }), false);
  assert.equal(isTravelMarker({ sprite: TRAVEL_SPRITE }), false);
  assert.equal(isTravelMarker({ sprite: "s_star", room: "AN_04" }), false);
});

test("travel domain: command JSON and error messages", () => {
  assert.deepEqual(buildTravelCommand(TENT), {
    type: "travel",
    key: "49,23",
    room: "AN_04",
  });
  assert.equal(
    formatTravelCommand(TENT),
    '{"type":"travel","key":"49,23","room":"AN_04"}'
  );

  const noKey = { ...TENT, key: "" };
  assert.deepEqual(buildTravelCommand(noKey), {
    type: "travel",
    room: "AN_04",
  });
  assert.equal(formatTravelCommand(noKey), '{"type":"travel","room":"AN_04"}');
  assert.equal(buildTravelCommand({ sprite: "s_star", room: "AN_04" }), null);
  assert.equal(formatTravelCommand(null), null);

  assert.equal(travelErrorMessage("not_ready"), "Game is not ready yet.");
  assert.equal(travelErrorMessage("unknown_tent"), "Save tent is no longer available.");
  assert.equal(travelErrorMessage("markers_unavailable"), "Map markers are unavailable.");
  assert.equal(travelErrorMessage("travel_disabled"), "Fast travel is disabled.");
  assert.equal(travelErrorMessage("game_control_unavailable"), "Could not reach the game.");
  assert.equal(travelErrorMessage("write_failed"), "Fast travel failed.");
  assert.equal(travelErrorMessage("missing_room"), "Missing destination room.");
  assert.equal(travelErrorMessage("unknown_command"), "Fast travel failed.");
  assert.equal(travelErrorMessage(undefined), "Fast travel failed.");
});

test("hitTestTravelMarker: grid style hit box includes touch padding and skips other markers", () => {
  const camera = new Camera(2);
  camera.x = 500;
  camera.y = 300;
  const markerMeta = { [TRAVEL_SPRITE]: { w: 32, h: 32, ox: 16, oy: 16 } };
  const markers = [
    { key: "other", room: "AN_01", sprite: "s_star", x: 20, y: 15 },
    TENT,
  ];
  const base = {
    markers,
    markerMeta,
    style: STYLE.GRID,
    camera,
    viewW: 500,
    viewH: 400,
    zoom: 2,
  };
  // Fake TENT coordinates so it sits at world (480, 240) -> screen (210, 80).
  const tent = { ...TENT, x: 20, y: 15 };
  const anchor = camera.worldToScreen(20 * GRID.cellW, 15 * GRID.cellH, 500, 400);
  assert.ok(Math.abs(anchor.x - 210) < 1e-9);
  assert.ok(Math.abs(anchor.y - 80) < 1e-9);

  const hit = hitTestTravelMarker({ ...base, markers: [markers[0], tent], x: 210, y: 80 });
  assert.ok(hit);
  assert.equal(hit.marker, tent);
  assert.ok(Math.abs(hit.anchor.x - 210) < 1e-9);
  assert.ok(Math.abs(hit.anchor.y - 80) < 1e-9);

  // Sprite is 16x16 CSS px; hit box is padded to the 36 px minimum target.
  const rect = markerHitRect(tent, { ...base, markers: [tent] }).rect;
  assert.ok(Math.abs((rect.x1 - rect.x0) - TRAVEL_HIT_MIN_SIZE) < 1e-9);
  assert.equal(
    !!hitTestTravelMarker({ ...base, markers: [tent], x: rect.x0 + 0.5, y: rect.y1 - 0.5 }),
    true
  );
  assert.equal(
    hitTestTravelMarker({ ...base, markers: [tent], x: rect.x0 - 1, y: 80 }),
    null
  );
  assert.equal(
    hitTestTravelMarker({ ...base, markers: [tent], x: 210, y: rect.y1 + 1 }),
    null
  );

  // Non-tent markers and invalid coordinates never hit.
  assert.equal(
    hitTestTravelMarker({ ...base, markers: [markers[0]], x: 210, y: 80 }),
    null
  );
  assert.equal(hitTestTravelMarker({ ...base, markers: [tent], x: NaN, y: 80 }), null);
  assert.equal(hitTestTravelMarker({ ...base, markers: [tent], x: 1000, y: 80 }), null);
});

test("hitTestTravelMarker: painted style uses zoom fields, sprite_zoom and origin meta", () => {
  const camera = new Camera(0.5);
  camera.x = 800;
  camera.y = 400;
  const markerMeta = { [TRAVEL_SPRITE]: { w: 20, h: 20, ox: 5, oy: 10 } };
  const marker = {
    ...TENT,
    x: 1,
    y: 1,
    x_zoom: 30,
    y_zoom: 20,
    sprite: "s_star",
    sprite_zoom: TRAVEL_SPRITE,
  };
  const opts = {
    markers: [marker],
    markerMeta,
    style: STYLE.PAINTED,
    camera,
    viewW: 500,
    viewH: 400,
    zoom: 0.5,
  };
  const anchor = camera.worldToScreen(30 * GRID.cellW, 20 * GRID.cellH, 500, 400);
  assert.ok(Math.abs(anchor.x - 210) < 1e-9);
  assert.ok(Math.abs(anchor.y - 160) < 1e-9);

  const hit = hitTestTravelMarker({ ...opts, x: 210, y: 160 });
  assert.ok(hit);
  assert.equal(hit.marker, marker);
  assert.ok(Math.abs(hit.anchor.x - 210) < 1e-9);
  assert.ok(Math.abs(hit.anchor.y - 160) < 1e-9);

  // The grid-style coordinates (1,1) are far off-screen and must not hit.
  const gridScreen = camera.worldToScreen(1 * GRID.cellW, 1 * GRID.cellH, 500, 400);
  assert.equal(hitTestTravelMarker({ ...opts, x: gridScreen.x, y: gridScreen.y }), null);
});

test("hitTestTravelMarker: origin offsets are scaled and nearest marker wins", () => {
  const camera = new Camera(1);
  camera.x = 0;
  camera.y = 0;
  const markerMeta = { [TRAVEL_SPRITE]: { w: 40, h: 40, ox: 0, oy: 0 } };
  // Two tents at world x = 250/2? Use cell coords that project near center.
  const a = { ...TENT, key: "a", x: 0, y: 0 };
  const b = { ...TENT, key: "b", x: 2, y: 0 };
  const opts = {
    markers: [a, b],
    markerMeta,
    style: STYLE.GRID,
    camera,
    viewW: 500,
    viewH: 400,
    zoom: 1,
  };
  const k = MARKER_SCALE * 1;
  // b is 48 px to the right of a; its padded box overlaps a's at half way.
  const spA = camera.worldToScreen(0, 0, 500, 400);
  const spB = camera.worldToScreen(2 * GRID.cellW, 0, 500, 400);
  assert.ok(Math.abs(spB.x - spA.x - 2 * GRID.cellW) < 1e-9);
  assert.ok(40 * k <= 36); // sprite half-width 10 px, padded to 18 px

  const nearB = hitTestTravelMarker({ ...opts, x: spB.x - 2, y: spB.y });
  assert.equal(nearB.marker.key, "b");
  const nearA = hitTestTravelMarker({ ...opts, x: spA.x + 2, y: spA.y });
  assert.equal(nearA.marker.key, "a");
});

test("hitTestTravelMarker: fallback dot box works without sprite meta", () => {
  const camera = new Camera(2);
  camera.x = 100;
  camera.y = 100;
  const marker = { ...TENT, x: 10, y: 10 };
  const anchor = camera.worldToScreen(10 * GRID.cellW, 10 * GRID.cellH, 500, 400);
  const opts = {
    markers: [marker],
    markerMeta: {},
    style: STYLE.GRID,
    camera,
    viewW: 500,
    viewH: 400,
    zoom: 2,
  };
  const hit = hitTestTravelMarker({ ...opts, x: anchor.x + 10, y: anchor.y - 10 });
  assert.equal(hit.marker, marker);
  assert.equal(hitTestTravelMarker({ ...opts, x: anchor.x + 30, y: anchor.y }), null);
});

function setupGestures(options = {}) {
  const previousDocument = globalThis.document;
  const bodyClassList = makeClassList();
  globalThis.document = { body: { classList: bodyClassList } };

  const canvas = makeCanvasElement({
    getBoundingClientRect() {
      return { left: 10, top: 20, width: 500, height: 400 };
    },
  });
  const camera = new Camera(options.zoom ?? 2);
  camera.x = 300;
  camera.y = 200;
  camera.follow = Boolean(options.follow);
  const timers = options.timers || makeTimers();
  const calls = {
    start: [],
    cancel: 0,
    complete: [],
    release: 0,
    render: 0,
    clamp: 0,
    disableFollow: 0,
  };
  const host = {
    camera,
    getStyle() {
      return "grid";
    },
    getViewport() {
      return { width: 500, height: 400 };
    },
    getPlayerWorld() {
      return null;
    },
    getSmoothPlayer() {
      return null;
    },
    setSmoothPlayer() {},
    clampCamera() {
      calls.clamp++;
    },
    disableFollow() {
      calls.disableFollow++;
      if (camera.follow) camera.follow = false;
    },
    requestRender() {
      calls.render++;
    },
    hitTravel() {
      return options.hit || null;
    },
    onTravelHoldStart(hit) {
      calls.start.push(hit);
    },
    onTravelHoldCancel() {
      calls.cancel++;
    },
    onTravelHoldComplete(hit) {
      calls.complete.push(hit);
    },
    onTravelHoldRelease() {
      calls.release++;
    },
    setTimer: timers.setTimer,
    clearTimer: timers.clearTimer,
  };
  const gestures = new MapGestures(canvas, host);
  return {
    bodyClassList,
    canvas,
    camera,
    calls,
    host,
    gestures,
    timers,
    restore() {
      if (previousDocument === undefined) delete globalThis.document;
      else globalThis.document = previousDocument;
    },
  };
}

function point(id, x, y, type = "touch", button = 0) {
  // Canvas origin is (10, 20); pass canvas-space coordinates.
  return makePointerEvent({ id, x: x + 10, y: y + 20, type, button });
}

const HIT = { marker: TENT, anchor: { x: 100, y: 120 } };

test("MapGestures hold: 2 s hold completes once and suppresses pan and repeat", (t) => {
  const s = setupGestures({ hit: HIT });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(1, 100, 120));
  assert.equal(s.gestures.gesture.type, "hold");
  assert.equal(s.gestures.gesture.marker, TENT);
  assert.equal(s.canvas.classList.contains("dragging"), false);
  assert.equal(s.calls.start.length, 1);
  assert.equal(s.calls.start[0].marker, TENT);
  assert.equal(s.timers.pending().length, 1);
  assert.equal(s.timers.pending()[0].ms, TRAVEL_HOLD_MS);

  // Small jitter below tolerance keeps the hold going.
  s.canvas.emit("pointermove", point(1, 105, 124));
  assert.equal(s.gestures.gesture.type, "hold");
  assert.equal(s.calls.cancel, 0);
  assert.equal(s.calls.render, 0);

  s.timers.flush();
  assert.equal(s.calls.complete.length, 1);
  assert.equal(s.calls.complete[0].marker, TENT);
  assert.equal(s.calls.complete[0].anchor, HIT.anchor);
  assert.equal(s.gestures.gesture.completed, true);
  assert.equal(s.timers.pending().length, 0);

  // Moving after completion must not pan or restart the timer.
  s.canvas.emit("pointermove", point(1, 160, 160));
  assert.equal(s.gestures.gesture.type, "hold");
  assert.equal(s.timers.pending().length, 0);
  assert.equal(s.calls.render, 0);

  const up = point(1, 160, 160);
  s.canvas.emit("pointerup", up);
  assert.equal(s.calls.release, 1);
  assert.equal(s.calls.cancel, 0);
  assert.equal(s.gestures.gesture, null);
  assert.equal(s.gestures.pointers.size, 0);
  assert.equal(s.bodyClassList.contains("interacting"), false);
  s.timers.flush();
  assert.equal(s.calls.complete.length, 1);
});

test("MapGestures hold: moving past tolerance cancels and continues as pan", (t) => {
  const s = setupGestures({ hit: HIT });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(1, 100, 120));
  s.canvas.emit("pointermove", point(1, 110, 120)); // 10 px < 12
  assert.equal(s.gestures.gesture.type, "hold");
  s.canvas.emit("pointermove", point(1, 113, 120)); // 13 px > 12
  assert.equal(s.calls.cancel, 1);
  assert.equal(s.calls.complete.length, 0);
  assert.equal(s.timers.pending().length, 0);
  assert.equal(s.gestures.gesture.type, "pan");
  assert.equal(s.gestures.gesture.startX, 113);
  assert.equal(s.gestures.gesture.startY, 120);
  assert.equal(s.canvas.classList.contains("dragging"), true);

  s.canvas.emit("pointermove", point(1, 133, 120));
  assert.equal(s.camera.x, 300 - 20 / 2);
  assert.equal(s.calls.render, 1);
  assert.equal(s.timers.pending().length, 0);
  s.timers.flush();
  assert.equal(s.calls.complete.length, 0);
});

test("MapGestures hold: early release cancels without completing", (t) => {
  const s = setupGestures({ hit: HIT });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(1, 100, 120));
  s.canvas.emit("pointerup", point(1, 100, 120));
  assert.equal(s.calls.cancel, 1);
  assert.equal(s.calls.release, 0);
  assert.equal(s.gestures.gesture, null);
  assert.equal(s.gestures.pointers.size, 0);
  assert.equal(s.timers.pending().length, 0);
  s.timers.flush();
  assert.equal(s.calls.complete.length, 0);
});

test("MapGestures hold: a second finger cancels the hold and starts pinch", (t) => {
  const s = setupGestures({ hit: HIT });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(1, 100, 120));
  assert.equal(s.gestures.gesture.type, "hold");
  s.canvas.emit("pointerdown", point(2, 200, 120));
  assert.equal(s.calls.cancel, 1);
  assert.equal(s.gestures.gesture.type, "pinch");
  assert.equal(s.timers.pending().length, 0);
  s.timers.flush();
  assert.equal(s.calls.complete.length, 0);
  assert.equal(s.canvas.classList.contains("dragging"), false);
});

test("MapGestures hold: non-tent pointerdown still pans, and cancelTravelHold aborts", (t) => {
  const s = setupGestures({ hit: null });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(1, 100, 120));
  assert.equal(s.calls.start.length, 0);
  assert.equal(s.gestures.gesture.type, "pan");
  assert.equal(s.canvas.classList.contains("dragging"), true);
  s.canvas.emit("pointerup", point(1, 100, 120));

  const s2 = setupGestures({ hit: HIT });
  t.after(s2.restore);
  s2.canvas.emit("pointerdown", point(1, 100, 120));
  s2.gestures.cancelTravelHold();
  assert.equal(s2.calls.cancel, 1);
  assert.equal(s2.gestures.gesture, null);
  assert.equal(s2.timers.pending().length, 0);
  s2.timers.flush();
  assert.equal(s2.calls.complete.length, 0);
});

test("MapGestures hold: completed hold ended by a second finger reports release", (t) => {
  const s = setupGestures({ hit: HIT });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(1, 100, 120));
  s.timers.flush();
  assert.equal(s.calls.complete.length, 1);
  s.canvas.emit("pointerdown", point(2, 200, 120));
  assert.equal(s.calls.release, 1);
  assert.equal(s.calls.cancel, 0);
  assert.equal(s.gestures.gesture.type, "pinch");
});

test("TravelIndicator: starts progress outline at anchor, scales sprite, completes and cancels", () => {
  const el = makeElement();
  const body = makeElement();
  const sprite = makeElement();
  el.querySelector = (sel) => {
    if (sel === ".travel-body") return body;
    if (sel === ".travel-sprite") return sprite;
    return null;
  };
  const indicator = new TravelIndicator(el);
  indicator.setSprite({ toDataURL: () => "data:image/png;base64,AAAA" });
  assert.equal(sprite.style.backgroundImage, 'url("data:image/png;base64,AAAA")');

  indicator.start({ x: 12.345, y: 78.9 }, {
    width: 25.25, height: 24.25, originX: 0.5, originY: 48 / 97,
  });
  assert.equal(el.style.transform, "translate(12.35px,78.90px)");
  assert.equal(el.className, "visible charging");
  assert.equal(el.style.props["--travel-ms"], "2000ms");
  assert.equal(el.style.props["--travel-scale"], "2");
  assert.equal(body.style.width, "25.25px");
  assert.equal(body.style.height, "24.25px");
  assert.equal(body.style.marginLeft, "-12.63px");
  assert.equal(body.style.marginTop, "-12.00px");

  indicator.complete();
  assert.equal(el.className, "visible done");

  indicator.cancel();
  assert.equal(el.className, "");

  const empty = new TravelIndicator(null);
  assert.doesNotThrow(() => empty.setSprite({}));
  assert.doesNotThrow(() => empty.start({ x: 0, y: 0 }));
  assert.doesNotThrow(() => empty.complete());
  assert.doesNotThrow(() => empty.cancel());
});

test("Toast: shows message, replaces timer and hides after duration", () => {
  const el = makeElement();
  const timers = makeTimers();
  const toast = new Toast(el, {
    setTimer: timers.setTimer,
    clearTimer: timers.clearTimer,
  });

  toast.show("First", 1000);
  assert.equal(el.textContent, "First");
  assert.equal(el.className, "visible");
  assert.equal(timers.pending().length, 1);
  assert.equal(timers.pending()[0].ms, 1000);

  toast.show("Second", 2400);
  assert.equal(el.textContent, "Second");
  assert.equal(timers.pending().length, 1);
  assert.equal(timers.pending()[0].ms, 2400);

  timers.flush();
  assert.equal(el.className, "");
  assert.equal(timers.pending().length, 0);

  toast.show("Third");
  toast.hide();
  assert.equal(el.textContent, "");
  assert.equal(el.className, "");
  assert.equal(timers.pending().length, 0);

  const empty = new Toast(null);
  assert.doesNotThrow(() => empty.show("x"));
  assert.doesNotThrow(() => empty.hide());
});
