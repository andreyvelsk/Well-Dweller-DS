import { GRID } from "../config.js";
import { clamp } from "../core/math.js";

// Camera in canonical map coordinates (grid sprite pixels). Both map styles
// share it; the style only changes zoom limits and initial scale.
export class Camera {
  constructor(initialZoom) {
    this.x = GRID.spriteW / 2;
    this.y = GRID.spriteH / 2;
    this.zoom = initialZoom;
    this.follow = false;
    this.touched = false;
  }

  clampTo(worldW, worldH, viewW, viewH) {
    const halfW = viewW / (2 * this.zoom);
    const halfH = viewH / (2 * this.zoom);
    const marginX = GRID.cellW;
    const marginY = GRID.cellH;
    const minX = Math.min(worldW / 2, halfW - marginX);
    const maxX = Math.max(worldW / 2, worldW - halfW + marginX);
    const minY = Math.min(worldH / 2, halfH - marginY);
    const maxY = Math.max(worldH / 2, worldH - halfH + marginY);
    this.x = clamp(this.x, minX, maxX);
    this.y = clamp(this.y, minY, maxY);
  }

  worldToScreen(wx, wy, viewW, viewH) {
    return {
      x: viewW / 2 + (wx - this.x) * this.zoom,
      y: viewH / 2 + (wy - this.y) * this.zoom,
    };
  }

  screenToWorld(sx, sy, viewW, viewH) {
    return {
      x: this.x + (sx - viewW / 2) / this.zoom,
      y: this.y + (sy - viewH / 2) / this.zoom,
    };
  }
}
