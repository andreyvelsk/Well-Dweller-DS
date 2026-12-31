// Stand-in for DroidDeck's bridge in a desktop browser: replays preview/sample.txt and logs what the page sends.
(function () {
  "use strict";
  const messageListeners = [];
  const statusListeners = [];
  const queuedLines = [];
  function deliver(line) {
    if (!messageListeners.length) {
      queuedLines.push(line);
      return;
    }
    messageListeners.forEach((fn) => fn(line));
  }
  const api = {
    version: 1,
    info: { appId: null, id: "preview", version: "preview", gameFiles: false, commands: true },
    status: "waiting",
    onMessage(fn) {
      messageListeners.push(fn);
      while (queuedLines.length) fn(queuedLines.shift());
    },
    onStatus(fn) { statusListeners.push(fn); fn(api.status); },
    send(text) { console.log("[droiddeck.send]", text); return true; },
    haptic() {},
    gameFileUrl(path) { return "/game/" + path; },
    async readGameFile(path) {
      const r = await fetch("/game/" + path);
      if (!r.ok) throw new Error("Game file is not available in the preview: " + path);
      return r.arrayBuffer();
    },
  };
  window.droiddeck = api;
  fetch("/preview/sample.txt").then((r) => (r.ok ? r.text() : "")).then((text) => {
    api.status = "connected";
    statusListeners.forEach((fn) => fn(api.status));
    const lines = text.split(/\r?\n/).filter(Boolean);
    lines.forEach(deliver);
  });
})();
