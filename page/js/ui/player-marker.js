// DOM overlay for the player marker (icon + spinning ring are runtime
// extracted canvases turned into CSS data URLs).
export class PlayerMarkerOverlay {
  constructor(el) {
    this.el = el;
  }

  setArtwork(icon, ring) {
    this.el.style.setProperty("--player-icon", "url(\"" + icon.toDataURL("image/png") + "\")");
    this.el.style.setProperty("--player-ring", "url(\"" + ring.toDataURL("image/png") + "\")");
  }

  show(screenPos) {
    this.el.style.transform =
      "translate(" + screenPos.x.toFixed(2) + "px," + screenPos.y.toFixed(2) + "px)";
    this.el.className = "visible";
  }

  hide() {
    this.el.className = "";
  }
}
