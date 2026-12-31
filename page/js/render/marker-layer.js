import { GRID, MARKER_SCALE, STYLE } from "../config.js";

// Draws live map markers from `markers` snapshots. Grid style uses x/y +
// sprite; painted style uses x_zoom/y_zoom + sprite_zoom. Unknown sprite names
// fall back to a simple dot.
export function drawMarkers(ctx, {
  markers, markerImages, markerMeta, style, camera, viewW, viewH, zoom,
}) {
  if (!markers || !markers.length) return;
  const painted = style === STYLE.PAINTED;
  ctx.save();
  for (let i = 0; i < markers.length; i++) {
    const m = markers[i];
    if (!m) continue;
    const gx = painted
      ? (typeof m.x_zoom === "number" ? m.x_zoom : m.x)
      : (typeof m.x === "number" ? m.x : m.x_zoom);
    const gy = painted
      ? (typeof m.y_zoom === "number" ? m.y_zoom : m.y)
      : (typeof m.y === "number" ? m.y : m.y_zoom);
    if (typeof gx !== "number" || typeof gy !== "number" || !isFinite(gx) || !isFinite(gy)) {
      continue;
    }
    const sp = camera.worldToScreen(gx * GRID.cellW, gy * GRID.cellH, viewW, viewH);
    if (sp.x < -80 || sp.y < -80 || sp.x > viewW + 80 || sp.y > viewH + 80) continue;

    const name = painted
      ? (m.sprite_zoom || m.sprite)
      : (m.sprite || m.sprite_zoom);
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
