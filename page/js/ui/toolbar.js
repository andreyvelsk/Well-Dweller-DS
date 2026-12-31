import { STYLE } from "../config.js";

// Map toolbar: style switch and center/follow buttons.
export class MapToolbar {
  constructor({ styleBtn, followBtn, onToggleStyle, onFollow }) {
    this.styleBtn = styleBtn;
    this.followBtn = followBtn;
    styleBtn.addEventListener("click", onToggleStyle);
    followBtn.addEventListener("click", onFollow);
  }

  setStyle(style) {
    const el = this.styleBtn;
    el.setAttribute("data-style", style);
    const current = style === STYLE.PAINTED ? "Painted" : "Cell";
    const next = style === STYLE.PAINTED ? "Cell" : "Painted";
    el.title = "Map mode: " + current + " (switch to " + next + ")";
    el.setAttribute("aria-label", "Switch map mode, current " + current);
  }

  setFollow(follow) {
    const el = this.followBtn;
    el.classList.toggle("active", follow);
    el.setAttribute("aria-pressed", follow ? "true" : "false");
    const label = follow
      ? "Following player (drag map to stop)"
      : "Center and follow player";
    el.title = label;
    el.setAttribute("aria-label", label);
  }
}
