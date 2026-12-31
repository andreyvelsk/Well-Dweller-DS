import { GRID } from "../config.js";

// A map cell is drawn by the game only when map_full[row*cols + col] === '2';
// '1' is an outline/rim cell and '0' is hidden.
export function isDrawnCell(mask, index) {
  return mask.charCodeAt(index) === 50; // '2'
}

export function computeMapBBox(mask, cols, cellW = GRID.cellW, cellH = GRID.cellH) {
  let minC = cols;
  let maxC = -1;
  let minR = 9999;
  let maxR = -1;
  for (let i = 0; i < mask.length; i++) {
    if (!isDrawnCell(mask, i)) continue;
    const c = i % cols;
    const r = (i / cols) | 0;
    if (c < minC) minC = c;
    if (c > maxC) maxC = c;
    if (r < minR) minR = r;
    if (r > maxR) maxR = r;
  }
  if (maxC < 0) return null;
  return {
    x0: minC * cellW,
    y0: minR * cellH,
    x1: (maxC + 1) * cellW,
    y1: (maxR + 1) * cellH,
  };
}

// Validates a complete `map` snapshot. Returns null when the message does not
// match the expected mask length, otherwise { mask, cols, len }.
export function validateMapMessage(msg, fallbackLen) {
  if (!msg || typeof msg.mask !== "string") return null;
  const mask = msg.mask;
  const expectedLen = (typeof msg.len === "number" && msg.len > 0) ? msg.len : fallbackLen;
  if (mask.length !== expectedLen) return null;
  const cols = (typeof msg.cols === "number" && msg.cols > 0) ? msg.cols : null;
  return { mask, cols, len: mask.length };
}
