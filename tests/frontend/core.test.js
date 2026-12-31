import test from "node:test";
import assert from "node:assert/strict";

import { clamp, isFiniteNumber } from "../../page/js/core/math.js";
import { readU32, readU16, readCString } from "../../page/js/core/binary.js";
import { StreamCursor } from "../../page/js/core/stream-cursor.js";
import { parseProtocolLine } from "../../page/js/protocol/messages.js";
import { makeReader, chunkReader } from "./helpers.js";

test("math: clamp limits values and keeps in-range values", () => {
  assert.equal(clamp(-5, 0, 10), 0);
  assert.equal(clamp(0, 0, 10), 0);
  assert.equal(clamp(4, 0, 10), 4);
  assert.equal(clamp(10, 0, 10), 10);
  assert.equal(clamp(25, 0, 10), 10);
  assert.ok(Number.isNaN(clamp(NaN, 0, 10)));
});

test("math: isFiniteNumber accepts finite numbers only", () => {
  assert.equal(isFiniteNumber(0), true);
  assert.equal(isFiniteNumber(-12.5), true);
  assert.equal(isFiniteNumber(NaN), false);
  assert.equal(isFiniteNumber(Infinity), false);
  assert.equal(isFiniteNumber(-Infinity), false);
  assert.equal(isFiniteNumber("1"), false);
  assert.equal(isFiniteNumber(null), false);
  assert.equal(isFiniteNumber(undefined), false);
});

test("binary: reads little-endian integers and C strings", () => {
  const bytes = new Uint8Array([0x78, 0x56, 0x34, 0x12, 0xff, 0xff, 0xff, 0xff]);
  assert.equal(readU32(bytes, 0), 0x12345678);
  assert.equal(readU32(bytes, 4), 0xffffffff);
  assert.equal(readU16(bytes, 0), 0x5678);
  assert.equal(readU16(bytes, 2), 0x1234);

  const text = new Uint8Array([65, 66, 0, 67, 68]);
  assert.equal(readCString(text, 0, text.length), "AB");
  assert.equal(readCString(text, 1, text.length), "B");
  assert.equal(readCString(text, 2, text.length), "");
  assert.equal(readCString(text, 3, 4), "C");
  assert.equal(readCString(text, 0, 2), "AB");
  assert.equal(readCString(text, 0, 0), "");
});

test("StreamCursor: reads across chunk boundaries and tracks position", async () => {
  const source = makeReader([
    new Uint8Array([1, 2]),
    new Uint8Array([]),
    new Uint8Array([3, 4, 5]),
    new Uint8Array([6]),
  ]);
  const cursor = new StreamCursor(source.reader);
  assert.deepEqual(Array.from(await cursor.read(3)), [1, 2, 3]);
  assert.equal(cursor.pos, 3);
  assert.deepEqual(Array.from(await cursor.read(3)), [4, 5, 6]);
  assert.equal(cursor.pos, 6);
  await assert.rejects(() => cursor.read(1), /data\.win ended early/);
  assert.equal(cursor.done, true);
});

test("StreamCursor: skip consumes buffered and fresh chunks", async () => {
  const source = makeReader([
    new Uint8Array([0, 1, 2, 3]),
    new Uint8Array([4, 5, 6, 7]),
  ]);
  const cursor = new StreamCursor(source.reader);
  assert.deepEqual(Array.from(await cursor.read(2)), [0, 1]);
  await cursor.skip(3);
  assert.equal(cursor.pos, 5);
  assert.deepEqual(Array.from(await cursor.read(2)), [5, 6]);
  assert.equal(cursor.pos, 7);

  const shortSource = makeReader([new Uint8Array([9])]);
  const shortCursor = new StreamCursor(shortSource.reader);
  await shortCursor.skip(1);
  await assert.rejects(() => shortCursor.skip(1), /data\.win ended early/);
  assert.equal(shortCursor.pos, 1);
});

test("StreamCursor: collect sorts ranges, skips gaps and fills buffers", async () => {
  const data = new Uint8Array(80);
  for (let i = 0; i < data.length; i++) data[i] = i;
  const source = chunkReader(data, 6);
  const cursor = new StreamCursor(source.reader);
  await cursor.skip(4);

  const ranges = [
    { start: 50, end: 56, buf: null },
    { start: 8, end: 14, buf: null },
    { start: 30, end: 32, buf: null },
  ];
  await cursor.collect(ranges);

  assert.deepEqual(ranges.map((r) => r.start), [8, 30, 50]);
  assert.deepEqual(Array.from(ranges[0].buf), [8, 9, 10, 11, 12, 13]);
  assert.deepEqual(Array.from(ranges[1].buf), [30, 31]);
  assert.deepEqual(Array.from(ranges[2].buf), [50, 51, 52, 53, 54, 55]);
  assert.equal(cursor.pos, 56);
  assert.equal(source.cancelled, 0);
});

test("StreamCursor: collect handles empty ranges and existing buffers", async () => {
  const data = new Uint8Array([10, 11, 12, 13, 14, 15]);
  const source = makeReader([data]);
  const cursor = new StreamCursor(source.reader);
  const r = { start: 1, end: 4, buf: null };
  await cursor.collect([r]);
  assert.deepEqual(Array.from(r.buf), [11, 12, 13]);
  assert.equal(cursor.pos, 4);

  const empty = [];
  await cursor.collect(empty);
  assert.equal(cursor.pos, 4);

  const later = makeReader([data]);
  const c2 = new StreamCursor(later.reader);
  const existing = new Uint8Array([99, 99]);
  const r2 = { start: 0, end: 2, buf: existing };
  await c2.collect([r2]);
  assert.equal(r2.buf, existing);
  assert.deepEqual(Array.from(r2.buf), [10, 11]);
});

test("parseProtocolLine: decodes JSON object lines and rejects bad input", () => {
  assert.deepEqual(parseProtocolLine('{"type":"hello","ok":true}'), {
    type: "hello",
    ok: true,
  });
  assert.deepEqual(parseProtocolLine('  {"type":"map","map":{"mask":"012"}}  '), {
    type: "map",
    map: { mask: "012" },
  });
  assert.deepEqual(parseProtocolLine("[1,2]"), [1, 2]);
  assert.equal(parseProtocolLine(""), null);
  assert.equal(parseProtocolLine("not json"), null);
  assert.equal(parseProtocolLine("{bad"), null);
  assert.equal(parseProtocolLine("null"), null);
  assert.equal(parseProtocolLine("42"), null);
  assert.equal(parseProtocolLine('"text"'), null);
  assert.equal(parseProtocolLine("true"), null);
});
