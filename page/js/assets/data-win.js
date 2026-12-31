import { StreamCursor } from "../core/stream-cursor.js";
import { readU32, readU16, readCString } from "../core/binary.js";

// Reads the GameMaker 2024.14 data.win container used by Well Dweller 1.0:
// walks the chunk table, keeps SPRT/TPAG/STRG in memory, then reads the TXTR
// table at its chunk offset and collects only the PNG page byte ranges needed
// for the requested sprites (never materialises the 408 MB file as a whole).

export async function readDataWinSprites(reader, spec) {
  const cursor = new StreamCursor(reader);

  const header = await cursor.read(16);
  if (readCString(header, 0, 4) !== "FORM" || readCString(header, 8, 12) !== "GEN8") {
    throw new Error("unexpected data.win header");
  }
  const gen8Size = readU32(header, 12);
  const chunkStart = 16 + gen8Size;
  await cursor.skip(Math.max(0, chunkStart - cursor.pos));

  let sprt = null;
  let tpag = null;
  let strg = null;

  for (;;) {
    const chunkDataStart = cursor.pos + 8;
    const head = await cursor.read(8);
    const name = readCString(head, 0, 4);
    const size = readU32(head, 4);

    if (name === "SPRT" || name === "TPAG" || name === "STRG") {
      const bytes = await cursor.read(size);
      if (name === "SPRT") sprt = { bytes, base: chunkDataStart };
      else if (name === "TPAG") tpag = { bytes, base: chunkDataStart };
      else strg = { bytes, base: chunkDataStart };
      continue;
    }
    if (name === "TXTR") {
      return readTextures(cursor, sprt, tpag, strg, spec);
    }
    await cursor.skip(size);
  }
}

async function readTextures(cursor, sprt, tpag, strg, spec) {
  if (!sprt || !tpag || !strg) {
    throw new Error("sprite chunks are missing from data.win");
  }

  const texCount = readU32(await cursor.read(4), 0);
  const ptrBytes = await cursor.read(texCount * 4);
  const ptrs = [];
  let maxEnd = 0;
  for (let i = 0; i < texCount; i++) {
    const p = readU32(ptrBytes, i * 4);
    ptrs.push(p);
    if (p + 28 > maxEnd) maxEnd = p + 28;
  }
  if (maxEnd < cursor.pos) throw new Error("invalid texture table");

  const entryBytes = await cursor.read(maxEnd - cursor.pos);
  const base = cursor.pos - entryBytes.length;
  const textures = [];
  for (let j = 0; j < texCount; j++) {
    const off = ptrs[j] - base;
    if (off < 0 || off + 28 > entryBytes.length) {
      throw new Error("invalid texture entry");
    }
    textures.push({
      pngLen: readU32(entryBytes, off + 8),
      w: readU32(entryBytes, off + 12),
      h: readU32(entryBytes, off + 16),
      pngPtr: readU32(entryBytes, off + 24),
    });
  }

  const selected = selectSprites(sprt, tpag, strg, spec);
  const pageRange = {};
  const ranges = [];
  for (const name of Object.keys(selected)) {
    const pgKey = selected[name].tp.page;
    if (pageRange[pgKey]) continue;
    const tex = textures[pgKey];
    if (!tex || !tex.pngLen) {
      throw new Error("game texture page " + pgKey + " is missing");
    }
    const range = { start: tex.pngPtr, end: tex.pngPtr + tex.pngLen, buf: null };
    pageRange[pgKey] = range;
    ranges.push(range);
  }

  await cursor.collect(ranges);
  try {
    const cancelled = cursor.reader.cancel();
    if (cancelled && typeof cancelled.catch === "function") cancelled.catch(() => {});
  } catch (_) {}

  return { selected, pageRange };
}

function selectSprites(sprt, tpag, strg, spec) {
  const sprtBytes = sprt.bytes;
  const sprtBase = sprt.base;
  const strgBytes = strg.bytes;
  const strgBase = strg.base;

  const spriteCount = readU32(sprtBytes, 0);
  const spritePtrs = [];
  for (let si = 0; si < spriteCount; si++) {
    spritePtrs.push(readU32(sprtBytes, 4 + si * 4));
  }

  const sprites = {};
  for (let sk = 0; sk < spritePtrs.length; sk++) {
    const sp = spritePtrs[sk] - sprtBase;
    if (sp < 0 || sp + 92 > sprtBytes.length) continue;
    const namePtr = readU32(sprtBytes, sp);
    const nameOff = namePtr - strgBase;
    if (nameOff < 0 || nameOff >= strgBytes.length) continue;
    const name = readCString(strgBytes, nameOff, Math.min(strgBytes.length, nameOff + 80));
    if (!name) continue;
    if (spec.mapSprites.indexOf(name) < 0 &&
        spec.playerSprites.indexOf(name) < 0 &&
        !spec.markerSpriteRx.test(name)) {
      continue;
    }
    sprites[name] = {
      name,
      w: readU32(sprtBytes, sp + 4),
      h: readU32(sprtBytes, sp + 8),
      ox: readU32(sprtBytes, sp + 48),
      oy: readU32(sprtBytes, sp + 52),
      texPtr: readU32(sprtBytes, sp + 88),
    };
  }

  const tpagBytes = tpag.bytes;
  const tpagBase = tpag.base;
  const tpagCount = readU32(tpagBytes, 0);
  const tpagPtrs = [];
  for (let ti = 0; ti < tpagCount; ti++) {
    tpagPtrs.push(readU32(tpagBytes, 4 + ti * 4));
  }

  const textureItems = {};
  for (let tj = 0; tj < tpagPtrs.length; tj++) {
    const tptr = tpagPtrs[tj];
    const toff = tptr - tpagBase;
    if (toff < 0 || toff + 22 > tpagBytes.length) continue;
    textureItems[tptr] = {
      sx: readU16(tpagBytes, toff + 0),
      sy: readU16(tpagBytes, toff + 2),
      sw: readU16(tpagBytes, toff + 4),
      sh: readU16(tpagBytes, toff + 6),
      tx: readU16(tpagBytes, toff + 8),
      ty: readU16(tpagBytes, toff + 10),
      tw: readU16(tpagBytes, toff + 12),
      th: readU16(tpagBytes, toff + 14),
      page: readU16(tpagBytes, toff + 20),
    };
  }

  const selected = {};
  for (const name of Object.keys(sprites)) {
    const spr = sprites[name];
    const item = textureItems[spr.texPtr];
    if (item) selected[name] = { spr, tp: item };
  }

  for (let i = 0; i < spec.requiredSprites.length; i++) {
    if (!selected[spec.requiredSprites[i]]) {
      throw new Error("map sprites are missing from data.win");
    }
  }
  return selected;
}
