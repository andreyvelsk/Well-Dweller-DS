import { STYLE } from "../config.js";
import { isFiniteNumber } from "../core/math.js";

// `markers` snapshots normally carry `items`; `markers` is accepted as a
// compatibility alias of the same complete list.
export function extractMarkerItems(msg) {
  if (!msg) return [];
  if (Array.isArray(msg.items)) return msg.items;
  if (Array.isArray(msg.markers)) return msg.markers;
  return [];
}

// Fractional grid coordinates of a marker in the given map style: grid uses
// x/y, painted uses x_zoom/y_zoom, each falling back to the other pair.
export function markerStylePos(marker, style) {
  if (!marker) return null;
  const painted = style === STYLE.PAINTED;
  const gx = painted
    ? (typeof marker.x_zoom === "number" ? marker.x_zoom : marker.x)
    : (typeof marker.x === "number" ? marker.x : marker.x_zoom);
  const gy = painted
    ? (typeof marker.y_zoom === "number" ? marker.y_zoom : marker.y)
    : (typeof marker.y === "number" ? marker.y : marker.y_zoom);
  if (!isFiniteNumber(gx) || !isFiniteNumber(gy)) return null;
  return { x: gx, y: gy };
}

// Sprite name a marker is drawn with in the given map style.
export function markerSpriteName(marker, style) {
  if (!marker) return "";
  return style === STYLE.PAINTED
    ? (marker.sprite_zoom || marker.sprite || "")
    : (marker.sprite || marker.sprite_zoom || "");
}
