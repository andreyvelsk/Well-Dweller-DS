export function clamp(value, min, max) {
  return value < min ? min : (value > max ? max : value);
}

export function isFiniteNumber(value) {
  return typeof value === "number" && isFinite(value);
}
