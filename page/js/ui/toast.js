// Minimal transient message (for fast-travel errors). Uses the existing
// panel look; auto-hides after a short delay.
export class Toast {
  constructor(el, { setTimer, clearTimer } = {}) {
    this.el = el;
    this.setTimer = setTimer || ((fn, ms) => setTimeout(fn, ms));
    this.clearTimer = clearTimer || ((id) => clearTimeout(id));
    this.timer = null;
  }

  show(message, duration = 2400) {
    if (!this.el) return;
    if (this.timer != null) {
      this.clearTimer(this.timer);
      this.timer = null;
    }
    this.el.textContent = message;
    this.el.className = "visible";
    this.timer = this.setTimer(() => {
      this.timer = null;
      if (this.el) this.el.className = "";
    }, duration);
  }

  hide() {
    if (this.timer != null) {
      this.clearTimer(this.timer);
      this.timer = null;
    }
    if (!this.el) return;
    this.el.textContent = "";
    this.el.className = "";
  }
}
