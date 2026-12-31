import { STYLE, STYLE_STORAGE_KEY } from "../config.js";

export function normalizeStyle(next) {
  return next === STYLE.PAINTED ? STYLE.PAINTED : STYLE.GRID;
}

export function loadStylePreference() {
  try {
    const saved = localStorage.getItem(STYLE_STORAGE_KEY);
    if (saved === "cell" || saved === STYLE.GRID) return STYLE.GRID;
    if (saved === STYLE.PAINTED) return STYLE.PAINTED;
  } catch (_) {}
  return STYLE.GRID;
}

export function saveStylePreference(style) {
  try {
    localStorage.setItem(STYLE_STORAGE_KEY, style);
  } catch (_) {}
}
