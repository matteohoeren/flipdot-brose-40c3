import { useEffect, useRef, useState } from 'preact/hooks';
import { useStore } from './useStore';
import { store } from './store';
import { send } from './socket';
import { getPixel, setPixel } from './types';
import type { Hello } from './types';
import { PanelMirror } from './panel';
import type { Transition } from './panel';
import { IconEraser, IconPen } from './icons';

const MAX_PTS = 64;
const DEFAULT_FLIP_SPEED = 2000;
const MODULE_W = 28;
const MODULE_H = 16;
const PAD = 5; // bezel around the dots of one module, CSS px
const GAP = 8; // between two modules
const BOARD_PAD = 5; // frame around the modules of one board
const LABEL_H = 14; // room for the board labels of an RS485 chain

interface Rect {
  x: number;
  y: number;
  w: number;
  h: number;
}

interface Layout {
  rects: Rect[];
  dot: number;
  width: number;
  height: number;
}

interface Dims {
  w: number;
  h: number;
  panelW: number;
  perNode: number;
  nodes: number;
}

function frameDims(frame: Uint8Array | null, hello: Hello | null): Dims {
  if (hello && hello.w > 0 && hello.h > 0) {
    const panelW = hello.panel_w ?? MODULE_W;
    const nodes = Math.max(1, hello.nodes ?? 1);
    const perNode = Math.max(1, hello.panels_per_node ?? Math.round(hello.w / nodes / panelW));
    return { w: hello.w, h: hello.h, panelW, perNode, nodes };
  }
  if (frame && frame.length) {
    const w = (frame.length * 8) / MODULE_H;
    return { w, h: MODULE_H, panelW: MODULE_W, perNode: w / MODULE_W, nodes: 1 };
  }
  return { w: 112, h: 16, panelW: MODULE_W, perNode: 4, nodes: 1 };
}

// The preview shows the hardware as it is set up: one bezel per module, in
// one row from left to right.  Only when the dots would get too small the
// row wraps.  `labelled` reserves space for board labels (RS485 chain).
function layoutModules(containerW: number, modules: number, _perNode: number, labelled: boolean): Layout {
  const label = labelled ? LABEL_H : 0;
  const minDot = 2.4;
  const maxDot = 6;
  for (let rows = 1; ; rows++) {
    const perRow = Math.ceil(modules / rows);
    const fit = (containerW - (perRow - 1) * GAP - perRow * 2 * PAD) / perRow / MODULE_W;
    if (fit < minDot && perRow > 1) continue;
    const dot = Math.max(1, Math.min(fit, maxDot));
    const mw = MODULE_W * dot + 2 * PAD;
    const mh = MODULE_H * dot + 2 * PAD;
    const rects: Rect[] = [];
    for (let i = 0; i < modules; i++) {
      const row = Math.floor(i / perRow);
      const col = i % perRow;
      rects.push({ x: col * (mw + GAP), y: label + row * (mh + GAP + label), w: mw, h: mh });
    }
    const width = perRow * mw + (perRow - 1) * GAP;
    const height = label + rows * mh + (rows - 1) * (GAP + label);
    return { rects, dot, width: Math.min(width, containerW), height };
  }
}

function makeSprites(r: number): { lit: HTMLCanvasElement; off: HTMLCanvasElement; s: number } {
  const s = Math.max(2, Math.ceil(r * 2 + 2));
  const mk = (paint: (g: CanvasRenderingContext2D, c: number) => void) => {
    const cv = document.createElement('canvas');
    cv.width = s;
    cv.height = s;
    const g = cv.getContext('2d')!;
    paint(g, s / 2);
    return cv;
  };
  const lit = mk((g, c) => {
    const grd = g.createRadialGradient(c - r * 0.3, c - r * 0.35, r * 0.1, c, c, r);
    grd.addColorStop(0, '#FFEBA6');
    grd.addColorStop(0.5, '#FAB93E');
    grd.addColorStop(1, '#F28931');
    g.fillStyle = grd;
    g.beginPath();
    g.arc(c, c, r, 0, Math.PI * 2);
    g.fill();
  });
  const off = mk((g, c) => {
    g.fillStyle = '#222';
    g.beginPath();
    g.arc(c, c, r, 0, Math.PI * 2);
    g.fill();
    g.fillStyle = '#101010';
    g.beginPath();
    g.arc(c, c, r * 0.76, 0, Math.PI * 2);
    g.fill();
  });
  return { lit, off, s };
}

interface Stroke {
  v: number;
  brush: number;
  work: Uint8Array;
  seen: Set<number>;
  pts: number[][];
  last: [number, number];
}

type Tool = 'pen' | 'erase';

function roundRect(g: CanvasRenderingContext2D, r: Rect, radius: number) {
  g.beginPath();
  g.moveTo(r.x + radius, r.y);
  g.arcTo(r.x + r.w, r.y, r.x + r.w, r.y + r.h, radius);
  g.arcTo(r.x + r.w, r.y + r.h, r.x, r.y + r.h, radius);
  g.arcTo(r.x, r.y + r.h, r.x, r.y, radius);
  g.arcTo(r.x, r.y, r.x + r.w, r.y, radius);
  g.closePath();
}

export function DisplayPreview({ mode }: { mode: string }) {
  const frame = useStore((s) => s.frame);
  const hello = useStore((s) => s.hello);
  const conn = useStore((s) => s.conn);
  const display = useStore((s) => s.status?.display ?? null);
  const nodeState = useStore((s) => s.st?.nodes ?? s.status?.nodes ?? null);
  const canvasRef = useRef<HTMLCanvasElement>(null);
  // The dots are drawn off screen and copied over in one call, so a frame is
  // never captured (or shown) half drawn while the dots are flipping.
  const offscreenRef = useRef<HTMLCanvasElement | null>(null);
  const wrapRef = useRef<HTMLDivElement>(null);
  const strokeRef = useRef<Stroke | null>(null);
  const toolRef = useRef<Tool>('pen');
  const mirrorRef = useRef<PanelMirror | null>(null);
  if (!mirrorRef.current) mirrorRef.current = new PanelMirror();
  const mirror = mirrorRef.current;
  const drawRef = useRef<() => void>(() => {});
  const animRef = useRef(0);
  const [tool, setToolState] = useState<Tool>('pen');
  const [brush, setBrush] = useState(1);
  const [size, setSize] = useState(0);
  const dims = frameDims(frame, hello);
  const { w, h, panelW, perNode, nodes } = dims;
  const transition = (display?.transition ?? 'ltr') as Transition;
  const flipSpeed = display?.flip_speed ?? DEFAULT_FLIP_SPEED;

  const modules = Math.max(1, Math.round(w / panelW));
  const rs485 = nodes > 1 || display?.topology === 'rs485';
  const layout = layoutModules(Math.max(120, size - 2), modules, perNode, rs485);

  const setTool = (t: Tool) => {
    toolRef.current = t;
    setToolState(t);
  };

  useEffect(() => {
    const el = wrapRef.current;
    if (!el) return;
    const apply = () => setSize(Math.round(el.getBoundingClientRect().width));
    apply();
    const ro = new ResizeObserver(apply);
    ro.observe(el);
    return () => ro.disconnect();
  }, []);

  const draw = () => {
    const canvas = canvasRef.current;
    if (!canvas || size === 0) return;
    const dpr = Math.min(3, window.devicePixelRatio || 1);
    const bw = Math.round(layout.width * dpr);
    const bh = Math.round(layout.height * dpr);
    let buffer = offscreenRef.current;
    if (!buffer) buffer = offscreenRef.current = document.createElement('canvas');
    if (buffer.width !== bw || buffer.height !== bh) {
      buffer.width = bw;
      buffer.height = bh;
      canvas.width = bw;
      canvas.height = bh;
    }
    canvas.style.width = `${layout.width}px`;
    canvas.style.height = `${layout.height}px`;
    const g = buffer.getContext('2d')!;
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, layout.width, layout.height);

    // boards of an RS485 chain: a frame and a label around their modules
    if (rs485) {
      for (let b = 0; b * perNode < modules; b++) {
        const own = layout.rects.slice(b * perNode, (b + 1) * perNode);
        if (!own.length) break;
        const x0 = Math.min(...own.map((r) => r.x)) - BOARD_PAD;
        const y0 = Math.min(...own.map((r) => r.y)) - BOARD_PAD;
        const x1 = Math.max(...own.map((r) => r.x + r.w)) + BOARD_PAD;
        const y1 = Math.max(...own.map((r) => r.y + r.h)) + BOARD_PAD;
        const online = !nodeState || !nodeState[b] || nodeState[b].online;
        g.lineWidth = 1;
        if (online) {
          g.strokeStyle = 'rgba(117, 181, 75, 0.7)';
          g.setLineDash([]);
        } else {
          g.strokeStyle = 'rgba(250, 185, 62, 0.8)';
          g.setLineDash([3, 3]);
        }
        roundRect(g, { x: x0, y: y0, w: x1 - x0, h: y1 - y0 }, 5);
        g.stroke();
        g.setLineDash([]);
        g.font = '10px Hack, monospace';
        g.textBaseline = 'alphabetic';
        g.fillStyle = online ? '#75b54b' : '#fab93e';
        g.fillText(`board ${b + 1}${b === 0 ? ' · master' : ''}${online ? '' : ' · offline'}`, x0 + 2, y0 - 3);
      }
    }

    const { lit, off, s } = makeSprites(layout.dot * 0.42);
    const shown = mirror.frame();
    const have = shown.length === (w * h) / 8;
    for (let m = 0; m < modules; m++) {
      const r = layout.rects[m];
      // bezel
      const grd = g.createLinearGradient(0, r.y, 0, r.y + r.h);
      grd.addColorStop(0, '#2c2c2c');
      grd.addColorStop(0.55, '#171717');
      grd.addColorStop(1, '#222');
      g.fillStyle = grd;
      roundRect(g, r, 3);
      g.fill();
      g.strokeStyle = '#000';
      g.lineWidth = 1;
      g.stroke();
      // dots
      const ox = r.x + PAD;
      const oy = r.y + PAD;
      g.fillStyle = '#0a0a0a';
      g.fillRect(ox - 1, oy - 1, MODULE_W * layout.dot + 2, MODULE_H * layout.dot + 2);
      for (let x = 0; x < MODULE_W; x++) {
        for (let y = 0; y < MODULE_H; y++) {
          const on = have ? getPixel(shown, m * MODULE_W + x, y, h) === 1 : false;
          g.drawImage(on ? lit : off, ox + x * layout.dot + (layout.dot - s) / 2, oy + y * layout.dot + (layout.dot - s) / 2);
        }
      }
      // an offline board shows a dark, stale picture
      const board = Math.floor(m / perNode);
      const online = !rs485 || !nodeState || !nodeState[board] || nodeState[board].online;
      if (!online) {
        g.fillStyle = 'rgba(3, 18, 2, 0.72)';
        roundRect(g, r, 3);
        g.fill();
      }
    }
    // one call: the visible canvas never shows a half drawn picture
    const visible = canvas.getContext('2d')!;
    visible.setTransform(1, 0, 0, 1, 0, 0);
    visible.clearRect(0, 0, bw, bh);
    visible.drawImage(buffer, 0, 0);
  };
  drawRef.current = draw;

  // animate the dots towards the target for as long as something is pending
  const animate = () => {
    if (animRef.current) return;
    let last = performance.now();
    const loop = (now: number) => {
      const dt = Math.min(0.25, (now - last) / 1000);
      last = now;
      if (mirror.tick(dt, flipSpeed)) drawRef.current();
      animRef.current = mirror.busy ? requestAnimationFrame(loop) : 0;
    };
    animRef.current = requestAnimationFrame(loop);
  };
  useEffect(() => () => cancelAnimationFrame(animRef.current), []);

  // a new connection: the panel already shows something, do not flip it in
  useEffect(() => {
    mirror.reset();
  }, [hello, conn]);

  // feed everything the controller sends to the virtual panel
  useEffect(() => {
    if (!frame || frame.length !== (w * h) / 8) return;
    mirror.setTarget(frame, w, h, transition);
    draw();
    animate();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [frame, w, h, transition]);

  useEffect(() => {
    draw();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [size, nodes, nodeState, perNode, panelW, rs485]);

  // pointer position -> dot on the virtual display
  const pixelAt = (ev: PointerEvent): [number, number] => {
    const rect = canvasRef.current!.getBoundingClientRect();
    const px = ev.clientX - rect.left;
    const py = ev.clientY - rect.top;
    for (let m = 0; m < modules; m++) {
      const r = layout.rects[m];
      if (px < r.x || px >= r.x + r.w || py < r.y || py >= r.y + r.h) continue;
      const x = Math.floor((px - r.x - PAD) / layout.dot);
      const y = Math.floor((py - r.y - PAD) / layout.dot);
      if (x >= 0 && x < MODULE_W && y >= 0 && y < MODULE_H) return [m * MODULE_W + x, y];
    }
    return [Math.max(0, Math.min(w - 1, Math.floor((px / rect.width) * w))), Math.max(0, Math.min(h - 1, Math.floor((py / rect.height) * h)))];
  };

  const flush = () => {
    const st = strokeRef.current;
    if (st && st.pts.length) {
      send({ t: 'draw', pts: st.pts });
      st.pts = [];
    }
  };

  const stamp = (st: Stroke, x: number, y: number) => {
    const o = st.brush >> 1;
    for (let dy = 0; dy < st.brush; dy++) {
      for (let dx = 0; dx < st.brush; dx++) {
        const xx = x + dx - o;
        const yy = y + dy - o;
        if (xx < 0 || xx >= w || yy < 0 || yy >= h) continue;
        const k = yy * w + xx;
        if (st.seen.has(k)) continue;
        st.seen.add(k);
        setPixel(st.work, xx, yy, h, st.v);
        st.pts.push([xx, yy, st.v]);
        if (st.pts.length >= MAX_PTS) flush();
      }
    }
  };

  const line = (st: Stroke, x0: number, y0: number, x1: number, y1: number) => {
    const dx = Math.abs(x1 - x0);
    const dy = -Math.abs(y1 - y0);
    const sx = x0 < x1 ? 1 : -1;
    const sy = y0 < y1 ? 1 : -1;
    let err = dx + dy;
    for (;;) {
      stamp(st, x0, y0);
      if (x0 === x1 && y0 === y1) break;
      const e2 = 2 * err;
      if (e2 >= dy) {
        err += dy;
        x0 += sx;
      }
      if (e2 <= dx) {
        err += dx;
        y0 += sy;
      }
    }
  };

  const onDown = (ev: PointerEvent) => {
    ev.preventDefault();
    const p = pixelAt(ev);
    if (mode === 'life') {
      send({ t: 'life', tap: [p[0], p[1]] });
      return;
    }
    if (mode === 'pong') return;
    (ev.currentTarget as HTMLElement).setPointerCapture(ev.pointerId);
    const erase = ev.button === 2 || ev.ctrlKey || ev.shiftKey || toolRef.current === 'erase';
    const st: Stroke = {
      v: erase ? 0 : 1,
      brush: erase ? Math.max(brush, 2) : brush,
      work: frame && frame.length === (w * h) / 8 ? frame.slice() : new Uint8Array((w * h) / 8),
      seen: new Set(),
      pts: [],
      last: p,
    };
    strokeRef.current = st;
    stamp(st, p[0], p[1]);
    store.set({ frame: st.work.slice() });
  };

  const onMove = (ev: PointerEvent) => {
    const st = strokeRef.current;
    if (!st) return;
    ev.preventDefault();
    const p = pixelAt(ev);
    line(st, st.last[0], st.last[1], p[0], p[1]);
    st.last = p;
    store.set({ frame: st.work.slice() });
  };

  const onUp = () => {
    if (!strokeRef.current) return;
    flush();
    strokeRef.current = null;
  };

  const caption = (() => {
    const width = display?.width ?? w;
    if (rs485) return `RS485 chain · ${nodes} board${nodes === 1 ? '' : 's'} · ${modules} × Brose ${panelW}×${h} · ${width} × ${h} dots`;
    return `Module chain · ${modules} × Brose ${panelW}×${h} · ${width} × ${h} dots`;
  })();

  return (
    <div class="preview-wrap">
      <div class="preview-bezel">
        <div ref={wrapRef} class="preview-screen">
          <canvas
            ref={canvasRef}
            class={mode === 'pong' ? 'preview-canvas static' : 'preview-canvas'}
            onPointerDown={onDown}
            onPointerMove={onMove}
            onPointerUp={onUp}
            onPointerCancel={onUp}
            onContextMenu={(e) => e.preventDefault()}
          />
        </div>
      </div>
      <div class="preview-caption">{caption}</div>
      {mode === 'canvas' && (
        <div class="preview-tools" role="toolbar" aria-label="Drawing tools">
          <div class="seg" role="radiogroup" aria-label="Tool">
            <button class={`btn seg-btn${tool === 'pen' ? ' on' : ''}`} onClick={() => setTool('pen')} aria-pressed={tool === 'pen'}>
              <IconPen /> Pen
            </button>
            <button class={`btn seg-btn${tool === 'erase' ? ' on' : ''}`} onClick={() => setTool('erase')} aria-pressed={tool === 'erase'}>
              <IconEraser /> Erase
            </button>
          </div>
          <div class="seg" role="radiogroup" aria-label="Brush size">
            {[1, 2, 3].map((n) => (
              <button key={n} class={`btn seg-btn${brush === n ? ' on' : ''}`} onClick={() => setBrush(n)} aria-pressed={brush === n} aria-label={`Brush ${n}px`}>
                <span class="brush-dot" style={{ width: 4 + n * 3, height: 4 + n * 3 }} />
              </button>
            ))}
          </div>
        </div>
      )}
    </div>
  );
}
