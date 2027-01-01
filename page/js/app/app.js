import {
  DEFAULT_ZOOM,
  GRID,
  MARKER_SCALE,
  MAX_ZOOM,
  MIN_ZOOM,
  PAINTED,
  STYLE,
  TRAVEL_SPRITE,
} from "../config.js";
import { clamp } from "../core/math.js";
import { Camera } from "../domain/camera.js";
import {
  computeMapBBox,
  validateMapMessage,
} from "../domain/map-model.js";
import { getPlayerWorld } from "../domain/player.js";
import { extractMarkerItems, markerSpriteName } from "../domain/markers.js";
import {
  formatTravelCommand,
  hitTestTravelMarker,
  travelErrorMessage,
} from "../domain/travel.js";
import {
  loadStylePreference,
  normalizeStyle,
  saveStylePreference,
} from "../domain/style.js";
import { parseProtocolLine } from "../protocol/messages.js";
import { loadGameArtwork } from "../assets/artwork-loader.js";
import { GridLayer } from "../render/grid-layer.js";
import { MapRenderer } from "../render/map-renderer.js";
import { MapGestures } from "../input/map-gestures.js";
import { EmptyOverlay } from "../ui/empty-overlay.js";
import { GridBackdrop } from "../ui/grid-backdrop.js";
import { MapToolbar } from "../ui/toolbar.js";
import { PlayerMarkerOverlay } from "../ui/player-marker.js";
import { Toast } from "../ui/toast.js";
import { TravelIndicator } from "../ui/travel-indicator.js";
import { snapOverlay } from "../ui/snap-overlay.js";

// Composition root and controller: owns app state, wires the protocol
// messages to the domain/render/ui layers and drives the render loop.
export class App {
  constructor(doc = document) {
    this.doc = doc;
    const byId = (id) => doc.getElementById(id);

    this.style = loadStylePreference();
    this.camera = new Camera(DEFAULT_ZOOM[this.style]);

    this.gridLayer = new GridLayer();
    this.gridBackdrop = new GridBackdrop(byId("gridBackdrop"));
    this.renderer = new MapRenderer(byId("map"), this.gridLayer);
    this.emptyOverlay = new EmptyOverlay(
      byId("empty"), byId("emptyTitle"), byId("emptySub")
    );
    this.playerMarker = new PlayerMarkerOverlay(byId("playerMarker"));
    this.travelIndicator = new TravelIndicator(byId("travelIndicator"));
    this.toast = new Toast(byId("toast"));
    this.toolbar = new MapToolbar({
      styleBtn: byId("styleBtn"),
      followBtn: byId("followBtn"),
      onToggleStyle: () => this.toggleStyle(),
      onFollow: () => this.centerAndFollow(),
    });
    this.gestures = new MapGestures(byId("map"), {
      camera: this.camera,
      getStyle: () => this.style,
      getViewport: () => ({ width: this.renderer.viewW, height: this.renderer.viewH }),
      getPlayerWorld: () => getPlayerWorld(this.state),
      getSmoothPlayer: () => this.smoothPlayer,
      setSmoothPlayer: (p) => { this.smoothPlayer = p; },
      clampCamera: () => this.clampCamera(),
      disableFollow: () => this.disableFollow(),
      requestRender: () => this.requestRender(),
      hitTravel: (p) => this.hitTravel(p),
      onTravelHoldStart: (hit) => this.handleTravelHoldStart(hit),
      onTravelHoldCancel: () => this.travelIndicator.cancel(),
      onTravelHoldComplete: (hit) => this.handleTravelHoldComplete(hit),
      onTravelHoldRelease: () => this.travelIndicator.cancel(),
    });

    this.mapMask = null;
    this.mapBBox = null;
    this.cols = GRID.cols;
    this.mapLen = GRID.mapLen;
    this.markerItems = [];
    this.markerItemsJson = "";
    this.state = null;
    this.backendInfo = null;
    this.backendInfoJson = "";
    this.backendInfoAt = 0;
    this.artwork = null;
    this.assetsReady = false;
    this.assetsError = null;
    this.initialCentered = false;
    this.playerTarget = null;
    this.smoothPlayer = null;
    this.animFrame = null;
    this.lastAnimTs = 0;
    this.renderQueued = false;
  }

  start() {
    this.toolbar.setStyle(this.style);
    this.toolbar.setFollow(this.camera.follow);
    this.updateEmpty();
    this.loadArtwork();
    window.setInterval(() => this.updateEmpty(), 1000);
    window.addEventListener("resize", () => this.requestRender());
    if (window.visualViewport) {
      window.visualViewport.addEventListener("resize", () => this.requestRender());
    }
    this.renderer.resize();
    this.requestRender();
  }

  loadArtwork() {
    loadGameArtwork().then((artwork) => {
      this.artwork = artwork;
      this.assetsReady = true;
      this.assetsError = null;
      this.gridLayer.setSprite(artwork.gridSprite);
      this.gridBackdrop.setSprite(artwork.backgroundGrid);
      this.playerMarker.setArtwork(artwork.playerIcon, artwork.playerRing);
      this.travelIndicator.setSprite(
        artwork.markerImages && artwork.markerImages[TRAVEL_SPRITE]
      );
      this.requestRender();
      this.updateEmpty();
    }).catch((err) => {
      this.assetsError = err && err.message ? err.message : "could not read game artwork";
      this.assetsReady = false;
      this.requestRender();
      this.updateEmpty();
    });
  }

  worldSize() {
    if (this.artwork) return { width: this.artwork.width, height: this.artwork.height };
    return { width: GRID.spriteW, height: GRID.spriteH };
  }

  styleReady() {
    if (!this.assetsReady || !this.artwork) return false;
    return this.style !== STYLE.PAINTED ||
      this.artwork.paintedPages.length === PAINTED.pages.length;
  }

  clampCamera() {
    const world = this.worldSize();
    this.camera.clampTo(world.width, world.height, this.renderer.viewW, this.renderer.viewH);
  }

  updateEmpty() {
    this.emptyOverlay.update({
      hasMap: Boolean(this.mapMask),
      styleReady: this.styleReady(),
      assetsError: this.assetsError,
      backendInfo: this.backendInfo,
      backendInfoAt: this.backendInfoAt,
      now: Date.now(),
    });
  }

  updatePlayerOverlay() {
    if (!this.mapMask || !this.styleReady()) {
      this.playerMarker.hide();
      return;
    }
    let world = null;
    if (this.camera.follow && this.smoothPlayer) {
      world = this.smoothPlayer;
    } else {
      const player = getPlayerWorld(this.state);
      if (player) world = player;
    }
    if (!world) {
      this.playerMarker.hide();
      return;
    }
    const sp = this.camera.worldToScreen(
      world.x, world.y, this.renderer.viewW, this.renderer.viewH
    );
    this.playerMarker.show(sp);
  }

  requestRender() {
    if (this.renderQueued) return;
    this.renderQueued = true;
    const raf = window.requestAnimationFrame || ((fn) => setTimeout(fn, 16));
    raf(() => this.renderFrame());
  }

  renderFrame() {
    this.renderQueued = false;
    const world = this.worldSize();
    const styleReady = this.styleReady();
    this.gridBackdrop.update({
      camera: this.camera,
      viewW: this.renderer.viewW,
      viewH: this.renderer.viewH,
      zoom: this.camera.zoom,
    });
    this.renderer.render({
      style: this.style,
      camera: this.camera,
      worldW: world.width,
      worldH: world.height,
      mask: this.mapMask,
      cols: this.cols,
      artwork: this.artwork,
      styleReady,
      markers: this.markerItems,
    });
    this.updateEmpty();
    this.updatePlayerOverlay();
  }

  stepFollowAnim(ts) {
    this.animFrame = null;
    if (!this.camera.follow || !this.playerTarget) return;
    if (!this.smoothPlayer) {
      this.smoothPlayer = { x: this.playerTarget.x, y: this.playerTarget.y };
    }
    if (!this.lastAnimTs) this.lastAnimTs = ts;
    const dt = Math.min(0.05, Math.max(0.001, (ts - this.lastAnimTs) / 1000));
    this.lastAnimTs = ts;
    const dx = this.playerTarget.x - this.smoothPlayer.x;
    const dy = this.playerTarget.y - this.smoothPlayer.y;
    if (Math.abs(dx) > 0.05 || Math.abs(dy) > 0.05) {
      const k = 1 - Math.exp(-dt / 0.12);
      this.smoothPlayer.x += dx * k;
      this.smoothPlayer.y += dy * k;
      this.camera.x = this.smoothPlayer.x;
      this.camera.y = this.smoothPlayer.y;
      this.clampCamera();
      this.requestRender();
      this.animFrame = requestAnimationFrame((t) => this.stepFollowAnim(t));
    } else {
      this.smoothPlayer.x = this.playerTarget.x;
      this.smoothPlayer.y = this.playerTarget.y;
      this.camera.x = this.smoothPlayer.x;
      this.camera.y = this.smoothPlayer.y;
      this.clampCamera();
      this.requestRender();
    }
  }

  startFollowAnim() {
    if (this.animFrame != null) return;
    this.lastAnimTs = 0;
    this.animFrame = requestAnimationFrame((t) => this.stepFollowAnim(t));
  }

  centerAndFollow() {
    this.camera.follow = true;
    const p = getPlayerWorld(this.state);
    if (p) {
      this.playerTarget = { x: p.x, y: p.y };
      this.smoothPlayer = { x: p.x, y: p.y };
      this.camera.x = p.x;
      this.camera.y = p.y;
    } else if (this.mapBBox) {
      this.camera.x = (this.mapBBox.x0 + this.mapBBox.x1) / 2;
      this.camera.y = (this.mapBBox.y0 + this.mapBBox.y1) / 2;
    } else {
      const world = this.worldSize();
      this.camera.x = world.width / 2;
      this.camera.y = world.height / 2;
    }
    this.initialCentered = true;
    this.clampCamera();
    snapOverlay();
    this.toolbar.setFollow(this.camera.follow);
    this.requestRender();
  }

  disableFollow() {
    this.camera.follow = false;
    this.smoothPlayer = null;
    this.toolbar.setFollow(false);
  }

  toggleStyle() {
    this.setStyle(this.style === STYLE.GRID ? STYLE.PAINTED : STYLE.GRID);
  }

  setStyle(next) {
    const style = normalizeStyle(next);
    if (style === this.style) return;
    this.gestures.cancelTravelHold();
    this.style = style;
    saveStylePreference(style);
    // Preserve the canonical viewport focus. Until the user manually pans
    // or zooms, adopt the new mode's initial scale.
    if (!this.camera.touched) {
      this.camera.zoom = DEFAULT_ZOOM[style];
    } else {
      this.camera.zoom = clamp(this.camera.zoom, MIN_ZOOM[style], MAX_ZOOM[style]);
    }
    this.clampCamera();
    this.toolbar.setStyle(style);
    snapOverlay();
    this.requestRender();
  }

  maybeInitialCenter(forceBox) {
    if (this.camera.touched || this.camera.follow) return false;
    const p = getPlayerWorld(this.state);
    if (p && (!this.initialCentered || forceBox)) {
      this.camera.x = p.x;
      this.camera.y = p.y;
      this.initialCentered = true;
      this.clampCamera();
      return true;
    }
    if (!this.initialCentered && this.mapBBox) {
      this.camera.x = (this.mapBBox.x0 + this.mapBBox.x1) / 2;
      this.camera.y = (this.mapBBox.y0 + this.mapBBox.y1) / 2;
      this.clampCamera();
      return true;
    }
    return false;
  }

  hitTravel(p) {
    if (!p) return null;
    return hitTestTravelMarker({
      markers: this.markerItems,
      markerMeta: this.artwork && this.artwork.markerMeta,
      style: this.style,
      camera: this.camera,
      viewW: this.renderer.viewW,
      viewH: this.renderer.viewH,
      zoom: this.camera.zoom,
      x: p.x,
      y: p.y,
    });
  }

  canSendTravel() {
    if (typeof window === "undefined" || !window.droiddeck) return false;
    if (typeof window.droiddeck.send !== "function") return false;
    const info = window.droiddeck.info;
    if (info && info.commands === false) return false;
    const caps = this.backendInfo && this.backendInfo.capabilities;
    if (caps && caps.commands === false) return false;
    return true;
  }

  travelIndicatorMetrics(marker) {
    const name = markerSpriteName(marker, this.style);
    const meta = name && this.artwork && this.artwork.markerMeta &&
      this.artwork.markerMeta[name];
    if (!meta || !(meta.w > 0) || !(meta.h > 0)) return {};
    const k = MARKER_SCALE * this.camera.zoom;
    const ox = typeof meta.ox === "number" ? meta.ox : meta.w / 2;
    const oy = typeof meta.oy === "number" ? meta.oy : meta.h / 2;
    return {
      width: meta.w * k,
      height: meta.h * k,
      originX: ox / meta.w,
      originY: oy / meta.h,
    };
  }

  handleTravelHoldStart(hit) {
    if (this.camera.follow) this.disableFollow();
    this.travelIndicator.start(hit.anchor, this.travelIndicatorMetrics(hit.marker));
  }

  handleTravelHoldComplete(hit) {
    const command = formatTravelCommand(hit.marker);
    if (!command || !this.canSendTravel()) {
      this.travelIndicator.cancel();
      this.toast.show("Fast travel unavailable.");
      return;
    }
    let sent;
    try {
      sent = window.droiddeck.send(command);
    } catch (_) {
      sent = false;
    }
    if (sent === false) {
      this.travelIndicator.cancel();
      this.toast.show("Fast travel unavailable.");
      return;
    }
    this.travelIndicator.complete();
    if (typeof window.droiddeck.haptic === "function") {
      try {
        window.droiddeck.haptic(15);
      } catch (_) {}
    }
  }

  handleTravelResult(msg) {
    this.travelIndicator.cancel();
    if (msg.ok === true) return;
    this.toast.show(travelErrorMessage(msg.error));
  }

  handleLine(line) {
    const obj = parseProtocolLine(line);
    if (!obj) return;
    if (obj.type === "hello") this.handleHello(obj);
    else if (obj.type === "state") this.handleState(obj);
    else if (obj.type === "map") this.handleMap(obj.map);
    else if (obj.type === "markers") this.handleMarkers(obj);
    else if (obj.type === "travel_result") this.handleTravelResult(obj);
  }

  handleHello(info) {
    const json = JSON.stringify(info);
    if (json !== this.backendInfoJson) {
      this.backendInfoJson = json;
      this.backendInfoAt = Date.now();
    }
    this.backendInfo = info;
    this.updateEmpty();
  }

  handleMap(m) {
    const parsed = validateMapMessage(m, this.mapLen);
    if (!parsed) return;
    const mask = parsed.mask;
    if (parsed.cols !== null) this.cols = parsed.cols;
    this.mapLen = parsed.len;
    if (mask === this.mapMask) return;
    this.mapMask = mask;
    this.mapBBox = computeMapBBox(mask, this.cols);
    this.maybeInitialCenter(true);
    this.requestRender();
  }

  handleMarkers(msg) {
    const list = extractMarkerItems(msg);
    const json = JSON.stringify(list);
    if (json === this.markerItemsJson) return;
    this.markerItemsJson = json;
    this.markerItems = list;
    this.requestRender();
  }

  handleState(st) {
    this.state = st;
    const p = getPlayerWorld(st);
    if (p) {
      if (!this.playerTarget) {
        this.playerTarget = { x: p.x, y: p.y };
      } else {
        this.playerTarget.x = p.x;
        this.playerTarget.y = p.y;
      }
      if (!this.smoothPlayer) this.smoothPlayer = { x: p.x, y: p.y };
      if (this.camera.follow) {
        this.startFollowAnim();
        return;
      }
      if (this.maybeInitialCenter()) {
        this.smoothPlayer = { x: p.x, y: p.y };
        snapOverlay();
        this.requestRender();
        return;
      }
    }
    this.updatePlayerOverlay();
  }
}
