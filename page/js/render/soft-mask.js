import { GRID, MAP_EDGE_ALPHA, MAP_EDGE_FEATHER } from "../config.js";
import { isDrawnCell } from "../domain/map-model.js";

function cellRect(col, row, offsetX, offsetY) {
  return {
    x0: offsetX + col * GRID.cellW,
    y0: offsetY + row * GRID.cellH,
    x1: offsetX + (col + 1) * GRID.cellW,
    y1: offsetY + (row + 1) * GRID.cellH,
  };
}

// Builds the map's alpha mask in canonical world pixels. Explored ('2') cells
// are fully opaque. Just outside the explored boundary, neighbouring art fades
// linearly to transparent over a few pixels, like the in-game map's soft edge.
export function buildSoftMask(mask, cols, {
  width,
  height,
  offsetX = 0,
  offsetY = 0,
  feather = MAP_EDGE_FEATHER,
  edgeAlpha = MAP_EDGE_ALPHA,
}) {
  const w = Math.max(1, Math.round(width));
  const h = Math.max(1, Math.round(height));
  const canvas = document.createElement("canvas");
  canvas.width = w;
  canvas.height = h;
  const ctx = canvas.getContext("2d");
  const img = ctx.createImageData(w, h);
  const data = img.data;

  if (!mask || cols <= 0) {
    ctx.putImageData(img, 0, 0);
    return canvas;
  }

  const rows = Math.ceil(mask.length / cols);
  const drawn = (col, row) => col >= 0 && row >= 0 && col < cols && row < rows &&
    isDrawnCell(mask, row * cols + col);
  const paintCell = (col, row, alphaFn) => {
    const rect = cellRect(col, row, offsetX, offsetY);
    const x0 = Math.max(0, rect.x0);
    const y0 = Math.max(0, rect.y0);
    const x1 = Math.min(w, rect.x1);
    const y1 = Math.min(h, rect.y1);
    for (let y = y0; y < y1; y++) {
      for (let x = x0; x < x1; x++) {
        const a = alphaFn(x + 0.5, y + 0.5, rect);
        if (a <= 0) continue;
        const i = (y * w + x) * 4;
        data[i] = 255;
        data[i + 1] = 255;
        data[i + 2] = 255;
        if (a > data[i + 3]) data[i + 3] = a;
      }
    }
  };

  const rimCells = new Set();
  for (let row = 0; row < rows; row++) {
    for (let col = 0; col < cols; col++) {
      if (!drawn(col, row)) continue;
      paintCell(col, row, () => 255);
      for (let dr = -1; dr <= 1; dr++) {
        for (let dc = -1; dc <= 1; dc++) {
          if (!dc && !dr) continue;
          const c = col + dc;
          const r = row + dr;
          if (!drawn(c, r)) rimCells.add(c + "," + r);
        }
      }
    }
  }

  const maxA = Math.round(255 * edgeAlpha);
  for (const key of rimCells) {
    const [col, row] = key.split(",").map(Number);
    if (col < 0 || row < 0 || col >= cols || row >= rows) continue;
    const neighbors = [];
    for (let dr = -1; dr <= 1; dr++) {
      for (let dc = -1; dc <= 1; dc++) {
        if (drawn(col + dc, row + dr)) {
          neighbors.push(cellRect(col + dc, row + dr, offsetX, offsetY));
        }
      }
    }
    if (!neighbors.length) continue;
    paintCell(col, row, (x, y) => {
      let best = feather;
      for (let i = 0; i < neighbors.length; i++) {
        const n = neighbors[i];
        const dx = x < n.x0 ? n.x0 - x : (x > n.x1 ? x - n.x1 : 0);
        const dy = y < n.y0 ? n.y0 - y : (y > n.y1 ? y - n.y1 : 0);
        const d = Math.sqrt(dx * dx + dy * dy);
        if (d < best) best = d;
      }
      if (best >= feather) return 0;
      return Math.round(maxA * (1 - best / feather));
    });
  }

  ctx.putImageData(img, 0, 0);
  return canvas;
}

// Caches the last built mask canvas so map renders (pan/zoom/follow) reuse it
// and it is rebuilt only when the mask/style/world changes.
export class SoftMaskCache {
  constructor(builder = buildSoftMask) {
    this.builder = builder;
    this.key = "";
    this.canvas = null;
  }

  get(mask, cols, opts) {
    const key = [
      mask, cols, opts.width, opts.height,
      opts.offsetX, opts.offsetY, opts.feather, opts.edgeAlpha,
    ].join("|");
    if (key !== this.key) {
      this.canvas = this.builder(mask, cols, opts);
      this.key = key;
    }
    return this.canvas;
  }
}
