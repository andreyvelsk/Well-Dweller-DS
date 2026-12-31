import { GRID } from "../config.js";

// Grid (cell) map style: draws the visible part of the full s_map_small
// sprite. MapRenderer masks it with the soft explored mask; unexplored art
// just outside the edge fades in through the mask feather.
export class GridLayer {
  constructor() {
    this.sprite = null;
  }

  setSprite(sprite) {
    this.sprite = sprite;
  }

  draw(ctx, { camera, viewW, viewH, zoom }) {
    if (!this.sprite) return;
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
      this.sprite,
      vx0, vy0, vx1 - vx0, vy1 - vy0,
      vx0, vy0, vx1 - vx0, vy1 - vy0
    );
  }
}
