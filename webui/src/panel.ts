// A virtual flip-dot panel for the preview.  The controller sends a frame
// and then flips the dots that changed one after another (in the configured
// direction, at the configured speed).  The mirror does the same, so the
// preview shows the dots moving like the real ones instead of jumping.

export type Transition = 'ltr' | 'rtl' | 'random' | 'down' | 'up';

const orders = new Map<string, number[]>();

// Pixel indices in the order the controller flips them.
function flipOrder(w: number, h: number, transition: Transition): number[] {
  const key = `${w}x${h}:${transition}`;
  const cached = orders.get(key);
  if (cached) return cached;

  const list: number[] = [];
  for (let x = 0; x < w; x++) for (let y = 0; y < h; y++) list.push(x * h + y);
  const col = (p: number) => Math.floor(p / h);
  const row = (p: number) => p % h;
  switch (transition) {
    case 'rtl':
      list.sort((a, b) => w - 1 - col(a) - (w - 1 - col(b)) || row(a) - row(b));
      break;
    case 'down':
      list.sort((a, b) => row(a) - row(b) || col(a) - col(b));
      break;
    case 'up':
      list.sort((a, b) => h - 1 - row(a) - (h - 1 - row(b)) || col(a) - col(b));
      break;
    case 'random':
      for (let i = list.length - 1; i > 0; i--) {
        const j = Math.floor(Math.random() * (i + 1));
        [list[i], list[j]] = [list[j], list[i]];
      }
      break;
    default:
      break; // column wise index order is already left to right
  }
  orders.set(key, list);
  return list;
}

function bit(buf: Uint8Array, p: number): number {
  return (buf[p >> 3] >> (p & 7)) & 1;
}

function put(buf: Uint8Array, p: number, v: number): void {
  if (v) buf[p >> 3] |= 1 << (p & 7);
  else buf[p >> 3] &= ~(1 << (p & 7));
}

export class PanelMirror {
  private shown = new Uint8Array(0);
  private target = new Uint8Array(0);
  private order: number[] = [];
  private pending: number[] = []; // pixels still to flip, in flip order
  private credit = 0; // dots we may flip right now (fractions add up between frames)
  private w = 0;
  private h = 0;
  private transition: Transition = 'ltr';
  private primed = false;

  /** What the virtual dots show right now. */
  frame(): Uint8Array {
    return this.shown;
  }

  get busy(): boolean {
    return this.pending.length > 0;
  }

  get width(): number {
    return this.w;
  }

  get height(): number {
    return this.h;
  }

  /** Shows `target` at once, without flipping. */
  snap(): void {
    this.shown.set(this.target);
    this.pending = [];
    this.credit = 0;
  }

  /**
   * The controller started sending `target` to the panel.  Until `snap()`
   * the mirror is a freshly connected preview, so the first frame is shown
   * as is (the real panel already displays it).
   */
  setTarget(target: Uint8Array, w: number, h: number, transition: Transition): void {
    const geometry = w !== this.w || h !== this.h || target.length !== this.target.length;
    if (geometry) {
      this.w = w;
      this.h = h;
      this.shown = new Uint8Array(target.length);
      this.target = new Uint8Array(target.length);
      this.order = flipOrder(w, h, transition);
      this.transition = transition;
      this.primed = false;
    } else if (transition !== this.transition) {
      this.transition = transition;
      this.order = flipOrder(w, h, transition);
    }
    this.target.set(target);

    if (!this.primed) {
      this.primed = true;
      this.snap();
      return;
    }
    const pending: number[] = [];
    for (let i = 0; i < this.order.length; i++) {
      const p = this.order[i];
      if (bit(this.shown, p) !== bit(this.target, p)) pending.push(p);
    }
    this.pending = pending;
  }

  /** Forget everything (e.g. the connection was lost); the next frame is shown at once. */
  reset(): void {
    this.primed = false;
    this.pending = [];
    this.shown = new Uint8Array(0);
    this.target = new Uint8Array(0);
    this.w = 0;
    this.h = 0;
  }

  /** Flips as many pending dots as `dt` seconds at `speed` dots/s allow. Returns how many moved. */
  tick(dt: number, speed: number): number {
    const n = this.pending.length;
    if (!n) return 0;
    this.credit += dt * Math.max(1, speed);
    let k = Math.floor(this.credit);
    if (k <= 0) return 0;
    if (k > n) k = n;
    this.credit -= k;
    for (let j = 0; j < k; j++) put(this.shown, this.pending[j], bit(this.target, this.pending[j]));
    this.pending = this.pending.slice(k);
    return k;
  }
}
