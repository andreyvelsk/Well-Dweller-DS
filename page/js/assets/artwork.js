import {
  GRID_BACKDROP,
  GRID_SPRITE,
  MARKER_SPRITE_RX,
  PAINTED,
  PLAYER_ICON_SPRITE,
  PLAYER_RING_SPRITE,
} from "../config.js";

export function decodePng(bytes) {
  const blob = new Blob([bytes], { type: "image/png" });
  const url = URL.createObjectURL(blob);
  return new Promise((resolve, reject) => {
    const img = new Image();
    img.onload = () => {
      URL.revokeObjectURL(url);
      resolve(img);
    };
    img.onerror = () => {
      URL.revokeObjectURL(url);
      reject(new Error("could not decode game texture"));
    };
    img.src = url;
  });
}

export function cropSprite(pageImg, meta, tp, scale) {
  const c = document.createElement("canvas");
  c.width = Math.max(1, Math.round(meta.w * scale));
  c.height = Math.max(1, Math.round(meta.h * scale));
  const cx = c.getContext("2d");
  cx.imageSmoothingEnabled = true;
  cx.imageSmoothingQuality = "high";
  cx.drawImage(
    pageImg,
    tp.sx, tp.sy, tp.sw, tp.sh,
    tp.tx * scale, tp.ty * scale, tp.tw * scale, tp.th * scale
  );
  return c;
}

// Decodes the selected texture pages into images and crops the map, marker
// and player sprites into canvases ready for canvas drawing / CSS data URLs.
export async function buildArtwork(selected, pageRange) {
  const decoded = {};
  const pageKeys = Object.keys(pageRange);
  for (let pi = 0; pi < pageKeys.length; pi++) {
    const pg = pageKeys[pi];
    decoded[pg] = await decodePng(pageRange[pg].buf);
  }

  const gridSelected = selected[GRID_SPRITE];
  const gridSprite = cropSprite(
    decoded[gridSelected.tp.page],
    gridSelected.spr,
    gridSelected.tp,
    1
  );

  const backdropSelected = selected[GRID_BACKDROP.sprite];
  const backgroundGrid = cropSprite(
    decoded[backdropSelected.tp.page],
    backdropSelected.spr,
    backdropSelected.tp,
    1
  );

  const paintedPages = PAINTED.pages.map((def) => {
    const s = selected[def.name];
    return {
      name: def.name,
      x: def.x,
      img: cropSprite(decoded[s.tp.page], s.spr, s.tp, 0.5),
    };
  });

  const markerNames = Object.keys(selected).filter((name) => MARKER_SPRITE_RX.test(name));
  const markerImages = {};
  const markerMeta = {};
  for (const name of markerNames) {
    const s = selected[name];
    markerImages[name] = cropSprite(decoded[s.tp.page], s.spr, s.tp, 1);
    markerMeta[name] = { w: s.spr.w, h: s.spr.h, ox: s.spr.ox, oy: s.spr.oy };
  }

  const iconSelected = selected[PLAYER_ICON_SPRITE];
  const ringSelected = selected[PLAYER_RING_SPRITE];
  const playerIcon = cropSprite(
    decoded[iconSelected.tp.page], iconSelected.spr, iconSelected.tp, 1
  );
  const playerRing = cropSprite(
    decoded[ringSelected.tp.page], ringSelected.spr, ringSelected.tp, 1
  );

  return {
    width: gridSprite.width,
    height: gridSprite.height,
    gridSprite,
    backgroundGrid,
    paintedPages,
    markerImages,
    markerMeta,
    playerIcon,
    playerRing,
  };
}
