import test from "node:test";
import assert from "node:assert/strict";

import { Camera } from "../../page/js/domain/camera.js";
import { MapGestures } from "../../page/js/input/map-gestures.js";
import { MAX_ZOOM, MIN_ZOOM } from "../../page/js/config.js";
import { makeCanvasElement, makeClassList, makePointerEvent } from "./helpers.js";

function setup({ zoom = 2, follow = false, style = "grid", smooth = null, player = null } = {}) {
  const bodyClassList = makeClassList();
  const previousDocument = globalThis.document;
  globalThis.document = { body: { classList: bodyClassList } };

  const canvas = makeCanvasElement({
    getBoundingClientRect() {
      return { left: 10, top: 20, width: 500, height: 400 };
    },
  });
  const camera = new Camera(zoom);
  camera.x = 300;
  camera.y = 200;
  camera.follow = follow;
  const host = {
    camera,
    style,
    smooth,
    player,
    viewW: 500,
    viewH: 400,
    clampCalls: 0,
    renderCalls: 0,
    disableFollowCalls: 0,
    getStyle() {
      return this.style;
    },
    getViewport() {
      return { width: this.viewW, height: this.viewH };
    },
    getPlayerWorld() {
      return this.player;
    },
    getSmoothPlayer() {
      return this.smooth;
    },
    setSmoothPlayer(p) {
      this.smooth = p;
    },
    clampCamera() {
      this.clampCalls++;
    },
    disableFollow() {
      this.disableFollowCalls++;
      if (this.camera.follow) this.camera.follow = false;
    },
    requestRender() {
      this.renderCalls++;
    },
  };
  const gestures = new MapGestures(canvas, host);
  return {
    bodyClassList,
    canvas,
    camera,
    host,
    gestures,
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

test("MapGestures: registers listeners and ignores non-left mouse buttons", (t) => {
  const s = setup();
  t.after(s.restore);

  assert.equal(s.canvas.listeners.pointerdown.length, 1);
  assert.equal(s.canvas.listeners.pointermove.length, 1);
  assert.equal(s.canvas.listeners.pointerup.length, 1);
  assert.equal(s.canvas.listeners.pointercancel.length, 1);
  assert.equal(s.canvas.listeners.lostpointercapture.length, 1);
  assert.equal(s.canvas.listeners.contextmenu.length, 1);
  const ctxEvent = { prevented: false, preventDefault() { this.prevented = true; } };
  s.canvas.emit("contextmenu", ctxEvent);
  assert.equal(ctxEvent.prevented, true);

  const right = point(1, 100, 100, "mouse", 2);
  s.canvas.emit("pointerdown", right);
  assert.equal(right.prevented, false);
  assert.equal(s.gestures.pointers.size, 0);
  assert.equal(s.gestures.gesture, null);
  assert.equal(s.canvas.captured.size, 0);
});

test("MapGestures: pointerdown starts pan, captures pointer and marks body interacting", (t) => {
  const s = setup();
  t.after(s.restore);

  const ev = point(7, 100, 120, "touch");
  s.canvas.emit("pointerdown", ev);
  assert.equal(ev.prevented, true);
  assert.equal(s.canvas.captured.has(7), true);
  assert.equal(s.gestures.pointers.size, 1);
  assert.deepEqual(s.gestures.pointers.get(7), { x: 100, y: 120 });
  assert.equal(s.canvas.classList.contains("dragging"), true);
  assert.equal(s.bodyClassList.contains("interacting"), true);
  assert.deepEqual(s.gestures.gesture, {
    type: "pan",
    id: 7,
    startX: 100,
    startY: 120,
    centerX: 300,
    centerY: 200,
    moved: false,
  });
});

test("MapGestures: pan moves camera after threshold and disables follow", (t) => {
  const s = setup({ zoom: 2, follow: true });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(1, 100, 100));
  const small = point(1, 102, 101);
  s.canvas.emit("pointermove", small);
  assert.equal(small.prevented, true);
  assert.equal(s.gestures.gesture.moved, false);
  assert.equal(s.camera.x, 300);
  assert.equal(s.camera.y, 200);
  assert.equal(s.camera.touched, false);
  assert.equal(s.host.renderCalls, 0);

  s.canvas.emit("pointermove", point(1, 140, 120));
  assert.equal(s.gestures.gesture.moved, true);
  assert.equal(s.camera.x, 300 - 40 / 2);
  assert.equal(s.camera.y, 200 - 20 / 2);
  assert.equal(s.camera.touched, true);
  assert.equal(s.camera.follow, false);
  assert.equal(s.host.disableFollowCalls, 1);
  assert.equal(s.host.clampCalls, 1);
  assert.equal(s.host.renderCalls, 1);

  // A second move uses the original pan anchor.
  s.canvas.emit("pointermove", point(1, 150, 130));
  assert.equal(s.camera.x, 300 - 50 / 2);
  assert.equal(s.camera.y, 200 - 30 / 2);
  assert.equal(s.host.clampCalls, 2);
});

test("MapGestures: pan keeps follow when camera.follow is false; unknown pointer move ignored", (t) => {
  const s = setup({ zoom: 1, follow: false });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(2, 100, 100));
  const unknown = point(99, 200, 200);
  s.canvas.emit("pointermove", unknown);
  assert.equal(unknown.prevented, false);
  assert.equal(s.host.renderCalls, 0);

  s.canvas.emit("pointermove", point(2, 120, 110));
  assert.equal(s.camera.x, 280);
  assert.equal(s.camera.y, 190);
  assert.equal(s.host.disableFollowCalls, 0);
  assert.equal(s.camera.follow, false);
});

test("MapGestures: pinch zooms around the midpoint when not following", (t) => {
  const s = setup({ zoom: 2, style: "grid", follow: false });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(1, 100, 100));
  s.canvas.emit("pointerdown", point(2, 200, 100));
  const g = s.gestures.gesture;
  assert.equal(g.type, "pinch");
  assert.equal(g.startDist, 100);
  assert.equal(g.startZoom, 2);
  assert.deepEqual(g.worldMid, s.camera.screenToWorld(150, 100, 500, 400));

  // Below the 1% move threshold.
  s.canvas.emit("pointermove", point(1, 100.2, 100));
  assert.equal(s.gestures.gesture.moved, false);
  assert.equal(s.camera.zoom, 2);
  assert.equal(s.host.renderCalls, 0);

  // Distance 50 -> ratio 0.5.
  s.canvas.emit("pointermove", point(1, 150, 100));
  assert.equal(s.gestures.gesture.moved, true);
  const nextZoom = 1;
  assert.equal(s.camera.zoom, nextZoom);
  const midX = (150 + 200) / 2;
  const midY = 100;
  const view = s.host.getViewport();
  assert.ok(Math.abs(s.camera.x - (g.worldMid.x - (midX - view.width / 2) / nextZoom)) < 1e-9);
  assert.ok(Math.abs(s.camera.y - (g.worldMid.y - (midY - view.height / 2) / nextZoom)) < 1e-9);
  assert.equal(s.camera.touched, true);
  assert.equal(s.host.clampCalls, 1);
  assert.equal(s.host.renderCalls, 1);
});

test("MapGestures: pinch clamps zoom to style limits", (t) => {
  const s = setup({ zoom: 2, style: "painted", follow: false });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(1, 100, 100));
  s.canvas.emit("pointerdown", point(2, 200, 100));
  // Shrink distance to 1 px: ratio 0.01 -> below painted minimum 0.15.
  s.canvas.emit("pointermove", point(1, 199, 100));
  assert.equal(s.camera.zoom, MIN_ZOOM.painted);

  // Grow distance far above initial: ratio 10 -> clamped to maximum.
  s.canvas.emit("pointermove", point(1, 100, 100));
  // Restart a pinch with current zoom and wider distance.
  s.canvas.emit("pointerup", point(2, 200, 100));
  s.canvas.emit("pointerdown", point(2, 200, 100));
  s.gestures.gesture.startZoom = 4;
  s.canvas.emit("pointermove", point(1, 0, 100));
  // Distance is ~200, ratio ~2 -> 8 clamped to MAX_ZOOM.painted.
  assert.equal(s.camera.zoom, MAX_ZOOM.painted);
});

test("MapGestures: pinch while following centers on the player and supports smooth target", (t) => {
  const s = setup({
    zoom: 2,
    style: "grid",
    follow: true,
    player: { x: 600, y: 350 },
    smooth: null,
  });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(1, 100, 100));
  s.canvas.emit("pointerdown", point(2, 200, 100));
  s.canvas.emit("pointermove", point(1, 150, 100));

  assert.deepEqual(s.host.smooth, { x: 600, y: 350 });
  assert.equal(s.camera.x, 600);
  assert.equal(s.camera.y, 350);
  assert.equal(s.camera.zoom, 1);

  // With an already smooth target, the existing coordinates are used.
  s.host.smooth = { x: 777, y: 888 };
  s.canvas.emit("pointermove", point(1, 120, 100));
  assert.equal(s.camera.x, 777);
  assert.equal(s.camera.y, 888);
});

test("MapGestures: pinch while following with no player still zooms safely", (t) => {
  const s = setup({ zoom: 2, style: "grid", follow: true, player: null, smooth: null });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(1, 100, 100));
  s.canvas.emit("pointerdown", point(2, 200, 100));
  s.canvas.emit("pointermove", point(1, 150, 100));
  assert.equal(s.camera.zoom, 1);
  assert.equal(s.host.smooth, null);
  assert.equal(s.host.clampCalls, 1);
});

test("MapGestures: ending one of two pointers starts pan with the remaining pointer", (t) => {
  const s = setup({ zoom: 2 });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(1, 100, 100));
  s.canvas.emit("pointerdown", point(2, 200, 120));
  s.canvas.emit("pointerup", point(2, 200, 120));
  assert.equal(s.canvas.released.has(2), true);
  assert.equal(s.gestures.pointers.size, 1);
  assert.equal(s.gestures.gesture.type, "pan");
  assert.equal(s.gestures.gesture.id, 1);
  assert.equal(s.gestures.gesture.startX, 100);
  assert.equal(s.gestures.gesture.startY, 100);
  assert.equal(s.canvas.classList.contains("dragging"), true);

  s.canvas.emit("pointermove", point(1, 130, 100));
  assert.equal(s.camera.x, 300 - 30 / 2);
});

test("MapGestures: ending one of three pointers restarts pinch", (t) => {
  const s = setup({ zoom: 2 });
  t.after(s.restore);

  s.canvas.emit("pointerdown", point(1, 100, 100));
  s.canvas.emit("pointerdown", point(2, 200, 100));
  s.canvas.emit("pointerdown", point(3, 300, 100));
  assert.equal(s.gestures.gesture.type, "pinch");
  assert.equal(s.gestures.gesture.startDist, 100);

  s.canvas.emit("pointerup", point(1, 100, 100));
  assert.equal(s.gestures.pointers.size, 2);
  assert.equal(s.gestures.gesture.type, "pinch");
  assert.equal(s.gestures.gesture.startDist, 100);
});

test("MapGestures: ending the last pointer cleans up and unknown end is ignored", (t) => {
  const s = setup();
  t.after(s.restore);

  s.canvas.emit("pointerup", point(42, 10, 10));
  assert.equal(s.canvas.released.size, 0);

  s.canvas.emit("pointerdown", point(1, 100, 100));
  const up = point(1, 100, 100);
  s.canvas.emit("pointerup", up);
  assert.equal(up.prevented, false);
  assert.equal(s.gestures.pointers.size, 0);
  assert.equal(s.gestures.gesture, null);
  assert.equal(s.canvas.classList.contains("dragging"), false);
  assert.equal(s.bodyClassList.contains("interacting"), false);
  assert.equal(s.canvas.released.has(1), true);
});

test("MapGestures: pointer capture failures are ignored", (t) => {
  const s = setup();
  t.after(s.restore);
  s.canvas.setPointerCapture = () => {
    throw new Error("capture failed");
  };
  s.canvas.releasePointerCapture = () => {
    throw new Error("release failed");
  };
  assert.doesNotThrow(() => s.canvas.emit("pointerdown", point(1, 100, 100)));
  assert.doesNotThrow(() => s.canvas.emit("pointerup", point(1, 100, 100)));
  assert.equal(s.gestures.pointers.size, 0);
});
