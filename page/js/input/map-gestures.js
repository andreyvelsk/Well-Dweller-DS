import {
  MAX_ZOOM,
  MIN_ZOOM,
  TRAVEL_HOLD_MS,
  TRAVEL_MOVE_TOLERANCE,
} from "../config.js";
import { clamp } from "../core/math.js";

// Touch pan + pinch zoom (mouse drag pan works for desktop preview). The host
// owns camera clamping, follow state and render scheduling. Pressing a save
// tent marker starts a hold-to-travel gesture instead of panning; moving past
// TRAVEL_MOVE_TOLERANCE, releasing early or adding a second finger cancels it.
export class MapGestures {
  constructor(canvas, host) {
    this.canvas = canvas;
    this.host = host;
    this.pointers = new Map();
    this.gesture = null;
    this.holdTimer = null;
    this.setTimer = host.setTimer || ((fn, ms) => setTimeout(fn, ms));
    this.clearTimer = host.clearTimer || ((id) => clearTimeout(id));

    this.onPointerDown = (e) => this.handlePointerDown(e);
    this.onPointerMove = (e) => this.handlePointerMove(e);
    this.onPointerEnd = (e) => this.endPointer(e);

    canvas.addEventListener("pointerdown", this.onPointerDown);
    canvas.addEventListener("pointermove", this.onPointerMove);
    canvas.addEventListener("pointerup", this.onPointerEnd);
    canvas.addEventListener("pointercancel", this.onPointerEnd);
    canvas.addEventListener("lostpointercapture", this.onPointerEnd);
    canvas.addEventListener("contextmenu", (e) => e.preventDefault());
  }

  pointerPos(e) {
    const rect = this.canvas.getBoundingClientRect();
    return { x: e.clientX - rect.left, y: e.clientY - rect.top };
  }

  startPan(id, p) {
    const cam = this.host.camera;
    this.gesture = {
      type: "pan",
      id,
      startX: p.x,
      startY: p.y,
      centerX: cam.x,
      centerY: cam.y,
      moved: false,
    };
  }

  startHold(id, p, hit) {
    const g = {
      type: "hold",
      id,
      startX: p.x,
      startY: p.y,
      marker: hit.marker,
      anchor: hit.anchor,
      completed: false,
    };
    this.gesture = g;
    if (this.host.onTravelHoldStart) this.host.onTravelHoldStart(hit);
    this.holdTimer = this.setTimer(() => {
      this.holdTimer = null;
      if (this.gesture !== g || g.completed) return;
      g.completed = true;
      if (this.host.onTravelHoldComplete) {
        this.host.onTravelHoldComplete({
          marker: g.marker,
          anchor: g.anchor,
        });
      }
    }, TRAVEL_HOLD_MS);
  }

  clearHoldTimer() {
    if (this.holdTimer != null) {
      this.clearTimer(this.holdTimer);
      this.holdTimer = null;
    }
  }

  cancelTravelHold() {
    this.cancelActiveHold(() => {
      if (this.host.onTravelHoldRelease) this.host.onTravelHoldRelease();
    });
    if (this.canvas.classList) this.canvas.classList.remove("dragging");
  }

  // Ends an active hold without a travel (second finger, style change, etc.).
  cancelActiveHold(completedCallback) {
    const g = this.gesture;
    if (!g || g.type !== "hold") return false;
    this.clearHoldTimer();
    this.gesture = null;
    if (!g.completed && this.host.onTravelHoldCancel) {
      this.host.onTravelHoldCancel();
    } else if (g.completed && completedCallback) {
      completedCallback();
    }
    return true;
  }

  startPinch() {
    const pts = [];
    this.pointers.forEach((p) => pts.push(p));
    if (pts.length < 2) return;
    const a = pts[0];
    const b = pts[1];
    const midX = (a.x + b.x) / 2;
    const midY = (a.y + b.y) / 2;
    const dist = Math.sqrt(Math.pow(a.x - b.x, 2) + Math.pow(a.y - b.y, 2));
    const view = this.host.getViewport();
    this.gesture = {
      type: "pinch",
      startDist: Math.max(1, dist),
      startZoom: this.host.camera.zoom,
      worldMid: this.host.camera.screenToWorld(midX, midY, view.width, view.height),
      moved: false,
    };
  }

  handlePointerDown(e) {
    if (e.pointerType === "mouse" && e.button !== 0) return;
    e.preventDefault();
    if (this.canvas.setPointerCapture) {
      try {
        this.canvas.setPointerCapture(e.pointerId);
      } catch (_) {}
    }
    const p = this.pointerPos(e);
    this.pointers.set(e.pointerId, p);
    document.body.classList.add("interacting");
    if (this.pointers.size === 1) {
      const hit = this.host.hitTravel ? this.host.hitTravel(p) : null;
      if (hit) {
        this.startHold(e.pointerId, p, hit);
      } else {
        this.startPan(e.pointerId, p);
        this.canvas.classList.add("dragging");
      }
    } else {
      // A second finger cancels any hold and starts pinch zoom.
      this.cancelActiveHold(() => {
        if (this.host.onTravelHoldRelease) this.host.onTravelHoldRelease();
      });
      this.startPinch();
    }
  }

  handlePointerMove(e) {
    if (!this.pointers.has(e.pointerId)) return;
    e.preventDefault();
    const p = this.pointerPos(e);
    this.pointers.set(e.pointerId, p);
    const g = this.gesture;
    if (!g) return;
    const cam = this.host.camera;

    if (g.type === "hold") {
      if (g.id !== e.pointerId || g.completed) return;
      const dx = p.x - g.startX;
      const dy = p.y - g.startY;
      if (dx * dx + dy * dy > TRAVEL_MOVE_TOLERANCE * TRAVEL_MOVE_TOLERANCE) {
        this.clearHoldTimer();
        this.gesture = null;
        if (this.host.onTravelHoldCancel) this.host.onTravelHoldCancel();
        // Continue as a normal pan from the current finger position.
        this.startPan(e.pointerId, p);
        this.canvas.classList.add("dragging");
      }
      return;
    }

    if (g.type === "pan" && this.pointers.size === 1 && g.id === e.pointerId) {
      const dx = p.x - g.startX;
      const dy = p.y - g.startY;
      if (!g.moved && (Math.abs(dx) > 3 || Math.abs(dy) > 3)) g.moved = true;
      if (!g.moved) return;
      cam.x = g.centerX - dx / cam.zoom;
      cam.y = g.centerY - dy / cam.zoom;
      cam.touched = true;
      if (cam.follow) this.host.disableFollow();
      this.host.clampCamera();
      this.host.requestRender();
      return;
    }

    if (g.type === "pinch" && this.pointers.size >= 2) {
      const pts = [];
      this.pointers.forEach((pt) => pts.push(pt));
      const a = pts[0];
      const b = pts[1];
      const midX = (a.x + b.x) / 2;
      const midY = (a.y + b.y) / 2;
      const dist = Math.sqrt(Math.pow(a.x - b.x, 2) + Math.pow(a.y - b.y, 2));
      const ratio = dist / g.startDist;
      if (!g.moved && Math.abs(ratio - 1) > 0.01) g.moved = true;
      if (!g.moved) return;
      const style = this.host.getStyle();
      const nextZoom = clamp(g.startZoom * ratio, MIN_ZOOM[style], MAX_ZOOM[style]);
      cam.zoom = nextZoom;
      const view = this.host.getViewport();
      if (cam.follow) {
        if (!this.host.getSmoothPlayer()) {
          const player = this.host.getPlayerWorld();
          if (player) this.host.setSmoothPlayer({ x: player.x, y: player.y });
        }
        const smooth = this.host.getSmoothPlayer();
        if (smooth) {
          cam.x = smooth.x;
          cam.y = smooth.y;
        }
      } else {
        cam.x = g.worldMid.x - (midX - view.width / 2) / nextZoom;
        cam.y = g.worldMid.y - (midY - view.height / 2) / nextZoom;
      }
      cam.touched = true;
      this.host.clampCamera();
      this.host.requestRender();
    }
  }

  endPointer(e) {
    if (!this.pointers.has(e.pointerId)) return;
    const g = this.gesture;
    if (g && g.type === "hold" && g.id === e.pointerId) {
      this.clearHoldTimer();
      this.gesture = null;
      if (!g.completed) {
        if (this.host.onTravelHoldCancel) this.host.onTravelHoldCancel();
      } else if (this.host.onTravelHoldRelease) {
        this.host.onTravelHoldRelease();
      }
    }
    this.pointers.delete(e.pointerId);
    if (this.canvas.releasePointerCapture) {
      try {
        this.canvas.releasePointerCapture(e.pointerId);
      } catch (_) {}
    }
    if (this.pointers.size === 1) {
      let restId = null;
      let restP = null;
      this.pointers.forEach((p, id) => {
        restId = id;
        restP = p;
      });
      this.startPan(restId, restP);
    } else if (this.pointers.size >= 2) {
      this.startPinch();
    } else {
      this.pointers.clear();
      this.gesture = null;
      this.canvas.classList.remove("dragging");
      document.body.classList.remove("interacting");
    }
  }
}
