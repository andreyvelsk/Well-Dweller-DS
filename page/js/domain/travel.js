import {
  GRID,
  MARKER_SCALE,
  STYLE,
  TRAVEL_HIT_MIN_SIZE,
  TRAVEL_HIT_PADDING,
  TRAVEL_SPRITE,
} from "../config.js";
import { markerSpriteName, markerStylePos } from "./markers.js";

// A save-tent marker. The backend accepts a marker when either sprite field
// is the tent sprite; the marker must also carry a usable target room.
export function markerIsSaveTent(marker) {
  if (!marker) return false;
  return marker.sprite === TRAVEL_SPRITE || marker.sprite_zoom === TRAVEL_SPRITE;
}

export function isTravelMarker(marker) {
  if (!markerIsSaveTent(marker)) return false;
  return typeof marker.room === "string" && marker.room.length > 0;
}

// JSON line sent to the backend for a tent marker, or null if the marker
// cannot be travelled to. `key` is included when the marker has one.
export function buildTravelCommand(marker) {
  if (!isTravelMarker(marker)) return null;
  if (typeof marker.key === "string" && marker.key.length > 0) {
    return { type: "travel", key: marker.key, room: marker.room };
  }
  return { type: "travel", room: marker.room };
}

export function formatTravelCommand(marker) {
  const cmd = buildTravelCommand(marker);
  return cmd ? JSON.stringify(cmd) : null;
}

// Screen-space hit box of a marker for the current style/camera/zoom, matching
// what drawMarkers draws. Returned rect includes touch padding and is expanded
// to at least TRAVEL_HIT_MIN_SIZE CSS px around the sprite center.
export function markerHitRect(marker, {
  markerMeta, style, camera, viewW, viewH, zoom,
}) {
  const pos = markerStylePos(marker, style);
  if (!pos) return null;
  const anchor = camera.worldToScreen(
    pos.x * GRID.cellW, pos.y * GRID.cellH, viewW, viewH
  );
  const name = markerSpriteName(marker, style);
  const meta = name && markerMeta && markerMeta[name];
  let x0; let y0; let x1; let y1;
  if (meta) {
    const k = MARKER_SCALE * zoom;
    const left = anchor.x - meta.ox * k;
    const top = anchor.y - meta.oy * k;
    x0 = left;
    y0 = top;
    x1 = left + meta.w * k;
    y1 = top + meta.h * k;
  } else {
    // Same fallback dot as drawMarkers.
    const r = Math.max(2.5, Math.min(7, 4 * zoom));
    x0 = anchor.x - r;
    y0 = anchor.y - r;
    x1 = anchor.x + r;
    y1 = anchor.y + r;
  }
  const halfW = Math.max((x1 - x0) / 2 + TRAVEL_HIT_PADDING, TRAVEL_HIT_MIN_SIZE / 2);
  const halfH = Math.max((y1 - y0) / 2 + TRAVEL_HIT_PADDING, TRAVEL_HIT_MIN_SIZE / 2);
  const cx = (x0 + x1) / 2;
  const cy = (y0 + y1) / 2;
  return {
    anchor,
    rect: { x0: cx - halfW, y0: cy - halfH, x1: cx + halfW, y1: cy + halfH },
  };
}

function rectDistanceSq(rect, x, y) {
  const dx = x < rect.x0 ? rect.x0 - x : (x > rect.x1 ? x - rect.x1 : 0);
  const dy = y < rect.y0 ? rect.y0 - y : (y > rect.y1 ? y - rect.y1 : 0);
  return dx * dx + dy * dy;
}

// Picks the nearest save-tent marker whose padded hit box contains the screen
// point (x, y in CSS px relative to the canvas). Returns
// { marker, anchor, rect } or null. Ties inside overlapping boxes go to the
// marker whose icon center is closer to the point.
export function hitTestTravelMarker({
  markers, markerMeta, style = STYLE.GRID, camera, viewW, viewH, zoom, x, y,
}) {
  if (!markers || !markers.length || !camera) return null;
  if (!isFinite(x) || !isFinite(y)) return null;
  const k = typeof zoom === "number" && isFinite(zoom) ? zoom : camera.zoom;
  let best = null;
  let bestCenter = Infinity;
  for (let i = 0; i < markers.length; i++) {
    const marker = markers[i];
    if (!isTravelMarker(marker)) continue;
    const hit = markerHitRect(marker, {
      markerMeta, style, camera, viewW, viewH, zoom: k,
    });
    if (!hit) continue;
    if (rectDistanceSq(hit.rect, x, y) !== 0) continue;
    const cx = (hit.rect.x0 + hit.rect.x1) / 2;
    const cy = (hit.rect.y0 + hit.rect.y1) / 2;
    const center = (x - cx) * (x - cx) + (y - cy) * (y - cy);
    if (center < bestCenter) {
      bestCenter = center;
      best = { marker, anchor: hit.anchor, rect: hit.rect };
    }
  }
  return best;
}

// Short user-facing text for a `travel_result.error` code.
export function travelErrorMessage(error) {
  switch (error) {
    case "not_ready":
      return "Game is not ready yet.";
    case "markers_unavailable":
      return "Map markers are unavailable.";
    case "unknown_tent":
      return "Save tent is no longer available.";
    case "travel_disabled":
      return "Fast travel is disabled.";
    case "game_control_unavailable":
      return "Could not reach the game.";
    case "write_failed":
      return "Fast travel failed.";
    case "missing_room":
      return "Missing destination room.";
    default:
      return "Fast travel failed.";
  }
}
