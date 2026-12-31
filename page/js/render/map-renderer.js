import { GRID, MAP_EDGE_ALPHA, MAP_EDGE_FEATHER, STYLE } from "../config.js";
import { drawPaintedMap } from "./painted-layer.js";
import { drawMarkers } from "./marker-layer.js";
import { SoftMaskCache } from "./soft-mask.js";

// Owns the visible canvas: DPR-aware sizing, frame transform and layer
// dispatch. Rendering is stateless with respect to app state; the caller
// passes a complete scene snapshot.
export class MapRenderer {
  constructor(canvas, gridLayer, maskBuilder) {
    this.canvas = canvas;
    this.ctx = canvas.getContext("2d");
    this.gridLayer = gridLayer;
    this.viewW = 538;
    this.viewH = 405;
    this.dpr = 1;
    this.masks = new SoftMaskCache(maskBuilder);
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

    const offsetX = style === STYLE.PAINTED ? 0 : GRID.originX;
    const offsetY = style === STYLE.PAINTED ? 0 : GRID.originY;
    const maskCanvas = this.masks.get(mask, cols, {
      width: worldW,
      height: worldH,
      offsetX,
      offsetY,
      feather: MAP_EDGE_FEATHER,
      edgeAlpha: MAP_EDGE_ALPHA,
    });
    ctx.save();
    ctx.globalCompositeOperation = "destination-in";
    ctx.imageSmoothingEnabled = true;
    ctx.imageSmoothingQuality = "high";
    ctx.drawImage(maskCanvas, 0, 0, worldW, worldH);
    ctx.restore();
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
