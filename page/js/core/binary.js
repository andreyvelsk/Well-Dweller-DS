export function readU32(bytes, offset) {
  return (bytes[offset] |
    (bytes[offset + 1] << 8) |
    (bytes[offset + 2] << 16) |
    (bytes[offset + 3] << 24)) >>> 0;
}

export function readU16(bytes, offset) {
  return bytes[offset] | (bytes[offset + 1] << 8);
}

export function readCString(bytes, start, end) {
  let e = start;
  while (e < end && bytes[e] !== 0) e++;
  let out = "";
  for (let i = start; i < e; i++) out += String.fromCharCode(bytes[i]);
  return out;
}
