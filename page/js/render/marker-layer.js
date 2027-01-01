import { GRID, MARKER_SCALE } from "../config.js";
import { markerSpriteName, markerStylePos } from "../domain/markers.js";

// Draws live map markers from `markers` snapshots. Grid style uses x/y +
// sprite; painted style uses x_zoom/y_zoom + sprite_zoom. Unknown sprite names
// fall back to a simple dot.
export function drawMarkers(ctx, {
  markers, markerImages, markerMeta, style, camera, viewW, viewH, zoom,
}) {
  if (!markers || !markers.length) return;
  ctx.save();
  for (let i = 0; i < markers.length; i++) {
    const m = markers[i];
    if (!m) continue;
    const pos = markerStylePos(m, style);
    if (!pos) continue;
    const sp = camera.worldToScreen(pos.x * GRID.cellW, pos.y * GRID.cellH, viewW, viewH);
    if (sp.x < -80 || sp.y < -80 || sp.x > viewW + 80 || sp.y > viewH + 80) continue;

    const name = markerSpriteName(m, style);
    const img = name && markerImages[name];
    const meta = name && markerMeta[name];
    if (img && meta) {
      const k = MARKER_SCALE * zoom;
      ctx.drawImage(
        img,
        sp.x - meta.ox * k,
        sp.y - meta.oy * k,
        meta.w * k,
        meta.h * k
      );
    } else {
      const r = Math.max(2.5, Math.min(7, 4 * zoom));
      ctx.beginPath();
      ctx.arc(sp.x, sp.y, r, 0, Math.PI * 2);
      ctx.fillStyle = "rgba(255, 191, 71, 0.9)";
      ctx.fill();
      ctx.lineWidth = 1;
      ctx.strokeStyle = "rgba(24, 16, 2, 0.85)";
      ctx.stroke();
    }
  }
  ctx.restore();
}
