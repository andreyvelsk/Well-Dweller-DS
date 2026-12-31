import { STYLE } from "../config.js";
import { drawPaintedMap } from "./painted-layer.js";
import { drawMarkers } from "./marker-layer.js";

// Owns the visible canvas: DPR-aware sizing, frame transform and layer
// dispatch. Rendering is stateless with respect to app state; the caller
// passes a complete scene snapshot.
export class MapRenderer {
  constructor(canvas, gridLayer) {
    this.canvas = canvas;
    this.ctx = canvas.getContext("2d");
    this.gridLayer = gridLayer;
    this.viewW = 538;
    this.viewH = 405;
    this.dpr = 1;
  }

  resize() {
    this.viewW = window.innerWidth || document.documentElement.clientWidth || 538;
    this.viewH = window.innerHeight || document.documentElement.clientHeight || 405;
    this.dpr = Math.max(1, Math.min(3, window.devicePixelRatio || 1));
    const pw = Math.round(this.viewW * this.dpr);
    const ph = Math.round(this.viewH * this.dpr);
    if (this.canvas.width !== pw || this.canvas.height !== ph) {
      this.canvas.width = pw;
      this.canvas.height = ph;
    }
    this.canvas.style.width = this.viewW + "px";
    this.canvas.style.height = this.viewH + "px";
    this.ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
  }

  render(scene) {
    const {
      style, camera, worldW, worldH, mask, cols,
      artwork, styleReady, markers,
    } = scene;

    this.resize();
    const ctx = this.ctx;
    ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    ctx.clearRect(0, 0, this.viewW, this.viewH);
    camera.clampTo(worldW, worldH, this.viewW, this.viewH);

    if (!mask || !styleReady || !artwork) return;

    const zoom = camera.zoom;
    ctx.save();
    ctx.translate(this.viewW / 2, this.viewH / 2);
    ctx.scale(zoom, zoom);
    ctx.translate(-camera.x, -camera.y);
    if (style === STYLE.PAINTED) {
      drawPaintedMap(ctx, {
        mask,
        cols,
        paintedPages: artwork.paintedPages,
        camera,
        viewW: this.viewW,
        viewH: this.viewH,
        zoom,
      });
    } else {
      this.gridLayer.draw(ctx, {
        mask,
        cols,
        camera,
        viewW: this.viewW,
        viewH: this.viewH,
        zoom,
      });
    }
    ctx.restore();

    drawMarkers(ctx, {
      markers,
      markerImages: artwork.markerImages,
      markerMeta: artwork.markerMeta,
      style,
      camera,
      viewW: this.viewW,
      viewH: this.viewH,
      zoom,
    });
  }
}
