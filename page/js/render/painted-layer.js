import { PAINTED } from "../config.js";

// Painted map style: three horizontal pages (s_map_zoom*, 3440x3520 each)
// placed side by side in canonical space. MapRenderer applies the soft
// explored mask to the drawn pages, so neighbouring art fades in at the edge.
export function drawPaintedMap(ctx, {
  paintedPages, camera, viewW, viewH, zoom,
}) {
  if (!paintedPages || paintedPages.length !== PAINTED.pages.length) return;

  const halfW = viewW / (2 * zoom);
  const halfH = viewH / (2 * zoom);
  const pageW = PAINTED.pageW / PAINTED.scale;
  const pageH = PAINTED.pageH / PAINTED.scale;

  ctx.imageSmoothingEnabled = true;
  ctx.imageSmoothingQuality = "high";
  for (let p = 0; p < paintedPages.length; p++) {
    const pg = paintedPages[p];
    const px = pg.x / PAINTED.scale;
    if (px >= camera.x + halfW || px + pageW <= camera.x - halfW) continue;
    ctx.drawImage(pg.img, px, 0, pageW, pageH);
  }
}
