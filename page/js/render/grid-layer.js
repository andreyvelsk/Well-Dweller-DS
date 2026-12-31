import { GRID } from "../config.js";
import { isDrawnCell } from "../domain/map-model.js";

// Grid (cell) map style: an offscreen canvas the size of s_map_small with
// only mask '2' cells copied from the game sprite.
export class GridLayer {
  constructor() {
    this.canvas = document.createElement("canvas");
    this.ctx = this.canvas.getContext("2d");
    this.sprite = null;
    this.dirty = false;
  }

  setSprite(sprite) {
    this.sprite = sprite;
    this.canvas.width = sprite.width;
    this.canvas.height = sprite.height;
    this.ctx = this.canvas.getContext("2d");
    this.dirty = true;
  }

  markDirty() {
    this.dirty = true;
  }

  rebuild(mask, cols) {
    this.dirty = false;
    if (!mask || !this.sprite) return;
    const sprite = this.sprite;
    const W = sprite.width;
    const H = sprite.height;
    const ctx = this.ctx;
    ctx.clearRect(0, 0, W, H);
    for (let r = 0; r * cols < mask.length; r++) {
      const sy = GRID.originY + r * GRID.cellH;
      if (sy >= H) break;
      const h = Math.min(GRID.cellH, H - sy);
      for (let c = 0; c < cols; c++) {
        const i = r * cols + c;
        if (i >= mask.length) break;
        if (!isDrawnCell(mask, i)) continue;
        const sx = GRID.originX + c * GRID.cellW;
        if (sx >= W) break;
        const w = Math.min(GRID.cellW, W - sx);
        ctx.drawImage(sprite, sx, sy, w, h, sx, sy, w, h);
      }
    }
  }

  draw(ctx, { mask, cols, camera, viewW, viewH, zoom }) {
    if (!this.sprite) return;
    if (this.dirty) this.rebuild(mask, cols);
    const halfW = viewW / (2 * zoom);
    const halfH = viewH / (2 * zoom);
    const vx0 = Math.max(0, camera.x - halfW);
    const vy0 = Math.max(0, camera.y - halfH);
    const vx1 = Math.min(this.sprite.width, camera.x + halfW);
    const vy1 = Math.min(this.sprite.height, camera.y + halfH);
    if (vx1 <= vx0 || vy1 <= vy0) return;
    ctx.imageSmoothingEnabled = true;
    ctx.imageSmoothingQuality = "high";
    ctx.drawImage(
      this.canvas,
      vx0, vy0, vx1 - vx0, vy1 - vy0,
      vx0, vy0, vx1 - vx0, vy1 - vy0
    );
  }
}
