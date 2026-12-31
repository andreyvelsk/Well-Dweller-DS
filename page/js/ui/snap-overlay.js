// Temporarily disables the player marker CSS transition while the camera
// jumps (style change, initial centering, follow reset).
export function snapOverlay() {
  document.body.classList.add("snapping");
  requestAnimationFrame(() => {
    requestAnimationFrame(() => {
      document.body.classList.remove("snapping");
    });
  });
}
