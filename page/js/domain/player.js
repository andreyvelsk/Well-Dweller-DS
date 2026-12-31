import { GRID } from "../config.js";
import { isFiniteNumber } from "../core/math.js";

export function validMapPos(x, y) {
  return isFiniteNumber(x) && isFiniteNumber(y) && !(x === 0 && y === 0);
}

// Map position in fractional cells: clamped marker first, then map_pos, then
// derived from the live room origin + player coordinates.
export function getPlayerMapPos(state) {
  if (!state) return null;
  const cx = state.map_marker_clamped && state.map_marker_clamped.x;
  const cy = state.map_marker_clamped && state.map_marker_clamped.y;
  if (validMapPos(cx, cy)) return { x: cx, y: cy };

  let mx = state.map_pos && state.map_pos.x;
  let my = state.map_pos && state.map_pos.y;
  if (!validMapPos(mx, my)) {
    mx = null;
    if (state.room_origin && state.player &&
        typeof state.room_origin.x === "number" && typeof state.room_origin.y === "number" &&
        typeof state.player.x === "number" && typeof state.player.y === "number") {
      const fx = state.room_origin.x + state.player.x / 2560;
      const fy = state.room_origin.y + state.player.y / 1440;
      if (validMapPos(fx, fy)) {
        mx = fx;
        my = fy;
      }
    }
  }
  if (!validMapPos(mx, my)) return null;
  return { x: mx, y: my };
}

export function getPlayerWorld(state) {
  const pos = getPlayerMapPos(state);
  if (!pos) return null;
  return { x: pos.x * GRID.cellW, y: pos.y * GRID.cellH };
}
