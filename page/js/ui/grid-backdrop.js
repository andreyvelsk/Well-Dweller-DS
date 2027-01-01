import { GRID_BACKDROP } from "../config.js";

// Faint tiled background grid behind the map. Uses the runtime-extracted
// s_map_grid sprite as a repeating CSS background aligned in canonical map
// coordinates, so it pans and zooms together with the map (like the game's
// own map backdrop).
export class GridBackdrop {
  constructor(el) {
    this.el = el;
    this.ready = false;
  }

  setSprite(source) {
    this.ready = false;
    if (!this.el || !this.el.style) return;
    if (!source || typeof source.toDataURL !== "function") return;
    let url = "";
    try {
      url = source.toDataURL("image/png");
    } catch (_) {
      url = "";
    }
    if (!url) return;
    this.el.style.backgroundImage = 'url("' + url + '")';
    this.el.style.opacity = String(GRID_BACKDROP.opacity);
    this.ready = true;
  }

  update({ camera, viewW, viewH, zoom }) {
    if (!this.ready || !this.el || !this.el.style) return;
    const tile = GRID_BACKDROP.tile * zoom;
    if (!(tile > 0) || !(viewW > 0) || !(viewH > 0)) return;
    const x = viewW / 2 - camera.x * zoom;
    const y = viewH / 2 - camera.y * zoom;
    this.el.style.backgroundSize =
      tile.toFixed(2) + "px " + tile.toFixed(2) + "px";
    this.el.style.backgroundPosition =
      x.toFixed(2) + "px " + y.toFixed(2) + "px";
  }
}
