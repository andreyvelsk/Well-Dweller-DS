import { TRAVEL_HOLD_MS, TRAVEL_HOLD_SCALE } from "../config.js";

function positiveOr(value, fallback) {
  return typeof value === "number" && isFinite(value) && value > 0 ? value : fallback;
}

// Progress outline shown around a save-tent marker while it is held. The
// outline follows the tent sprite's polygon edge and the whole overlay
// (sprite + outline) is scaled up so it stays visible around the finger.
// The progress animation is pure CSS (duration from config), so no per-frame
// JS is needed.
export class TravelIndicator {
  constructor(el) {
    this.el = el;
    const find = (sel) => (
      el && typeof el.querySelector === "function" ? el.querySelector(sel) : null
    );
    this.body = find(".travel-body");
    this.sprite = find(".travel-sprite");
  }

  // Uses the runtime-extracted save-tent sprite as the overlay icon.
  setSprite(source) {
    if (!this.sprite || !this.sprite.style) return;
    let url = "";
    if (typeof source === "string") {
      url = source;
    } else if (source && typeof source.toDataURL === "function") {
      try {
        url = source.toDataURL("image/png");
      } catch (_) {
        url = "";
      }
    }
    if (!url) return;
    this.sprite.style.backgroundImage = 'url("' + url + '")';
  }

  start(anchor, metrics = {}) {
    if (!this.el) return;
    this.el.style.transform =
      "translate(" + anchor.x.toFixed(2) + "px," + anchor.y.toFixed(2) + "px)";
    if (this.el.style.setProperty) {
      this.el.style.setProperty("--travel-ms", TRAVEL_HOLD_MS + "ms");
      this.el.style.setProperty("--travel-scale", String(TRAVEL_HOLD_SCALE));
    }
    if (this.body && this.body.style) {
      const width = positiveOr(metrics.width, 48);
      const height = positiveOr(metrics.height, 48);
      const originX = typeof metrics.originX === "number" && isFinite(metrics.originX)
        ? metrics.originX : 0.5;
      const originY = typeof metrics.originY === "number" && isFinite(metrics.originY)
        ? metrics.originY : 0.5;
      this.body.style.width = width.toFixed(2) + "px";
      this.body.style.height = height.toFixed(2) + "px";
      this.body.style.marginLeft = (-width * originX).toFixed(2) + "px";
      this.body.style.marginTop = (-height * originY).toFixed(2) + "px";
      this.body.style.transformOrigin =
        (originX * 100).toFixed(2) + "% " + (originY * 100).toFixed(2) + "%";
    }
    // Restart the CSS ring animation even if a new hold starts right after
    // a cancelled one in the same frame.
    this.el.className = "";
    void this.el.offsetWidth;
    this.el.className = "visible charging";
  }

  complete() {
    if (!this.el) return;
    this.el.className = "visible done";
  }

  cancel() {
    if (!this.el) return;
    this.el.className = "";
  }
}
