import test from "node:test";
import assert from "node:assert/strict";

import { MapToolbar } from "../../page/js/ui/toolbar.js";
import { EmptyOverlay } from "../../page/js/ui/empty-overlay.js";
import { PlayerMarkerOverlay } from "../../page/js/ui/player-marker.js";
import { GridBackdrop } from "../../page/js/ui/grid-backdrop.js";
import { GRID_BACKDROP } from "../../page/js/config.js";
import { snapOverlay } from "../../page/js/ui/snap-overlay.js";
import { makeClassList, makeElement } from "./helpers.js";

test("MapToolbar: wires button clicks and updates style labels", () => {
  const styleBtn = makeElement();
  const followBtn = makeElement();
  let toggles = 0;
  let follows = 0;
  const toolbar = new MapToolbar({
    styleBtn,
    followBtn,
    onToggleStyle: () => {
      toggles++;
    },
    onFollow: () => {
      follows++;
    },
  });

  styleBtn.click();
  followBtn.click();
  followBtn.click();
  assert.equal(toggles, 1);
  assert.equal(follows, 2);

  toolbar.setStyle("grid");
  assert.equal(styleBtn.getAttribute("data-style"), "grid");
  assert.equal(styleBtn.title, "Map mode: Cell (switch to Painted)");
  assert.equal(styleBtn.getAttribute("aria-label"), "Switch map mode, current Cell");

  toolbar.setStyle("painted");
  assert.equal(styleBtn.getAttribute("data-style"), "painted");
  assert.equal(styleBtn.title, "Map mode: Painted (switch to Cell)");
  assert.equal(styleBtn.getAttribute("aria-label"), "Switch map mode, current Painted");
});

test("MapToolbar: setFollow toggles active state and labels", () => {
  const styleBtn = makeElement();
  const followBtn = makeElement();
  const toolbar = new MapToolbar({
    styleBtn,
    followBtn,
    onToggleStyle() {},
    onFollow() {},
  });

  toolbar.setFollow(true);
  assert.equal(followBtn.classList.contains("active"), true);
  assert.equal(followBtn.getAttribute("aria-pressed"), "true");
  assert.equal(followBtn.title, "Following player (drag map to stop)");
  assert.equal(followBtn.getAttribute("aria-label"), "Following player (drag map to stop)");

  toolbar.setFollow(false);
  assert.equal(followBtn.classList.contains("active"), false);
  assert.equal(followBtn.getAttribute("aria-pressed"), "false");
  assert.equal(followBtn.title, "Center and follow player");
  assert.equal(followBtn.getAttribute("aria-label"), "Center and follow player");
});

test("EmptyOverlay: hides when map and style artwork are ready", () => {
  const root = makeElement();
  const title = makeElement();
  const sub = makeElement();
  const overlay = new EmptyOverlay(root, title, sub);
  root.className = "visible";

  overlay.update({
    hasMap: true,
    styleReady: true,
    assetsError: null,
    backendInfo: null,
    backendInfoAt: 0,
    now: 1000,
  });
  assert.equal(root.className, "hidden");
});

test("EmptyOverlay: shows asset extraction errors first", () => {
  const root = makeElement();
  const title = makeElement();
  const sub = makeElement();
  const overlay = new EmptyOverlay(root, title, sub);

  overlay.update({
    hasMap: true,
    styleReady: false,
    assetsError: "boom",
    backendInfo: null,
    backendInfoAt: 0,
    now: 0,
  });
  assert.equal(root.className, "");
  assert.equal(title.textContent, "Map artwork failed to load");
  assert.equal(sub.textContent, "Extracting artwork from Well Dweller data.win failed: boom.");
});

test("EmptyOverlay: shows map and artwork loading messages", () => {
  const root = makeElement();
  const title = makeElement();
  const sub = makeElement();
  const overlay = new EmptyOverlay(root, title, sub);

  overlay.update({
    hasMap: true,
    styleReady: false,
    assetsError: null,
    backendInfo: null,
    backendInfoAt: 0,
    now: 0,
  });
  assert.equal(title.textContent, "Loading map…");
  assert.equal(sub.textContent, "Extracting map artwork from the game.");

  overlay.update({
    hasMap: false,
    styleReady: false,
    assetsError: null,
    backendInfo: null,
    backendInfoAt: 0,
    now: 0,
  });
  assert.equal(title.textContent, "Loading map artwork…");
  assert.equal(sub.textContent, "Reading sprites from Well Dweller data.win.");
});

test("EmptyOverlay: uses hello status for loading save and searching map wording", () => {
  const root = makeElement();
  const title = makeElement();
  const sub = makeElement();
  const overlay = new EmptyOverlay(root, title, sub);
  const base = {
    hasMap: false,
    styleReady: true,
    assetsError: null,
    backendInfoAt: 1000,
  };

  overlay.update({
    ...base,
    backendInfo: { status: "loading_save", capabilities: {} },
    now: 5000,
  });
  assert.equal(title.textContent, "Loading save…");
  assert.equal(sub.textContent, "Finish loading a save in Well Dweller.");

  overlay.update({
    ...base,
    backendInfo: { status: "searching_map", capabilities: {} },
    now: 11000,
  });
  assert.equal(title.textContent, "Searching for map data…");
  assert.equal(sub.textContent, "Reading live explored cells from the game.");

  // Capability state+!map also selects the searching wording.
  overlay.update({
    ...base,
    backendInfo: { status: "live", capabilities: { state: true, map: false } },
    now: 11001,
  });
  assert.equal(title.textContent, "Searching for map data…");
  assert.equal(
    sub.textContent,
    "No live map found. If the game was recently updated, update this companion package."
  );
});

test("EmptyOverlay: waiting wording switches to hint after timeout", () => {
  const root = makeElement();
  const title = makeElement();
  const sub = makeElement();
  const overlay = new EmptyOverlay(root, title, sub);
  const base = { hasMap: false, styleReady: true, assetsError: null };

  overlay.update({
    ...base,
    backendInfo: null,
    backendInfoAt: 0,
    now: 999999,
  });
  assert.equal(title.textContent, "Waiting for the game…");
  assert.equal(sub.textContent, "Launch Well Dweller with this companion enabled.");

  overlay.update({
    ...base,
    backendInfo: { status: "waiting_for_game", capabilities: {} },
    backendInfoAt: 1000,
    now: 26000,
  });
  assert.equal(title.textContent, "Waiting for the game…");
  assert.equal(sub.textContent, "Launch Well Dweller with this companion enabled.");

  overlay.update({
    ...base,
    backendInfo: { status: "live", capabilities: { state: true, map: true } },
    backendInfoAt: 1000,
    now: 26001,
  });
  assert.equal(sub.textContent,
    "Still waiting. If the game was recently updated, update this companion package.");
});

test("PlayerMarkerOverlay: sets artwork CSS variables, shows and hides", () => {
  const el = makeElement();
  const overlay = new PlayerMarkerOverlay(el);
  const icon = { toDataURL: () => "data:image/png;base64,AAA" };
  const ring = { toDataURL: () => "data:image/png;base64,BBB" };
  overlay.setArtwork(icon, ring);
  assert.equal(el.style.props["--player-icon"], 'url("data:image/png;base64,AAA")');
  assert.equal(el.style.props["--player-ring"], 'url("data:image/png;base64,BBB")');

  overlay.show({ x: 12.3, y: 67.8 });
  assert.equal(el.style.transform, "translate(12.30px,67.80px)");
  assert.equal(el.className, "visible");

  overlay.hide();
  assert.equal(el.className, "");
});

test("snapOverlay: toggles snapping class across two animation frames", (t) => {
  const previousDocument = globalThis.document;
  const previousRaf = globalThis.requestAnimationFrame;
  const frames = [];
  t.after(() => {
    if (previousDocument === undefined) delete globalThis.document;
    else globalThis.document = previousDocument;
    if (previousRaf === undefined) delete globalThis.requestAnimationFrame;
    else globalThis.requestAnimationFrame = previousRaf;
  });
  const classList = makeClassList();
  globalThis.document = { body: { classList } };
  globalThis.requestAnimationFrame = (fn) => {
    frames.push(fn);
    return frames.length;
  };

  snapOverlay();
  assert.equal(classList.contains("snapping"), true);
  assert.equal(frames.length, 1);

  frames.shift()();
  assert.equal(classList.contains("snapping"), true);
  assert.equal(frames.length, 1);

  frames.shift()();
  assert.equal(classList.contains("snapping"), false);
  assert.equal(frames.length, 0);
});


test("GridBackdrop: sets extracted sprite and aligns tiles with camera", () => {
  const el = makeElement();
  const backdrop = new GridBackdrop(el);
  backdrop.setSprite({ toDataURL: () => "data:image/png;base64,abc" });
  assert.equal(backdrop.ready, true);
  assert.equal(el.style.backgroundImage, 'url("data:image/png;base64,abc")');
  assert.equal(el.style.opacity, String(GRID_BACKDROP.opacity));

  backdrop.update({
    camera: { x: 300, y: 200 },
    viewW: 538,
    viewH: 405,
    zoom: 1.5,
  });
  const tile = (GRID_BACKDROP.tile * 1.5).toFixed(2);
  assert.equal(el.style.backgroundSize, tile + "px " + tile + "px");
  assert.equal(
    el.style.backgroundPosition,
    (538 / 2 - 300 * 1.5).toFixed(2) + "px " + (405 / 2 - 200 * 1.5).toFixed(2) + "px"
  );
});

test("GridBackdrop: handles missing elements and invalid sprites", () => {
  const el = makeElement();
  const backdrop = new GridBackdrop(el);
  backdrop.setSprite(null);
  assert.equal(backdrop.ready, false);
  backdrop.update({ camera: { x: 0, y: 0 }, viewW: 538, viewH: 405, zoom: 1 });
  assert.equal(el.style.backgroundImage, undefined);

  const broken = new GridBackdrop(el);
  broken.setSprite({ toDataURL: () => { throw new Error("no canvas"); } });
  assert.equal(broken.ready, false);

  const none = new GridBackdrop(null);
  none.setSprite({ toDataURL: () => "data:," });
  none.update({ camera: { x: 0, y: 0 }, viewW: 538, viewH: 405, zoom: 1 });
  assert.equal(none.ready, false);
});
