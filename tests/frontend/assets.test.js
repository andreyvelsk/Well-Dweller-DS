import test from "node:test";
import assert from "node:assert/strict";

import {
  readDataWinSprites,
} from "../../page/js/assets/data-win.js";
import {
  decodePng,
  cropSprite,
  buildArtwork,
} from "../../page/js/assets/artwork.js";
import { loadGameArtwork } from "../../page/js/assets/artwork-loader.js";
import { PAINTED } from "../../page/js/config.js";
import {
  buildDataWin,
  buildRawDataWin,
  chunkReader,
  makeCanvasElement,
  makeReader,
} from "./helpers.js";

const SPEC = {
  mapSprites: ["s_map_small"],
  playerSprites: ["s_player_map_ic"],
  markerSpriteRx: /^(s_star\d*|s_marker_map.*)$/,
  requiredSprites: ["s_map_small", "s_player_map_ic"],
};

function sampleDataWin() {
  return buildDataWin({
    sprites: [
      {
        name: "s_map_small",
        w: 30,
        h: 20,
        ox: 1,
        oy: 2,
        page: 0,
        sx: 3,
        sy: 4,
        sw: 30,
        sh: 20,
        tx: 5,
        ty: 6,
        tw: 30,
        th: 20,
      },
      {
        name: "s_player_map_ic",
        w: 8,
        h: 9,
        ox: 2,
        oy: 3,
        page: 1,
        sx: 7,
        sy: 8,
        sw: 8,
        sh: 9,
        tx: 0,
        ty: 0,
        tw: 8,
        th: 9,
      },
      {
        name: "s_star1",
        w: 4,
        h: 5,
        ox: 1,
        oy: 1,
        page: 0,
      },
      {
        name: "s_ignored",
        w: 4,
        h: 5,
        page: 0,
      },
    ],
    pagePngs: [
      new Uint8Array([10, 20, 30, 40]),
      new Uint8Array([50, 60, 70]),
    ],
  });
}

test("data-win: parses sprites, texture pages and collects only needed PNG pages", async () => {
  const bytes = sampleDataWin();
  const source = chunkReader(bytes, 5);
  const result = await readDataWinSprites(source.reader, SPEC);

  assert.deepEqual(Object.keys(result.selected).sort(), [
    "s_map_small",
    "s_player_map_ic",
    "s_star1",
  ]);
  const map = result.selected.s_map_small;
  assert.deepEqual(map.spr, {
    name: "s_map_small",
    w: 30,
    h: 20,
    ox: 1,
    oy: 2,
    texPtr: map.spr.texPtr,
  });
  assert.deepEqual(map.tp, {
    sx: 3,
    sy: 4,
    sw: 30,
    sh: 20,
    tx: 5,
    ty: 6,
    tw: 30,
    th: 20,
    page: 0,
  });
  assert.equal(result.selected.s_player_map_ic.spr.ox, 2);
  assert.equal(result.selected.s_player_map_ic.tp.page, 1);
  assert.equal(result.selected.s_star1.spr.w, 4);

  assert.deepEqual(Object.keys(result.pageRange).sort(), ["0", "1"]);
  assert.deepEqual(Array.from(result.pageRange[0].buf), [10, 20, 30, 40]);
  assert.deepEqual(Array.from(result.pageRange[1].buf), [50, 60, 70]);
  assert.equal(source.cancelled, 1);
});

test("data-win: does not read texture pages unused by selected sprites", async () => {
  const bytes = buildDataWin({
    sprites: [
      { name: "s_map_small", w: 10, h: 10, page: 0 },
      { name: "s_player_map_ic", w: 4, h: 4, page: 0 },
    ],
    pagePngs: [
      new Uint8Array([1, 2]),
      new Uint8Array([3, 4]),
      new Uint8Array([5, 6]),
    ],
  });
  const source = chunkReader(bytes, 9);
  const result = await readDataWinSprites(source.reader, SPEC);
  assert.deepEqual(Object.keys(result.pageRange), ["0"]);
  assert.deepEqual(Array.from(result.pageRange[0].buf), [1, 2]);
});

test("data-win: rejects malformed header and truncated stream", async () => {
  const bad = new Uint8Array(16);
  bad.set(new TextEncoder().encode("FORM"), 0);
  bad.set(new TextEncoder().encode("NOPE"), 8);
  await assert.rejects(
    () => readDataWinSprites(makeReader([bad]).reader, SPEC),
    /unexpected data\.win header/
  );

  const bytes = sampleDataWin();
  const truncated = bytes.subarray(0, bytes.length - 2);
  await assert.rejects(
    () => readDataWinSprites(makeReader([truncated]).reader, SPEC),
    /data\.win ended early/
  );
});

test("data-win: rejects missing sprite chunks and missing required sprites", async () => {
  const txtrOnly = buildRawDataWin([
    { name: "TXTR", data: Buffer.from([1, 0, 0, 0]) },
  ]);
  await assert.rejects(
    () => readDataWinSprites(makeReader([txtrOnly]).reader, SPEC),
    /sprite chunks are missing from data\.win/
  );

  const missingPlayer = buildDataWin({
    sprites: [{ name: "s_map_small", w: 10, h: 10, page: 0 }],
    pagePngs: [new Uint8Array([1])],
  });
  await assert.rejects(
    () => readDataWinSprites(makeReader([missingPlayer]).reader, SPEC),
    /map sprites are missing from data\.win/
  );
});

test("data-win: rejects invalid texture table and texture entries", async () => {
  const badTable = Buffer.alloc(8);
  badTable.writeUInt32LE(1, 0); // texCount
  badTable.writeUInt32LE(0, 4); // pointer below entry table -> invalid
  const rawTable = buildRawDataWin([
    { name: "STRG", data: Buffer.alloc(0) },
    { name: "SPRT", data: Buffer.alloc(0) },
    { name: "TPAG", data: Buffer.alloc(0) },
    { name: "TXTR", data: badTable },
  ]);
  await assert.rejects(
    () => readDataWinSprites(makeReader([rawTable]).reader, SPEC),
    /invalid texture table/
  );

  const badEntry = Buffer.alloc(44);
  badEntry.writeUInt32LE(2, 0); // texCount
  badEntry.writeUInt32LE(40, 4); // valid entry at absolute 40 -> offset 4
  badEntry.writeUInt32LE(8, 8); // below base -> invalid entry
  const rawEntry = buildRawDataWin([
    { name: "STRG", data: Buffer.alloc(0) },
    { name: "SPRT", data: Buffer.alloc(0) },
    { name: "TPAG", data: Buffer.alloc(0) },
    { name: "TXTR", data: badEntry },
  ]);
  await assert.rejects(
    () => readDataWinSprites(makeReader([rawEntry]).reader, SPEC),
    /invalid texture entry/
  );
});

test("data-win: rejects missing or empty game texture pages", async () => {
  const missingPage = buildDataWin({
    sprites: [
      { name: "s_map_small", w: 10, h: 10, page: 5 },
      { name: "s_player_map_ic", w: 4, h: 4, page: 0 },
    ],
    pagePngs: [new Uint8Array([1, 2])],
  });
  await assert.rejects(
    () => readDataWinSprites(makeReader([missingPage]).reader, SPEC),
    /game texture page 5 is missing/
  );

  const emptyPage = buildDataWin({
    sprites: [
      { name: "s_map_small", w: 10, h: 10, page: 0 },
      { name: "s_player_map_ic", w: 4, h: 4, page: 0 },
    ],
    pagePngs: [null],
  });
  await assert.rejects(
    () => readDataWinSprites(makeReader([emptyPage]).reader, SPEC),
    /game texture page 0 is missing/
  );
});

function installFakeDom(t, { failDecode = false } = {}) {
  const previous = {
    document: globalThis.document,
    Image: globalThis.Image,
    URL: globalThis.URL,
  };
  const created = [];
  let createdUrls = 0;
  let revokedUrls = 0;
  let loadedImages = 0;
  let failedImages = 0;

  globalThis.document = {
    createElement(tag) {
      assert.equal(tag, "canvas");
      const canvas = makeCanvasElement();
      created.push(canvas);
      return canvas;
    },
  };
  class FakeImage {
    set src(value) {
      this._src = value;
      if (failDecode) {
        failedImages++;
        if (this.onerror) this.onerror();
      } else {
        loadedImages++;
        if (this.onload) this.onload();
      }
    }
  }
  globalThis.Image = FakeImage;
  globalThis.URL = {
    createObjectURL(blob) {
      assert.ok(blob instanceof Blob);
      createdUrls++;
      return "blob:fake-" + createdUrls;
    },
    revokeObjectURL() {
      revokedUrls++;
    },
  };

  t.after(() => {
    if (previous.document === undefined) delete globalThis.document;
    else globalThis.document = previous.document;
    if (previous.Image === undefined) delete globalThis.Image;
    else globalThis.Image = previous.Image;
    if (previous.URL === undefined) delete globalThis.URL;
    else globalThis.URL = previous.URL;
  });

  return {
    created,
    stats: () => ({ createdUrls, revokedUrls, loadedImages, failedImages }),
  };
}

test("artwork: cropSprite sizes canvas and draws with smoothing", (t) => {
  const dom = installFakeDom(t);
  const page = { id: "page" };
  const canvas = cropSprite(
    page,
    { w: 10, h: 20 },
    { sx: 1, sy: 2, sw: 10, sh: 20, tx: 3, ty: 4, tw: 10, th: 20 },
    0.5
  );
  assert.equal(canvas.width, 5);
  assert.equal(canvas.height, 10);
  const ctx = canvas.getContext("2d");
  assert.equal(ctx.imageSmoothingEnabled, true);
  assert.equal(ctx.imageSmoothingQuality, "high");
  assert.deepEqual(ctx.callsOf("drawImage"), [
    ["drawImage", page, 1, 2, 10, 20, 1.5, 2, 5, 10],
  ]);

  const tiny = cropSprite(
    page,
    { w: 1, h: 1 },
    { sx: 0, sy: 0, sw: 1, sh: 1, tx: 0, ty: 0, tw: 1, th: 1 },
    0.01
  );
  assert.equal(tiny.width, 1);
  assert.equal(tiny.height, 1);
  assert.equal(dom.created.length, 2);
});

test("artwork: decodePng resolves on load and rejects on error", async (t) => {
  const dom = installFakeDom(t);
  const img = await decodePng(new Uint8Array([1, 2, 3]));
  assert.ok(img instanceof Image);
  assert.equal(dom.stats().revokedUrls, 1);

  const previousImage = globalThis.Image;
  globalThis.Image = class {
    set src(value) {
      this._src = value;
      if (this.onerror) this.onerror();
    }
  };
  await assert.rejects(() => decodePng(new Uint8Array([1])), /could not decode game texture/);
  assert.equal(dom.stats().revokedUrls, 2);
  globalThis.Image = previousImage;
});

function sampleSelected() {
  const tp = (page, extra = {}) => ({
    sx: 1,
    sy: 2,
    sw: 4,
    sh: 5,
    tx: 6,
    ty: 7,
    tw: 4,
    th: 5,
    page,
    ...extra,
  });
  return {
    s_map_small: {
      spr: { name: "s_map_small", w: 2580, h: 900, ox: 0, oy: 0 },
      tp: tp(0),
    },
    s_map_zoom: {
      spr: { name: "s_map_zoom", w: 3440, h: 3520, ox: 1, oy: 2 },
      tp: tp(0),
    },
    s_map_zoom2: {
      spr: { name: "s_map_zoom2", w: 3440, h: 3520, ox: 1, oy: 2 },
      tp: tp(1),
    },
    s_map_zoom3: {
      spr: { name: "s_map_zoom3", w: 3440, h: 3520, ox: 1, oy: 2 },
      tp: tp(0),
    },
    s_map_grid: {
      spr: { name: "s_map_grid", w: 100, h: 100, ox: 50, oy: 50 },
      tp: tp(0),
    },
    s_player_map_ic: {
      spr: { name: "s_player_map_ic", w: 32, h: 32, ox: 16, oy: 16 },
      tp: tp(1),
    },
    s_marker_map_zoom2: {
      spr: { name: "s_marker_map_zoom2", w: 40, h: 40, ox: 20, oy: 20 },
      tp: tp(0),
    },
    s_star1: {
      spr: { name: "s_star1", w: 10, h: 12, ox: 3, oy: 4 },
      tp: tp(0),
    },
    s_ignored: {
      spr: { name: "s_ignored", w: 8, h: 8, ox: 0, oy: 0 },
      tp: tp(0),
    },
  };
}

test("artwork: buildArtwork decodes pages and builds all sprite groups", async (t) => {
  const dom = installFakeDom(t);
  const selected = sampleSelected();
  const pageRange = {
    0: { buf: new Uint8Array([1, 2]) },
    1: { buf: new Uint8Array([3, 4]) },
  };
  const artwork = await buildArtwork(selected, pageRange);

  assert.equal(artwork.width, 2580);
  assert.equal(artwork.height, 900);
  assert.equal(artwork.gridSprite.width, 2580);
  assert.equal(artwork.gridSprite.height, 900);
  assert.equal(artwork.backgroundGrid.width, 100);
  assert.equal(artwork.backgroundGrid.height, 100);

  assert.equal(artwork.paintedPages.length, PAINTED.pages.length);
  assert.deepEqual(
    artwork.paintedPages.map((p) => [p.name, p.x, p.img.width, p.img.height]),
    [
      ["s_map_zoom", 0, 1720, 1760],
      ["s_map_zoom2", 3440, 1720, 1760],
      ["s_map_zoom3", 6880, 1720, 1760],
    ]
  );

  assert.deepEqual(Object.keys(artwork.markerImages).sort(), [
    "s_marker_map_zoom2",
    "s_star1",
  ]);
  assert.deepEqual(artwork.markerMeta.s_star1, { w: 10, h: 12, ox: 3, oy: 4 });
  assert.deepEqual(artwork.markerMeta.s_marker_map_zoom2, {
    w: 40,
    h: 40,
    ox: 20,
    oy: 20,
  });
  assert.equal(artwork.playerIcon.width, 32);
  assert.equal(artwork.playerIcon.height, 32);
  assert.equal(artwork.playerRing.width, 40);
  assert.equal(artwork.playerRing.height, 40);

  const stats = dom.stats();
  assert.equal(stats.createdUrls, 2);
  assert.equal(stats.revokedUrls, 2);
  assert.equal(stats.loadedImages, 2);
  // grid + background grid + 3 painted + 2 markers + icon + ring
  assert.equal(dom.created.length, 9);
});

function fullSprites() {
  return [
    { name: "s_map_small", w: 20, h: 10, page: 0 },
    { name: "s_map_zoom", w: 40, h: 40, page: 0 },
    { name: "s_map_zoom2", w: 40, h: 40, page: 1 },
    { name: "s_map_zoom3", w: 40, h: 40, page: 0 },
    { name: "s_player_map_ic", w: 8, h: 8, page: 1 },
    { name: "s_marker_map_zoom2", w: 8, h: 8, page: 0 },
    { name: "s_map_grid", w: 100, h: 100, page: 0 },
  ];
}

test("artwork-loader: reports fetch and stream errors", async (t) => {
  const previousWindow = globalThis.window;
  t.after(() => {
    if (previousWindow === undefined) delete globalThis.window;
    else globalThis.window = previousWindow;
  });

  globalThis.window = {};
  await assert.rejects(() => loadGameArtwork(), /Fetch API is unavailable/);

  globalThis.window = {
    async fetch() {
      return { ok: false, status: 404 };
    },
  };
  await assert.rejects(() => loadGameArtwork("/x"), /data\.win is not readable \(404\)/);

  globalThis.window = {
    async fetch() {
      return { ok: true, body: null };
    },
  };
  await assert.rejects(() => loadGameArtwork("/x"), /streaming fetch is unavailable/);
});

test("artwork-loader: loads data.win through fetch stream and returns artwork", async (t) => {
  installFakeDom(t);
  const previousWindow = globalThis.window;
  t.after(() => {
    if (previousWindow === undefined) delete globalThis.window;
    else globalThis.window = previousWindow;
  });

  const bytes = buildDataWin({
    sprites: fullSprites(),
    pagePngs: [new Uint8Array([1, 2, 3]), new Uint8Array([4, 5])],
  });
  let requestedUrl = null;
  globalThis.window = {
    async fetch(url) {
      requestedUrl = url;
      const source = chunkReader(bytes, 11);
      return {
        ok: true,
        status: 200,
        body: { getReader: () => source.reader },
      };
    },
  };

  const artwork = await loadGameArtwork("/game/data.win");
  assert.equal(requestedUrl, "/game/data.win");
  assert.equal(artwork.width, 20);
  assert.equal(artwork.height, 10);
  assert.equal(artwork.paintedPages.length, 3);
  assert.equal(artwork.playerIcon.width, 8);
  assert.equal(artwork.playerRing.width, 8);
});
