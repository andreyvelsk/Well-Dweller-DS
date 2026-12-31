import { GRID, PAINTED } from "../config.js";
import { clamp } from "../core/math.js";
import { isDrawnCell } from "../domain/map-model.js";

// Painted map style: three horizontal pages (s_map_zoom*, 3440x3520 each)
// placed side by side and clipped to the union of visible mask '2' cells.
// Page seams cut some cells, so all pages are drawn under one clip rather
// than cropping per-cell from a single page.
export function drawPaintedMap(ctx, {
  mask, cols, paintedPages, camera, viewW, viewH, zoom,
}) {
  if (!mask || !paintedPages || paintedPages.length !== PAINTED.pages.length) return;

  const halfW = viewW / (2 * zoom);
  const halfH = viewH / (2 * zoom);
  const c0 = clamp(Math.floor((camera.x - halfW) / GRID.cellW) - 1, 0, cols - 1);
  const c1 = clamp(Math.ceil((camera.x + halfW) / GRID.cellW) + 1, 0, cols - 1);
  const r0 = clamp(Math.floor((camera.y - halfH) / GRID.cellH) - 1, 0, 63);
  const r1 = clamp(Math.ceil((camera.y + halfH) / GRID.cellH) + 1, 0, 63);
  const pageW = PAINTED.pageW / PAINTED.scale;
  const pageH = PAINTED.pageH / PAINTED.scale;

  ctx.save();
  ctx.beginPath();
  for (let r = r0; r <= r1; r++) {
    const rowBase = r * cols;
    for (let c = c0; c <= c1; c++) {
      const i = rowBase + c;
      if (i >= mask.length || !isDrawnCell(mask, i)) continue;
      ctx.rect(c * GRID.cellW, r * GRID.cellH, GRID.cellW, GRID.cellH);
    }
  }
  ctx.clip();
  ctx.imageSmoothingEnabled = true;
  ctx.imageSmoothingQuality = "high";
  for (let p = 0; p < paintedPages.length; p++) {
    const pg = paintedPages[p];
    const px = pg.x / PAINTED.scale;
    if (px >= camera.x + halfW || px + pageW <= camera.x - halfW) continue;
    ctx.drawImage(pg.img, px, 0, pageW, pageH);
  }
  ctx.restore();
}
