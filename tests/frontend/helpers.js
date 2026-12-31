import assert from "node:assert/strict";

export function makeReader(chunks) {
  const list = Array.isArray(chunks) ? chunks : [chunks];
  let index = 0;
  let cancelled = 0;
  const reader = {
    async read() {
      if (index >= list.length) return { done: true, value: undefined };
      return { done: false, value: list[index++] };
    },
    cancel() {
      cancelled++;
      return Promise.resolve();
    },
  };
  return {
    reader,
    get cancelled() {
      return cancelled;
    },
    get reads() {
      return index;
    },
  };
}

export function chunkReader(bytes, chunkSize = 7) {
  assert.ok(chunkSize > 0);
  const chunks = [];
  for (let i = 0; i < bytes.length; i += chunkSize) {
    chunks.push(bytes.subarray(i, Math.min(bytes.length, i + chunkSize)));
  }
  return makeReader(chunks);
}

export function makeClassList() {
  const classes = new Set();
  return {
    classes,
    add(name) {
      classes.add(name);
    },
    remove(name) {
      classes.delete(name);
    },
    toggle(name, force) {
      if (force === undefined) {
        if (classes.has(name)) {
          classes.delete(name);
          return false;
        }
        classes.add(name);
        return true;
      }
      if (force) classes.add(name);
      else classes.delete(name);
      return Boolean(force);
    },
    contains(name) {
      return classes.has(name);
    },
  };
}

export function makeCtx() {
  const calls = [];
  const ctx = {
    calls,
    fillStyle: "",
    strokeStyle: "",
    filter: "none",
    globalCompositeOperation: "source-over",
    lineWidth: 1,
    imageSmoothingEnabled: false,
    imageSmoothingQuality: "low",
    save(...args) {
      calls.push(["save", ...args]);
    },
    restore(...args) {
      calls.push(["restore", ...args]);
    },
    translate(...args) {
      calls.push(["translate", ...args]);
    },
    scale(...args) {
      calls.push(["scale", ...args]);
    },
    setTransform(...args) {
      calls.push(["setTransform", ...args]);
    },
    clearRect(...args) {
      calls.push(["clearRect", ...args]);
    },
    fillRect(...args) {
      calls.push(["fillRect", ...args]);
    },
    createImageData(width, height) {
      return { width, height, data: new Uint8ClampedArray(width * height * 4) };
    },
    putImageData(img, x, y) {
      this.lastImageData = img;
      calls.push(["putImageData", img.width, img.height, x, y]);
    },
    drawImage(...args) {
      calls.push(["drawImage", ...args]);
    },
    beginPath(...args) {
      calls.push(["beginPath", ...args]);
    },
    rect(...args) {
      calls.push(["rect", ...args]);
    },
    clip(...args) {
      calls.push(["clip", ...args]);
    },
    arc(...args) {
      calls.push(["arc", ...args]);
    },
    fill(...args) {
      calls.push(["fill", ...args]);
    },
    stroke(...args) {
      calls.push(["stroke", ...args]);
    },
    callsOf(name) {
      return calls.filter((c) => c[0] === name);
    },
  };
  return ctx;
}

export function makeCanvasElement(overrides = {}) {
  const ctx = makeCtx();
  const listeners = {};
  const classList = makeClassList();
  const canvas = {
    width: 0,
    height: 0,
    style: {},
    className: "",
    classList,
    listeners,
    ctx,
    captured: new Set(),
    released: new Set(),
    addEventListener(type, fn) {
      (listeners[type] ||= []).push(fn);
    },
    emit(type, event = {}) {
      for (const fn of listeners[type] || []) fn(event);
    },
    getContext(kind) {
      return kind === "2d" ? ctx : null;
    },
    getBoundingClientRect() {
      return { left: 0, top: 0, width: 538, height: 405 };
    },
    setPointerCapture(id) {
      this.captured.add(id);
    },
    releasePointerCapture(id) {
      this.released.add(id);
    },
    ...overrides,
  };
  return canvas;
}

export function makeElement(overrides = {}) {
  const listeners = {};
  const attributes = {};
  const classList = makeClassList();
  const styleProps = {};
  const el = {
    listeners,
    attributes,
    classList,
    className: "",
    title: "",
    textContent: "",
    style: {
      props: styleProps,
      setProperty(name, value) {
        styleProps[name] = value;
      },
      removeProperty(name) {
        delete styleProps[name];
      },
    },
    addEventListener(type, fn) {
      (listeners[type] ||= []).push(fn);
    },
    emit(type, event = {}) {
      for (const fn of listeners[type] || []) fn(event);
    },
    click() {
      this.emit("click", { preventDefault() {} });
    },
    setAttribute(name, value) {
      attributes[name] = String(value);
    },
    getAttribute(name) {
      return attributes[name];
    },
    ...overrides,
  };
  return el;
}

export function makePointerEvent({ id = 1, x, y, type = "touch", button = 0 } = {}) {
  return {
    pointerId: id,
    pointerType: type,
    button,
    clientX: x,
    clientY: y,
    prevented: false,
    preventDefault() {
      this.prevented = true;
    },
  };
}

// Builds a minimal synthetic GameMaker data.win accepted by
// page/js/assets/data-win.js. Only the fields the parser reads are populated.
export function buildDataWin({ sprites = [], pagePngs = [new Uint8Array([1, 2, 3])] } = {}) {
  const encoder = new TextEncoder();
  const nameOffsets = new Map();
  const stringChunks = [];
  let strgSize = 0;
  for (const sprite of sprites) {
    if (nameOffsets.has(sprite.name)) continue;
    const bytes = encoder.encode(sprite.name);
    nameOffsets.set(sprite.name, strgSize);
    stringChunks.push(bytes);
    stringChunks.push(new Uint8Array([0]));
    strgSize += bytes.length + 1;
  }

  const headerSize = 16;
  const strgHead = headerSize;
  const strgBase = strgHead + 8;
  const sprtHead = strgBase + strgSize;
  const sprtBase = sprtHead + 8;
  const sprtDataSize = 4 + sprites.length * 4 + sprites.length * 92;
  const tpagHead = sprtBase + sprtDataSize;
  const tpagBase = tpagHead + 8;
  const tpagDataSize = 4 + sprites.length * 4 + sprites.length * 22;
  const txtrHead = tpagBase + tpagDataSize;
  const txtrBase = txtrHead + 8;
  const pageCount = pagePngs.length;
  const entriesBase = txtrBase + 4 + pageCount * 4;
  const blobsStart = entriesBase + pageCount * 28;
  const blobOffsets = [];
  let totalSize = blobsStart;
  for (const png of pagePngs) {
    blobOffsets.push(totalSize);
    totalSize += png ? png.length : 0;
  }

  const buf = Buffer.alloc(totalSize);
  buf.write("FORM", 0, "ascii");
  buf.writeUInt32LE(totalSize, 4);
  buf.write("GEN8", 8, "ascii");
  buf.writeUInt32LE(0, 12);

  // STRG
  buf.write("STRG", strgHead, "ascii");
  buf.writeUInt32LE(strgSize, strgHead + 4);
  let strPos = strgBase;
  for (const chunk of stringChunks) {
    buf.set(chunk, strPos);
    strPos += chunk.length;
  }

  // SPRT
  buf.write("SPRT", sprtHead, "ascii");
  buf.writeUInt32LE(sprtDataSize, sprtHead + 4);
  buf.writeUInt32LE(sprites.length, sprtBase);
  const sprtStructs = sprtBase + 4 + sprites.length * 4;
  const tpagItems = tpagBase + 4 + sprites.length * 4;
  for (let i = 0; i < sprites.length; i++) {
    const s = sprites[i];
    const ptr = sprtStructs + i * 92;
    buf.writeUInt32LE(ptr, sprtBase + 4 + i * 4);
    const strAddr = strgBase + nameOffsets.get(s.name);
    const tpagItemAddr = tpagItems + i * 22;
    buf.writeUInt32LE(strAddr, ptr + 0);
    buf.writeUInt32LE(s.w ?? 16, ptr + 4);
    buf.writeUInt32LE(s.h ?? 16, ptr + 8);
    buf.writeUInt32LE(s.ox ?? 0, ptr + 48);
    buf.writeUInt32LE(s.oy ?? 0, ptr + 52);
    buf.writeUInt32LE(tpagItemAddr, ptr + 88);
  }

  // TPAG
  buf.write("TPAG", tpagHead, "ascii");
  buf.writeUInt32LE(tpagDataSize, tpagHead + 4);
  buf.writeUInt32LE(sprites.length, tpagBase);
  for (let i = 0; i < sprites.length; i++) {
    const s = sprites[i];
    const item = tpagItems + i * 22;
    buf.writeUInt32LE(item, tpagBase + 4 + i * 4);
    const sw = s.sw ?? s.w ?? 16;
    const sh = s.sh ?? s.h ?? 16;
    buf.writeUInt16LE(s.sx ?? 0, item + 0);
    buf.writeUInt16LE(s.sy ?? 0, item + 2);
    buf.writeUInt16LE(sw, item + 4);
    buf.writeUInt16LE(sh, item + 6);
    buf.writeUInt16LE(s.tx ?? 0, item + 8);
    buf.writeUInt16LE(s.ty ?? 0, item + 10);
    buf.writeUInt16LE(s.tw ?? sw, item + 12);
    buf.writeUInt16LE(s.th ?? sh, item + 14);
    buf.writeUInt16LE(s.page ?? 0, item + 20);
  }

  // TXTR
  buf.write("TXTR", txtrHead, "ascii");
  buf.writeUInt32LE(totalSize - txtrBase, txtrHead + 4);
  buf.writeUInt32LE(pageCount, txtrBase);
  for (let i = 0; i < pageCount; i++) {
    const entry = entriesBase + i * 28;
    buf.writeUInt32LE(entry, txtrBase + 4 + i * 4);
    const png = pagePngs[i];
    buf.writeUInt32LE(png ? png.length : 0, entry + 8);
    buf.writeUInt32LE(4096, entry + 12);
    buf.writeUInt32LE(4096, entry + 16);
    buf.writeUInt32LE(blobOffsets[i], entry + 24);
    if (png) buf.set(png, blobOffsets[i]);
  }

  return new Uint8Array(buf.buffer, buf.byteOffset, buf.length);
}

export function buildRawDataWin(chunks) {
  let size = 16;
  for (const chunk of chunks) size += 8 + chunk.data.length;
  const buf = Buffer.alloc(size);
  buf.write("FORM", 0, "ascii");
  buf.writeUInt32LE(size, 4);
  buf.write("GEN8", 8, "ascii");
  buf.writeUInt32LE(0, 12);
  let pos = 16;
  for (const chunk of chunks) {
    buf.write(chunk.name, pos, "ascii");
    buf.writeUInt32LE(chunk.data.length, pos + 4);
    buf.set(chunk.data, pos + 8);
    pos += 8 + chunk.data.length;
  }
  return new Uint8Array(buf.buffer, buf.byteOffset, buf.length);
}
