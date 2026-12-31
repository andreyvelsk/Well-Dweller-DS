import { App } from "./app/app.js";

const app = new App(document);

if (window.droiddeck && typeof window.droiddeck.onMessage === "function") {
  window.droiddeck.onMessage((line) => app.handleLine(line));
}

app.start();
