import {
  DATA_WIN_URL,
  MAP_SPRITES,
  MARKER_SPRITE_RX,
  PLAYER_SPRITES,
  REQUIRED_SPRITES,
} from "../config.js";
import { readDataWinSprites } from "./data-win.js";
import { buildArtwork } from "./artwork.js";

const ARTWORK_SPEC = {
  mapSprites: MAP_SPRITES,
  playerSprites: PLAYER_SPRITES,
  markerSpriteRx: MARKER_SPRITE_RX,
  requiredSprites: REQUIRED_SPRITES,
};

// Game art is extracted from the installed game's data.win at runtime: the
// companion package ships no game assets.
export async function loadGameArtwork(url = DATA_WIN_URL) {
  if (typeof window.fetch !== "function") {
    throw new Error("Fetch API is unavailable.");
  }
  const res = await window.fetch(url);
  if (!res.ok) {
    throw new Error("data.win is not readable (" + res.status + ")");
  }
  if (!res.body || !res.body.getReader) {
    throw new Error("streaming fetch is unavailable");
  }
  const { selected, pageRange } = await readDataWinSprites(res.body.getReader(), ARTWORK_SPEC);
  return buildArtwork(selected, pageRange);
}
