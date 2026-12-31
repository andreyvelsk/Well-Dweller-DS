// Waiting/loading/error overlay shown until the map and style artwork are
// available. Uses `hello` status/capabilities for the wording.
export class EmptyOverlay {
  constructor(root, title, sub) {
    this.root = root;
    this.title = title;
    this.sub = sub;
  }

  update({ hasMap, styleReady, assetsError, backendInfo, backendInfoAt, now }) {
    if (hasMap && styleReady) {
      this.root.className = "hidden";
      return;
    }
    this.root.className = "";

    if (assetsError) {
      this.title.textContent = "Map artwork failed to load";
      this.sub.textContent =
        "Extracting artwork from Well Dweller data.win failed: " + assetsError + ".";
    } else if (hasMap && !styleReady) {
      this.title.textContent = "Loading map…";
      this.sub.textContent = "Extracting map artwork from the game.";
    } else if (!styleReady) {
      this.title.textContent = "Loading map artwork…";
      this.sub.textContent = "Reading sprites from Well Dweller data.win.";
    } else {
      const status = backendInfo && backendInfo.status;
      const caps = backendInfo && backendInfo.capabilities;
      const waited = backendInfoAt ? (now - backendInfoAt) : 0;
      if (status === "loading_save") {
        this.title.textContent = "Loading save…";
        this.sub.textContent = "Finish loading a save in Well Dweller.";
      } else if (status === "searching_map" || (caps && caps.state && !caps.map)) {
        this.title.textContent = "Searching for map data…";
        this.sub.textContent = waited > 10000
          ? "No live map found. If the game was recently updated, update this companion package."
          : "Reading live explored cells from the game.";
      } else {
        this.title.textContent = "Waiting for the game…";
        this.sub.textContent = waited > 25000
          ? "Still waiting. If the game was recently updated, update this companion package."
          : "Launch Well Dweller with this companion enabled.";
      }
    }
  }
}
