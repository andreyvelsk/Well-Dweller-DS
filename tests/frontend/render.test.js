import test from "node:test";
import assert from "node:assert/strict";

import { Camera } from "../../page/js/domain/camera.js";
import { GridLayer } from "../../page/js/render/grid-layer.js";
import { drawPaintedMap } from "../../page/js/render/painted-layer.js";
import { drawMarkers } from "../../page/js/render/marker-layer.js";
import { MapRenderer } from "../../page/js/render/map-renderer.js";
import { buildSoftMask, SoftMaskCache } from "../../page/js/render/soft-mask.js";
import { GRID, PAINTED, STYLE, MARKER_SCALE } from "../../page/js/config.js";
import { makeCanvasElement, makeCtx } from "./helpers.js";

test("GridLayer: setSprite stores the sprite", (t) => {
  const layer = new GridLayer();
  assert.equal(layer.sprite, null);
  const sprite = { id: "sprite", width: 54, height: 35 };
  layer.setSprite(sprite);
  assert.equal(layer.sprite, sprite);
});

test("GridLayer: draw covers the visible sprite region and skips offscreen", (t) => {
  const layer = new GridLayer();
  const sprite = { id: "sprite", width: 100, height: 80 };
  layer.setSprite(sprite);
  const out = makeCtx();
  const camera = new Camera(1);
  camera.x = 0;
  camera.y = 0;

  layer.draw(out, {
    camera,
    viewW: 100,
    viewH: 80,
    zoom: 1,
  });
  assert.equal(out.imageSmoothingEnabled, true);
  assert.equal(out.imageSmoothingQuality, "high");
  assert.deepEqual(out.callsOf("drawImage"), [
    ["drawImage", sprite, 0, 0, 50, 40, 0, 0, 50, 40],
  ]);

  // Camera far outside the map: nothing to draw.
  const off = makeCtx();
  camera.x = 10000;
  camera.y = 10000;
  layer.draw(off, { camera, viewW: 100, viewH: 80, zoom: 1 });
  assert.deepEqual(off.callsOf("drawImage"), []);

  // No sprite: no-op.
  const empty = new GridLayer();
  const emptyOut = makeCtx();
  empty.draw(emptyOut, { camera, viewW: 100, viewH: 80, zoom: 1 });
  assert.deepEqual(emptyOut.calls, []);
});

test("drawPaintedMap: draws visible pages without a hard cell clip", () => {
  const pages = [
    { name: "s_map_zoom", x: 0, img: { id: "p0" } },
    { name: "s_map_zoom2", x: 3440, img: { id: "p1" } },
    { name: "s_map_zoom3", x: 6880, img: { id: "p2" } },
  ];
  const ctx = makeCtx();
  const camera = new Camera(1);
  camera.x = 0;
  camera.y = 0;

  drawPaintedMap(ctx, {
    paintedPages: pages,
    camera,
    viewW: 100,
    viewH: 80,
    zoom: 1,
  });

  assert.equal(ctx.callsOf("clip").length, 0);
  assert.equal(ctx.imageSmoothingEnabled, true);
  assert.equal(ctx.imageSmoothingQuality, "high");
  const pageW = PAINTED.pageW / PAINTED.scale;
  const pageH = PAINTED.pageH / PAINTED.scale;
  assert.deepEqual(ctx.callsOf("drawImage"), [
    ["drawImage", pages[0].img, 0, 0, pageW, pageH],
  ]);
});

test("drawPaintedMap: selects page near camera and skips other pages", () => {
  const ctx = makeCtx();
  const pages = [
    { name: "p0", x: 0, img: { id: "i0" } },
    { name: "p1", x: 3440, img: { id: "i1" } },
    { name: "p2", x: 6880, img: { id: "i2" } },
  ];
  const camera = new Camera(1);
  camera.x = 2000;
  camera.y = 100;
  drawPaintedMap(ctx, {
    paintedPages: pages,
    camera,
    viewW: 100,
    viewH: 80,
    zoom: 1,
  });
  const pageW = PAINTED.pageW / PAINTED.scale;
  const pageH = PAINTED.pageH / PAINTED.scale;
  assert.deepEqual(ctx.callsOf("drawImage"), [
    ["drawImage", pages[2].img, 1720, 0, pageW, pageH],
  ]);
});

test("drawPaintedMap: no-op for wrong page count", () => {
  const ctx = makeCtx();
  const camera = new Camera(1);
  const pages = [
    { name: "p0", x: 0, img: {} },
    { name: "p1", x: 3440, img: {} },
    { name: "p2", x: 6880, img: {} },
  ];
  drawPaintedMap(ctx, {
    paintedPages: pages.slice(0, 2),
    camera,
    viewW: 100,
    viewH: 80,
    zoom: 1,
  });
  assert.deepEqual(ctx.calls, []);
});

function withFakeDocument(t) {
  const previousDocument = globalThis.document;
  const canvases = [];
  globalThis.document = {
    createElement() {
      const c = makeCanvasElement();
      canvases.push(c);
      return c;
    },
  };
  t.after(() => {
    if (previousDocument === undefined) delete globalThis.document;
    else globalThis.document = previousDocument;
  });
  return canvases;
}

test("buildSoftMask: explored cells are opaque and neighbours fade outward", (t) => {
  const canvases = withFakeDocument(t);
  // 2 columns: row0 "12", row1 "02" -> explored cells at (1,0) and (1,1).
  const opts = { width: 54, height: 35, offsetX: 3, offsetY: 3, feather: 6, edgeAlpha: 0.5 };
  const out = buildSoftMask("1202", 2, opts);
  assert.equal(canvases.length, 1);
  assert.equal(out, canvases[0]);
  const img = out.ctx.lastImageData;
  const alphaAt = (x, y) => img.data[(y * opts.width + x) * 4 + 3];

  // Explored cell core is opaque; the rim cell fades with distance from its
  // explored neighbour and is fully transparent past the feather distance.
  assert.equal(alphaAt(30, 10), 255);
  assert.equal(alphaAt(30, 22), 255);
  const nearEdge = alphaAt(26, 10); // 1 px left of the explored edge at x=27
  const farther = alphaAt(23, 10);  // 4 px left
  const beyond = alphaAt(20, 10);   // 7 px left, past the 6 px feather
  assert.ok(nearEdge > farther && farther > 0);
  assert.ok(nearEdge <= 128);
  assert.equal(beyond, 0);

  // No explored cells: the whole mask stays transparent.
  const empty = buildSoftMask("0000", 2, opts);
  assert.equal(empty.ctx.lastImageData.data[3], 0);
});

test("SoftMaskCache: reuses canvas until mask/style inputs change", (t) => {
  const calls = [];
  const cache = new SoftMaskCache((mask, cols, opts) => {
    const canvas = { id: calls.length, mask, cols, opts };
    calls.push(canvas);
    return canvas;
  });
  const opts = { width: 100, height: 80, offsetX: 0, offsetY: 0, feather: 3.5 };
  const a = cache.get("2", 1, opts);
  assert.equal(cache.get("2", 1, opts), a);
  const b = cache.get("22", 2, opts);
  assert.notEqual(b, a);
  const c = cache.get("22", 2, { ...opts, offsetX: 3, offsetY: 3 });
  assert.notEqual(c, b);
});

test("drawMarkers: draws grid markers with sprite meta and fallback dots", () => {
  const ctx = makeCtx();
  const camera = new Camera(2);
  camera.x = 500;
  camera.y = 300;
  const viewW = 500;
  const viewH = 400;
  const img = { id: "star" };
  const markerImages = { s_star: img };
  const markerMeta = { s_star: { w: 20, h: 10, ox: 5, oy: 4 } };

  drawMarkers(ctx, {
    markers: [
      { x: 20, y: 15, sprite: "s_star" },
      { x: 24, y: 18, sprite: "s_unknown" },
    ],
    markerImages,
    markerMeta,
    style: STYLE.GRID,
    camera,
    viewW,
    viewH,
    zoom: 2,
  });

  assert.equal(ctx.callsOf("save").length, 1);
  assert.equal(ctx.callsOf("restore").length, 1);

  const sp1 = camera.worldToScreen(20 * GRID.cellW, 15 * GRID.cellH, viewW, viewH);
  const k = MARKER_SCALE * 2;
  const draws = ctx.callsOf("drawImage");
  assert.equal(draws.length, 1);
  assert.equal(draws[0][1], img);
  assert.ok(Math.abs(draws[0][2] - (sp1.x - 5 * k)) < 1e-9);
  assert.ok(Math.abs(draws[0][3] - (sp1.y - 4 * k)) < 1e-9);
  assert.equal(draws[0][4], 20 * k);
  assert.equal(draws[0][5], 10 * k);

  const sp2 = camera.worldToScreen(24 * GRID.cellW, 18 * GRID.cellH, viewW, viewH);
  const arcs = ctx.callsOf("arc");
  assert.equal(arcs.length, 1);
  assert.equal(arcs[0][1], sp2.x);
  assert.equal(arcs[0][2], sp2.y);
  assert.equal(arcs[0][3], 7); // max(2.5, min(7, 4 * zoom))
  assert.equal(ctx.fillStyle, "rgba(255, 191, 71, 0.9)");
  assert.equal(ctx.callsOf("fill").length, 1);
  assert.equal(ctx.callsOf("stroke").length, 1);
});

test("drawMarkers: painted style prefers zoom fields and sprite_zoom with fallbacks", () => {
  const ctx = makeCtx();
  const camera = new Camera(0.5);
  camera.x = 500;
  camera.y = 300;
  const imgZoom = { id: "zoom" };
  const imgGrid = { id: "grid" };
  const markerImages = { s_zoom: imgZoom, s_grid: imgGrid };
  const markerMeta = {
    s_zoom: { w: 12, h: 12, ox: 0, oy: 0 },
    s_grid: { w: 8, h: 8, ox: 0, oy: 0 },
  };
  drawMarkers(ctx, {
    markers: [
      {
        x: 1,
        y: 1,
        x_zoom: 15,
        y_zoom: 8,
        sprite: "s_grid",
        sprite_zoom: "s_zoom",
      },
      { x: 12, y: 9, sprite: "s_grid" },
    ],
    markerImages,
    markerMeta,
    style: STYLE.PAINTED,
    camera,
    viewW: 500,
    viewH: 400,
    zoom: 0.5,
  });

  const draw1 = ctx.callsOf("drawImage");
  assert.equal(draw1.length, 2);
  const sp1 = camera.worldToScreen(15 * GRID.cellW, 8 * GRID.cellH, 500, 400);
  assert.equal(draw1[0][1], imgZoom);
  assert.ok(Math.abs(draw1[0][2] - sp1.x) < 1e-9);

  const sp2 = camera.worldToScreen(12 * GRID.cellW, 9 * GRID.cellH, 500, 400);
  assert.equal(draw1[1][1], imgGrid);
  assert.ok(Math.abs(draw1[1][2] - sp2.x) < 1e-9);

  // Fallback dot radius at low zoom is clamped to 2.5.
  const dotCtx = makeCtx();
  drawMarkers(dotCtx, {
    markers: [{ x: 10, y: 5, sprite: "missing" }],
    markerImages,
    markerMeta,
    style: STYLE.GRID,
    camera,
    viewW: 500,
    viewH: 400,
    zoom: 0.5,
  });
  assert.equal(dotCtx.callsOf("arc")[0][3], 2.5);
});

test("drawMarkers: skips offscreen, invalid and missing entries", () => {
  const ctx = makeCtx();
  const camera = new Camera(1);
  camera.x = 500;
  camera.y = 300;
  drawMarkers(ctx, {
    markers: null,
    markerImages: {},
    markerMeta: {},
    style: STYLE.GRID,
    camera,
    viewW: 500,
    viewH: 400,
    zoom: 1,
  });
  assert.deepEqual(ctx.calls, []);

  drawMarkers(ctx, {
    markers: [
      null,
      { x: NaN, y: 1 },
      { x: "bad", y: 2 },
      { x: -500, y: -500 },
    ],
    markerImages: {},
    markerMeta: {},
    style: STYLE.GRID,
    camera,
    viewW: 500,
    viewH: 400,
    zoom: 1,
  });
  assert.equal(ctx.callsOf("save").length, 1);
  assert.equal(ctx.callsOf("restore").length, 1);
  assert.equal(ctx.callsOf("drawImage").length, 0);
  assert.equal(ctx.callsOf("arc").length, 0);
});

function installWindow(t, values) {
  if (values.document && !values.document.createElement) {
    values.document.createElement = () => makeCanvasElement();
  }
  const previousWindow = globalThis.window;
  const previousDocument = globalThis.document;
  t.after(() => {
    if (previousWindow === undefined) delete globalThis.window;
    else globalThis.window = previousWindow;
    if (previousDocument === undefined) delete globalThis.document;
    else globalThis.document = previousDocument;
  });
  globalThis.window = values.window;
  globalThis.document = values.document;
}

test("MapRenderer: resize uses viewport and clamps device pixel ratio", (t) => {
  installWindow(t, {
    window: { innerWidth: 800, innerHeight: 600, devicePixelRatio: 2 },
    document: { documentElement: { clientWidth: 640, clientHeight: 480 } },
  });
  const canvas = makeCanvasElement();
  const renderer = new MapRenderer(canvas, { draw() {} });
  assert.equal(renderer.viewW, 538);
  assert.equal(renderer.viewH, 405);
  assert.equal(renderer.dpr, 1);

  renderer.resize();
  assert.equal(renderer.viewW, 800);
  assert.equal(renderer.viewH, 600);
  assert.equal(renderer.dpr, 2);
  assert.equal(canvas.width, 1600);
  assert.equal(canvas.height, 1200);
  assert.equal(canvas.style.width, "800px");
  assert.equal(canvas.style.height, "600px");
  assert.deepEqual(canvas.ctx.callsOf("setTransform"), [["setTransform", 2, 0, 0, 2, 0, 0]]);

  globalThis.window = { innerWidth: 0, innerHeight: 0, devicePixelRatio: 0 };
  renderer.resize();
  assert.equal(renderer.viewW, 640);
  assert.equal(renderer.viewH, 480);
  assert.equal(renderer.dpr, 1);

  globalThis.window = { innerWidth: 100, innerHeight: 100, devicePixelRatio: 9 };
  globalThis.document = { documentElement: { clientWidth: 0, clientHeight: 0 } };
  renderer.resize();
  assert.equal(renderer.dpr, 3);
  assert.equal(canvas.width, 300);
  assert.equal(canvas.height, 300);

  globalThis.window = {};
  renderer.resize();
  assert.equal(renderer.viewW, 538);
  assert.equal(renderer.viewH, 405);
  assert.equal(renderer.dpr, 1);
});

test("MapRenderer: render clears, clamps camera and dispatches grid layer", (t) => {
  installWindow(t, {
    window: { innerWidth: 400, innerHeight: 300, devicePixelRatio: 1 },
    document: { documentElement: { clientWidth: 400, clientHeight: 300 } },
  });
  const canvas = makeCanvasElement();
  const layerCalls = [];
  const gridLayer = {
    draw(...args) {
      layerCalls.push(args);
    },
  };
  const renderer = new MapRenderer(canvas, gridLayer);
  const ctx = canvas.ctx;
  const camera = new Camera(1);
  camera.x = 500;
  camera.y = 300;
  const mask = "012";
  const markerImages = {};
  const markerMeta = {};
  const artwork = {
    gridSprite: {},
    paintedPages: [],
    markerImages,
    markerMeta,
  };

  renderer.render({
    style: STYLE.GRID,
    camera,
    worldW: 2580,
    worldH: 900,
    mask,
    cols: 1,
    artwork,
    styleReady: true,
    markers: [{ x: 25, y: 15 }],
  });

  assert.deepEqual(ctx.callsOf("clearRect"), [["clearRect", 0, 0, 400, 300]]);
  assert.deepEqual(ctx.callsOf("translate").slice(0, 2), [
    ["translate", 200, 150],
    ["translate", -camera.x, -camera.y],
  ]);
  assert.deepEqual(ctx.callsOf("scale"), [["scale", 1, 1]]);
  assert.equal(layerCalls.length, 1);
  const [drawCtx, opts] = layerCalls[0];
  assert.equal(drawCtx, ctx);
  assert.equal(opts.mask, mask);
  assert.equal(opts.cols, 1);
  assert.equal(opts.camera, camera);
  assert.equal(opts.viewW, 400);
  assert.equal(opts.viewH, 300);
  assert.equal(opts.zoom, camera.zoom);
  // After the map layer the soft mask is applied with destination-in; then
  // the camera transform is restored and markers are drawn (fallback dot).
  const composite = ctx.callsOf("drawImage");
  assert.equal(composite.length, 1);
  assert.equal(composite[0][1].width, 2580);
  assert.equal(composite[0][1].height, 900);
  assert.equal(composite[0][2], 0);
  assert.equal(composite[0][3], 0);
  assert.equal(composite[0][4], 2580);
  assert.equal(composite[0][5], 900);
  assert.equal(ctx.callsOf("save").length, 3);
  assert.equal(ctx.callsOf("restore").length, 3);
  assert.equal(ctx.callsOf("arc").length, 1);
});

test("MapRenderer: render dispatches painted layer and early-returns without map", (t) => {
  installWindow(t, {
    window: { innerWidth: 400, innerHeight: 300, devicePixelRatio: 1 },
    document: { documentElement: { clientWidth: 400, clientHeight: 300 } },
  });
  const canvas = makeCanvasElement();
  let gridDraws = 0;
  const renderer = new MapRenderer(canvas, {
    draw() {
      gridDraws++;
    },
  });
  const ctx = canvas.ctx;
  const camera = new Camera(1);
  camera.x = 100;
  camera.y = 100;
  const pages = [
    { name: "p0", x: 0, img: { id: "0" } },
    { name: "p1", x: 3440, img: { id: "1" } },
    { name: "p2", x: 6880, img: { id: "2" } },
  ];
  const artwork = {
    gridSprite: {},
    paintedPages: pages,
    markerImages: {},
    markerMeta: {},
  };

  // No mask -> only clear/transform/clamp happen.
  renderer.render({
    style: STYLE.PAINTED,
    camera,
    worldW: 2580,
    worldH: 900,
    mask: null,
    cols: 1,
    artwork,
    styleReady: true,
    markers: [],
  });
  assert.equal(gridDraws, 0);
  assert.equal(ctx.callsOf("drawImage").length, 0);
  assert.equal(ctx.callsOf("save").length, 0);

  // Valid painted scene actually draws a page.
  const mask = "2" + "0".repeat(106);
  renderer.render({
    style: STYLE.PAINTED,
    camera,
    worldW: 2580,
    worldH: 900,
    mask,
    cols: 106,
    artwork,
    styleReady: true,
    markers: [],
  });
  assert.equal(gridDraws, 0);
  const draws = ctx.callsOf("drawImage");
  assert.ok(draws.length >= 2);
  assert.equal(draws[0][1], pages[0].img);
  assert.equal(ctx.callsOf("clip").length, 0);
  // The last drawImage is the soft mask composited over the painted pages.
  assert.equal(draws[draws.length - 1][1].width, 2580);
  assert.equal(draws[draws.length - 1][1].height, 900);

  // Not ready -> no map drawing.
  const before = ctx.callsOf("drawImage").length;
  renderer.render({
    style: STYLE.GRID,
    camera,
    worldW: 2580,
    worldH: 900,
    mask: "2",
    cols: 1,
    artwork,
    styleReady: false,
    markers: [],
  });
  assert.equal(ctx.callsOf("drawImage").length, before);
  assert.equal(gridDraws, 0);
});
