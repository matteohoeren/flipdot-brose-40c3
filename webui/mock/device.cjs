// A stand-in for the flip-dot firmware, so the web UI can be developed and
// demonstrated without a board:  `pnpm mock` serves dist/index.html on
// http://localhost:8099 and speaks the protocol from docs/PROTOCOL.md.
//
// It mimics what the firmware does with the panel: every mode draws into a
// frame, and whenever the frame changes it is pushed to all WebSocket
// clients (the UI then flips the dots at the configured speed itself).
// Settings that need a reboot on real hardware ("panels", "chain", hostname,
// LED count and type) are applied by the `reboot` command.
//
//   node mock/device.cjs [port]
//
// Besides the firmware's commands there is `debug`, which prints the state
// of the schedule mode (entry, timing) as JSON.

const http = require('http');
const fs = require('fs');
const path = require('path');
const { WebSocketServer } = require('ws');

const PORT = Number(process.argv[2] || 8099);
const HTML = path.join(__dirname, '..', 'dist', 'index.html');
const FONT = path.join(__dirname, '..', '..', 'firmware', 'main', 'gfx', 'fonts.h');
const VERSION = '0.0.1-mock';

// ---- settings (as persisted on the device) ----

const settings = {
  hostname: 'flipdot-km',
  default_mode: 'life',
  flip_speed: 2000,
  transition: 'ltr',
  idle_timeout: 300,
  topology: 'module',
  panels: 4,
  chain: { addr: 1, count: 1 },
  schedule: { url: 'https://api.events.ccc.de/congress/2026', token: '', lookahead: 45 },
  led_type: 'ws2812',
  led_count: 36,
  timezone: 'CET-1CEST,M3.5.0,M10.5.0/3',
};
const LED_TYPES = ['ws2812', 'ws2811', 'sk6812w'];
// the LED strip as it was set up at "boot"
const led = { count: 36, type: 'ws2812', r: 0, g: 0, b: 0, fade: 'linear-medium' };

// ---- layout, the firmware's layout.h ----

const layout = { panels: 4, boards: 1, board: 1, rs485: false };
function applyLayout() {
  layout.rs485 = settings.topology === 'rs485';
  layout.panels = layout.rs485 ? 1 : settings.panels;
  layout.boards = layout.rs485 ? settings.chain.count : 1;
  layout.board = layout.rs485 ? settings.chain.addr : 1;
  const w = 28 * layout.panels * layout.boards;
  if (w !== state.w) {
    state.w = w;
    state.h = 16;
    state.frame = new Uint8Array((w * 16) / 8);
    state.shown = new Uint8Array(state.frame.length);
    canvas = new Uint8Array(state.frame.length);
    life.grid = randomGrid();
    pong.reset();
  }
}
function ledDiffers() {
  return settings.led_count !== led.count || settings.led_type !== led.type;
}
function rebootNeeded() {
  return (
    layout.rs485 !== (settings.topology === 'rs485') ||
    layout.panels !== (settings.topology === 'rs485' ? 1 : settings.panels) ||
    layout.boards !== (settings.topology === 'rs485' ? settings.chain.count : 1) ||
    layout.board !== (settings.topology === 'rs485' ? settings.chain.addr : 1) ||
    settings.hostname !== hostname
  );
}
let hostname = settings.hostname;

// ---- frame helpers (column wise, LSB first: index = x * 16 + y) ----

const state = { w: 0, h: 16, frame: null, shown: null, mode: 'life', fps: 0, clients: 0 };
let canvas;
const get = (f, x, y) => (f[(x * 16 + y) >> 3] >> ((x * 16 + y) & 7)) & 1;
const set = (f, x, y, v) => {
  if (x < 0 || x >= state.w || y < 0 || y >= 16) return;
  const i = x * 16 + y;
  if (v) f[i >> 3] |= 1 << (i & 7);
  else f[i >> 3] &= ~(1 << (i & 7));
};
const same = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]);

// ---- the fonts, parsed from the firmware's generated fonts.h ----
//
// Same strategy as the firmware (after Rainer Radow's wwFlip): a jump table
// per ASCII code says where the pixel image of a character starts and how
// wide it is; width 0 means "not in this font" and the character is skipped.
// The blank column between characters is added when drawing.

const fonts = {};
(function loadFonts() {
  const src = fs.readFileSync(FONT, 'utf8');
  const re = /const uint16_t k(\w+)Columns\[\] = \{([\s\S]*?)\};\s*const Glyph k\w+Ascii\[\] = \{([\s\S]*?)\};\s*const ExtraGlyph k\w+Extra\[\] = \{([\s\S]*?)\};\s*const Font k\w+ = \{"(\w+)", (\d+),/g;
  for (const m of src.matchAll(re)) {
    const columns = [...m[2].matchAll(/0x([0-9A-F]+)/g)].map((c) => parseInt(c[1], 16));
    const ascii = [...m[3].matchAll(/\{(\d+), (\d+)\}/g)].map((g) => ({ offset: +g[1], width: +g[2] }));
    const extra = new Map([...m[4].matchAll(/\{0x([0-9A-F]+), \{(\d+), (\d+)\}\}/g)].map((g) => [parseInt(g[1], 16), { offset: +g[2], width: +g[3] }]));
    fonts[m[5]] = { name: m[5], height: +m[6], ascii, extra, columns };
  }
  if (Object.keys(fonts).length !== 4) throw new Error('fonts.h: expected flip7, flip16, digits6, digits10');
})();
const glyph = (font, cp) => (cp >= 32 && cp < 32 + font.ascii.length ? font.ascii[cp - 32] : font.extra.get(cp));
const has = (font, cp) => {
  const g = glyph(font, cp);
  return !!g && g.width > 0;
};
const SPACE = 3;
const advance = (font, cp, space) => (cp === 32 ? SPACE + space : (glyph(font, cp) ? glyph(font, cp).width + space : 0));
function measure(font, s, space = 1) {
  let w = 0;
  for (const c of s) w += advance(font, c.codePointAt(0), space);
  return w > 0 ? w - space : 0;
}
function drawText(f, font, x, y, s, space = 1) {
  for (const c of s) {
    const cp = c.codePointAt(0);
    const adv = advance(font, cp, space);
    if (x >= state.w) return x;
    const g = cp === 32 ? null : glyph(font, cp);
    if (g && g.width) {
      for (let ci = 0; ci < g.width; ci++) {
        const px = x + ci;
        if (px >= 0 && px < state.w) {
          const bits = font.columns[g.offset + ci];
          for (let r = 0; r < font.height; r++) if ((bits >> r) & 1) set(f, px, y + r, 1);
        }
      }
    }
    x += adv;
  }
  return x;
}
const drawCentred = (f, font, y, s, space = 1) => drawText(f, font, Math.floor((state.w - measure(font, s, space)) / 2), y, s, space);
// the big font on three or more modules, the 7 dot font below
const pick = () => (state.w >= 3 * 28 ? fonts.flip16 : fonts.flip7);
const sanitize = (s) =>
  [...s].filter((c) => !/\p{C}/u.test(c)).map((c) => (c === ' ' || has(fonts.flip7, c.codePointAt(0)) ? c : '?')).join('');

// ---- modes ----
//
// Every mode renders into state.frame from `now` on, like the firmware's
// engine task does.  The step rates are limited by the flip speed in
// practice: the loop at the end blocks as long as the real controller would.

const STEP = 40; // ms per pixel, 25 px/s
// The modes the simulated firmware was built with; FLIPDOT_MOCK_MODES=life,pong
// or a name this UI does not know shows how the UI copes with both.
const MODES = (process.env.FLIPDOT_MOCK_MODES || 'ticker,canvas,life,pong,schedule,clock').split(',').map((m) => m.trim()).filter(Boolean);

const ticker = { text: '', start: Date.now() + 500, width: 0 };
function tickerSet(text, now = Date.now()) {
  ticker.text = sanitize(text) || 'FLIPDOT';
  ticker.width = measure(pick(), ticker.text);
  ticker.start = now + 500;
}
tickerSet('FLIPDOT  http://flipdot-km.local  telnet flipdot-km');
function tickerDraw(f, now) {
  const elapsed = now - ticker.start;
  if (elapsed <= 0) return;
  const font = pick(); // 16 dots on three or more modules, 7 dots below
  const x = state.w - Math.floor(elapsed / STEP);
  if (x + ticker.width < 0) ticker.start = now + 2000; // fully scrolled out: pause
  else drawText(f, font, x, Math.floor((16 - font.height) / 2), ticker.text);
}

const life = { grid: null, running: true, rule: 0, speed: 10, wrap: true, gen: 0, pop: 0, next: 0, stuck: 0 };
const LIFE_RULES = ['conway', 'highlife', 'daynight', 'seeds', 'maze'];
const RULES = [
  [0x008, 0x00c],
  [0x048, 0x00c],
  [0x1f0, 0x1f8],
  [0x004, 0x000],
  [0x008, 0x03e],
];
function randomGrid() {
  const g = new Uint8Array(state.w * 16);
  for (let i = 0; i < g.length; i++) g[i] = Math.random() < 0.25 ? 1 : 0;
  life.gen = 0;
  life.stuck = 0;
  return g;
}
function lifeStep() {
  const { w } = state;
  const [birth, survive] = RULES[life.rule];
  const next = new Uint8Array(w * 16);
  let pop = 0;
  for (let x = 0; x < w; x++) {
    for (let y = 0; y < 16; y++) {
      let n = 0;
      for (let dx = -1; dx <= 1; dx++)
        for (let dy = -1; dy <= 1; dy++) {
          if (!dx && !dy) continue;
          let xx = x + dx;
          let yy = y + dy;
          if (life.wrap) {
            xx = (xx + w) % w;
            yy = (yy + 16) % 16;
          } else if (xx < 0 || xx >= w || yy < 0 || yy >= 16) continue;
          n += life.grid[xx * 16 + yy];
        }
      const alive = life.grid[x * 16 + y];
      const v = alive ? (survive >> n) & 1 : (birth >> n) & 1;
      next[x * 16 + y] = v;
      pop += v;
    }
  }
  const unchanged = same(next, life.grid);
  life.grid = next;
  life.pop = pop;
  life.gen++;
  life.stuck = pop === 0 || unchanged ? life.stuck + 1 : 0;
  if (life.stuck > 45) life.grid = randomGrid();
}

// pong, a port of firmware/main/engine/pong.cpp.  A side that nobody joined
// is steered by the CPU; `session` is the WebSocket that joined the side.
const BASE_SPEED = [40, 55, 75];
const MAX_SPEED = [110, 150, 200];
const PADDLE_HEIGHT = [3, 4, 6];
const PADDLE_SPEED = 45;
const CPU_SPEED = [22, 32, 46];
const CPU_ALERT = [0.45, 0.7, 1.0];
const PONG_SPEEDS = ['slow', 'normal', 'fast'];
const PONG_PADDLES = ['short', 'normal', 'long'];
const PONG_CPUS = ['easy', 'normal', 'hard'];
const BALL = 2;
const LEFT_X = 2;
const SERVE_DELAY = 1200;
const MANUAL = 3000;
const pong = {
  left: { session: null, y: 6, dir: 0, score: 0, manual: 0 },
  right: { session: null, y: 6, dir: 0, score: 0, manual: 0 },
  x: 0,
  y: 0,
  vx: 0,
  vy: 0,
  visible: false,
  serving: true,
  serveAt: 0,
  last: 0,
  speed: 1,
  paddle: 1,
  scoreTo: 7,
  cpu: 1,
  paused: false,
  // the field of a single module is a quarter of four: scale the speeds so
  // the ball needs about the same time to cross, but never slower than a crawl
  scale() {
    return Math.max(0.55, Math.min(1, state.w / 112));
  },
  paddleHeight() {
    return PADDLE_HEIGHT[this.paddle];
  },
  resetBall(direction) {
    this.x = state.w / 2 - BALL / 2;
    this.y = 1 + Math.floor(Math.random() * (16 - BALL - 2));
    const speed = BASE_SPEED[this.speed] * this.scale();
    const a = [-0.6, -0.25, 0.25, 0.6][Math.floor(Math.random() * 4)];
    this.vx = speed * (1 - Math.abs(a)) * direction;
    this.vy = speed * a;
    this.visible = false;
    this.serving = true;
    this.serveAt = Date.now() + SERVE_DELAY;
  },
  score(side) {
    (side === 0 ? this.left : this.right).score++;
    if (this.scoreTo > 0 && (this.left.score >= this.scoreTo || this.right.score >= this.scoreTo)) {
      this.left.score = this.right.score = 0; // match over: start a new one
    }
    this.resetBall(side === 0 ? -1 : 1); // the loser serves
  },
  step(dt, now) {
    this.movePaddle(this.left, dt, now, -1);
    this.movePaddle(this.right, dt, now, 1);
    if (this.paused) return;
    if (this.serving) {
      if (now >= this.serveAt) {
        this.serving = false;
        this.visible = true;
      } else return;
    }
    // sub-steps keep the ball from tunnelling through a paddle
    const steps = Math.floor(dt / 0.004) + 1;
    const h = dt / steps;
    for (let i = 0; i < steps; i++) {
      this.x += this.vx * h;
      this.y += this.vy * h;
      if (this.y < 0) {
        this.y = -this.y;
        this.vy = -this.vy;
      }
      if (this.y > 16 - BALL) {
        this.y = 2 * (16 - BALL) - this.y;
        this.vy = -this.vy;
      }
      const prevX = this.x - this.vx * h;
      const leftFace = LEFT_X + 1;
      const rightFace = state.w - 1 - LEFT_X - 1;
      const hits = (s) => this.y + BALL > s.y && this.y < s.y + this.paddleHeight();
      if (this.vx < 0 && this.x <= leftFace && prevX >= leftFace && hits(this.left)) this.bounce(this.left, 1, leftFace);
      if (this.vx > 0 && this.x + BALL >= rightFace && prevX + BALL <= rightFace && hits(this.right)) this.bounce(this.right, -1, rightFace - BALL);
      if (this.x + BALL < -2) return this.score(1);
      if (this.x > state.w + 2) return this.score(0);
    }
  },
  movePaddle(side, dt, now, approach) {
    const cpu = !side.session && side.manual <= now;
    const maxMove = (cpu ? CPU_SPEED[this.cpu] : PADDLE_SPEED) * this.scale() * dt;
    let target;
    if (cpu) {
      // wait near the middle, go for the ball when it comes close enough
      let center = (16 - this.paddleHeight()) / 2;
      const distance = approach * this.vx > 0 ? (approach > 0 ? state.w - this.x : this.x) : state.w;
      if (distance <= CPU_ALERT[this.cpu] * state.w) center = this.y + BALL / 2 - this.paddleHeight() / 2;
      target = center;
    } else target = side.y + side.dir * 1000; // follow the player's wish
    const diff = target - side.y;
    if (Math.abs(diff) <= maxMove) side.y = target;
    else side.y += diff > 0 ? maxMove : -maxMove;
    side.y = Math.max(0, Math.min(16 - this.paddleHeight(), side.y));
  },
  bounce(side, direction, x) {
    const offset = Math.max(-1, Math.min(1, (this.y + BALL / 2 - (side.y + this.paddleHeight() / 2)) / (this.paddleHeight() / 2 + BALL / 2)));
    let speed = Math.hypot(this.vx, this.vy) + 4 * this.scale();
    speed = Math.min(speed, MAX_SPEED[this.speed] * this.scale());
    const angle = offset * 0.9; // up to ~64 degrees
    this.vx = speed * Math.cos(angle) * direction;
    this.vy = speed * Math.sin(angle);
    this.x = x;
  },
  reset() {
    this.left.score = this.right.score = 0;
    this.left.y = this.right.y = (16 - this.paddleHeight()) / 2;
    this.resetBall(Math.random() < 0.5 ? -1 : 1);
  },
  draw(f) {
    for (let y = 0; y < this.paddleHeight(); y++) {
      set(f, LEFT_X, Math.floor(this.left.y + 0.5) + y, 1);
      set(f, state.w - 1 - LEFT_X, Math.floor(this.right.y + 0.5) + y, 1);
    }
    for (let y = 0; y < 16; y += 2) set(f, state.w >> 1, y, 1); // the net
    // big digits on a wide field, small ones where they would cover it
    const digits = state.w >= 3 * 28 ? fonts.digits10 : fonts.digits6;
    drawCentred(f, digits, Math.floor((16 - digits.height) / 2), `${this.left.score} ${this.right.score}`);
    const bx = Math.floor(this.x + 0.5);
    const by = Math.floor(this.y + 0.5);
    if (this.visible && !this.paused) for (let dx = 0; dx < BALL; dx++) for (let dy = 0; dy < BALL; dy++) set(f, bx + dx, by + dy, 1);
    else if (this.paused) for (let dx = 0; dx < 2; dx++) for (let dy = 0; dy < 2; dy++) set(f, bx + dx, by + dy, 1); // "II" where the ball waits
  },
};
function pongJoin(side, session) {
  const s = side === 'right' ? pong.right : pong.left;
  if (!s.session) s.session = session;
}
function pongLeave(side, session) {
  const s = side === 'right' ? pong.right : side === 'left' ? pong.left : null;
  const all = !s ? [pong.left, pong.right] : [s];
  for (const p of all) if (!p.session || p.session === session) p.session = null;
}
function pongDir(side, dir, session, now) {
  const s = side === 'right' ? pong.right : pong.left;
  // the owner steers; while nobody joined, anybody may (the CPU steps aside for a moment)
  if (!s.session || s.session === session) {
    s.dir = dir;
    s.manual = now + MANUAL;
  }
}
function pongOption(key, value) {
  if (key === 'speed') pong.speed = Math.max(0, PONG_SPEEDS.indexOf(value));
  else if (key === 'paddle') pong.paddle = Math.max(0, PONG_PADDLES.indexOf(value));
  else if (key === 'cpu') pong.cpu = Math.max(0, PONG_CPUS.indexOf(value));
  else if (key === 'score') pong.scoreTo = Math.max(0, Math.min(99, Number(value) || 0));
  else if (key === 'pause') pong.paused = true;
  else if (key === 'resume') pong.paused = false;
  pong.left.y = Math.max(0, Math.min(16 - pong.paddleHeight(), pong.left.y));
  pong.right.y = Math.max(0, Math.min(16 - pong.paddleHeight(), pong.right.y));
}
pong.reset();

// ---- time zone: POSIX TZ strings, as the firmware's newlib understands them ----

function parseTz(tz) {
  const m = /^([A-Za-z]+)(-?\d+)(?:([A-Za-z]+)(-?\d+)?)?(?:,(M\d{1,2}\.\d\.\d|J?\d+)(?:\/([\d-]+))?,(M\d{1,2}\.\d\.\d|J?\d+)(?:\/([\d-]+))?)?$/.exec(String(tz || '').trim());
  if (!m) return null;
  const std = -Number(m[2]) * 3600e3; // POSIX counts west positive
  return {
    std,
    dst: m[3] ? (m[4] !== undefined ? -Number(m[4]) * 3600e3 : std + 3600e3) : std,
    hasDst: !!m[3],
    start: m[5],
    startTime: m[6] !== undefined ? Number(m[6]) * 3600e3 : 7200e3,
    end: m[7],
    endTime: m[8] !== undefined ? Number(m[8]) * 3600e3 : 7200e3,
  };
}
// UTC time of a switch in `year`; the rule's clock is the local time before it
function ruleUtc(rule, year, before) {
  let day;
  if (rule[0] === 'M') {
    const [mm, ww, dd] = rule.slice(1).split('.').map(Number);
    const leap = new Date(year, 1, 29).getMonth() === 1;
    let date = 1 + ((dd - new Date(Date.UTC(year, mm - 1, 1)).getUTCDay() + 7) % 7) + 7 * (ww - 1);
    if (date > new Date(Date.UTC(year, mm, 0)).getUTCDate()) date -= 7; // week 5 = the last one
    day = Math.round((Date.UTC(year, mm - 1, date) - Date.UTC(year, 0, 1)) / 86400e3);
  } else if (rule[0] === 'J') day = Number(rule.slice(1)) - 1; // never counts Feb 29, good enough here
  else day = Number(rule);
  return Date.UTC(year, 0, 1) + day * 86400e3 + before;
}
function tzOffset(tz, t) {
  if (!tz || !tz.hasDst) return tz ? tz.std : 0;
  const y = new Date(t).getUTCFullYear();
  const start = ruleUtc(tz.start, y, tz.startTime - tz.std);
  const end = ruleUtc(tz.end, y, tz.endTime - tz.dst);
  const inDst = start < end ? t >= start && t < end : !(t >= end && t < start);
  return inDst ? tz.dst : tz.std;
}
function tzParts(t) {
  const d = new Date(t + tzOffset(zone, t));
  return { h: d.getUTCHours(), m: d.getUTCMinutes(), s: d.getUTCSeconds() };
}
function hhmm(t) {
  const p = tzParts(t);
  return `${String(p.h).padStart(2, '0')}:${String(p.m).padStart(2, '0')}`;
}
let zone = parseTz(settings.timezone);

// ---- schedule: what runs now and what comes next, a port of engine/schedule.cpp ----
//
//   one module    one line per talk scrolls by: "NOW 11:00 Saal 1: Title"
//   two or more   two lines of the 7 dot font per talk, when and where above
//                 the title; a line that fits stays, a longer one scrolls

const SCHED_LEAD = 400;
const SCHED_PAUSE = 1200;
const SCHED_HOLD = 6000;
const scheduleTalks = () => {
  const now = Date.now();
  const at = (min) => now + min * 60000;
  return [
    { id: 'a1', name: 'Flipdot-Displays: Eine Liebesgeschichte', room: 'Saal 1', start: new Date(at(-10)).toISOString(), end: new Date(at(50)).toISOString(), now: true },
    { id: 'a2', name: 'Hacking the ESP32 RS485 chain', room: 'Worksheap', start: new Date(at(45)).toISOString(), end: new Date(at(105)).toISOString(), now: false },
    { id: 'a3', name: 'Chaos West opening', room: 'Chaos West', start: new Date(at(130)).toISOString(), end: new Date(at(190)).toISOString(), now: false },
    { id: 'a4', name: 'Lightning talks: LEDs, Pong und Fallblatt', room: 'Saal 2', start: new Date(at(200)).toISOString(), end: new Date(at(230)).toISOString(), now: false },
  ];
};
const schedule = {
  entries: [],
  index: 0,
  start: 0,
  duration: 0,
  scroll: 0,
  line: '',
  compose() {
    this.entries = scheduleTalks().map((t) => ({
      top: sanitize(`${t.now ? 'NOW' : 'NEXT'} ${hhmm(Date.parse(t.start))}${t.room ? ' ' + t.room : ''}`),
      title: sanitize(t.name),
    }));
  },
  // how long the current entry stays on the display
  measure() {
    const e = this.entries[this.index % this.entries.length];
    if (state.w < 2 * 28) {
      this.line = e.top === 'FAHRPLAN' ? e.title : `${e.top}: ${e.title}`;
      this.scroll = (state.w + measure(fonts.flip7, this.line)) * STEP;
      this.duration = SCHED_LEAD + this.scroll;
    } else {
      const longest = Math.max(measure(fonts.flip7, e.top), measure(fonts.flip7, e.title));
      this.scroll = longest <= state.w ? 0 : (state.w + longest) * STEP;
      this.duration = SCHED_LEAD + (this.scroll || SCHED_HOLD);
    }
  },
  enter(now) {
    this.compose();
    this.index = 0;
    this.start = now + SCHED_LEAD;
    this.measure();
  },
  draw(f, now) {
    const elapsed = now - this.start;
    if (elapsed <= 0) return false;
    if (elapsed >= this.duration) {
      // shown long enough: next talk after a short pause
      this.index = (this.index + 1) % this.entries.length;
      this.start = now + SCHED_PAUSE;
      this.measure();
      return false;
    }
    const pass = elapsed - SCHED_LEAD;
    const e = this.entries[this.index % this.entries.length];
    if (state.w < 2 * 28) {
      if (pass < 0) return true;
      drawText(f, fonts.flip7, state.w - Math.floor(pass / STEP), Math.floor((16 - 7) / 2), this.line);
      return true;
    }
    let moving = false;
    for (const [s, y] of [[e.top, 1], [e.title, 16 - 7 - 1]]) {
      const w = measure(fonts.flip7, s);
      if (!w) continue;
      if (w <= state.w) {
        if (pass >= 0) drawCentred(f, fonts.flip7, y, s); // centred when it fits
      } else {
        moving = true; // otherwise it crosses the display in `scroll` ms, however long it is
        if (pass >= 0) drawText(f, fonts.flip7, state.w - Math.floor((pass * (state.w + w)) / this.scroll), y, s);
      }
    }
    return moving;
  },
};

// ---- clock: a split-flap clock, a port of engine/clock.cpp ----
//
// Every digit is a flap that turns through the cards between the old and the
// new value, one card per step; all changing digits turn at once and stop
// when they reach their value.
const CARDS = 11; // 0..9 plus a blank card (for the leading hour in 12 h mode)
const BLANK = 10;
const clock = {
  shown: [0, 0, 0, 0, 0, 0],
  target: [0, 0, 0, 0, 0, 0],
  hours12: false,
  delay: 40,
  direction: 0, // 0 = up, 1 = down
  synced: true,
  lastStep: 0,
  lastSecond: -1,
  pm: false,
  get seconds() {
    return state.w >= 6 * 28;
  },
  get digits() {
    return this.seconds ? 6 : 4;
  },
  get font() {
    return state.w >= 2 * 28 ? fonts.digits10 : fonts.digits6;
  },
  // spread the digits over about two thirds of the display
  layout() {
    const n = this.digits + (this.seconds ? 2 : 1);
    const cell = glyph(this.font, 48).width;
    const gap = Math.max(0, Math.min(10, Math.floor((Math.floor((state.w * 2) / 3) - n * cell) / (n - 1))));
    return { cell, gap, width: n * cell + (n - 1) * gap + (this.seconds ? 2 : 1) };
  },
  enter(now) {
    this.lastStep = now;
    this.lastSecond = -1;
    for (let i = 0; i < 6; i++) this.shown[i] = Math.floor(Math.random() * CARDS); // the flaps start on random cards
    this.readTime();
  },
  readTime() {
    const p = tzParts(Date.now());
    let h = p.h;
    this.pm = h >= 12;
    if (this.hours12) {
      h %= 12;
      if (h === 0) h = 12;
    }
    this.target[0] = this.hours12 && h < 10 ? BLANK : Math.floor(h / 10);
    this.target[1] = h % 10;
    this.target[2] = Math.floor(p.m / 10);
    this.target[3] = p.m % 10;
    if (this.seconds) {
      this.target[4] = Math.floor(p.s / 10);
      this.target[5] = p.s % 10;
    }
  },
  turning() {
    for (let i = 0; i < this.digits; i++) if (this.shown[i] !== this.target[i]) return true;
    return false;
  },
  turn() {
    for (let i = 0; i < this.digits; i++) {
      if (this.shown[i] === this.target[i]) continue;
      let card = this.shown[i] + (this.direction ? -1 : 1);
      if (card < 0) card = CARDS - 1;
      if (card >= CARDS) card = 0;
      this.shown[i] = card;
    }
    this.lastStep = Date.now();
  },
  draw(f) {
    const y = Math.floor((16 - this.font.height) / 2);
    if (!this.synced) return drawCentred(f, this.font, y, this.seconds ? '--:--:--' : '--:--');
    const { cell, gap, width } = this.layout();
    const ampm = state.w >= 2 * 28 && this.hours12;
    const ampmW = ampm ? measure(fonts.flip7, 'PM') + 3 : 0;
    let x = Math.floor((state.w - width - ampmW) / 2);
    for (let i = 0; i < this.digits; i++) {
      if (i === 2 || i === 4) {
        drawText(f, this.font, x, y, ':', 0);
        x += cell + gap + 1;
      }
      if (this.shown[i] !== BLANK) drawText(f, this.font, x, y, String(this.shown[i]), 0);
      x += cell + gap;
    }
    if (ampm) drawText(f, fonts.flip7, x + 2, 1, this.pm ? 'PM' : 'AM');
  },
  tick(f, now) {
    const sec = Math.floor(Date.now() / 1000);
    if (sec !== this.lastSecond) {
      this.lastSecond = sec;
      this.readTime();
    }
    if (this.turning() && now - this.lastStep >= this.delay) this.turn();
    this.draw(f);
  },
};

// ---- the engine: mode switches, idle timeout and rendering ----

let lastInteraction = Date.now();
function setMode(mode, now = Date.now()) {
  if (!MODES.includes(mode)) return false;
  if (mode === state.mode) return true;
  state.mode = mode;
  if (mode === 'pong') pong.last = now;
  if (mode === 'schedule') schedule.enter(now);
  if (mode === 'clock') clock.enter(now);
  if (mode === 'ticker' && ticker.start < now) ticker.start = now + 500;
  return true;
}
function idle(now) {
  // after the idle timeout the display goes back to the default mode
  if (!(settings.idle_timeout > 0)) return;
  if (now - lastInteraction < settings.idle_timeout * 1000) return;
  if (state.mode !== 'ticker' && state.mode !== 'canvas' && !(state.mode === 'pong' && !pong.left.session && !pong.right.session)) return;
  if (setMode(settings.default_mode, now)) {
    lastInteraction = now;
    if (settings.default_mode === 'ticker') tickerSet('', now);
  }
}
function render(now) {
  const f = state.frame;
  f.fill(0);
  switch (state.mode) {
    case 'ticker':
      tickerDraw(f, now);
      break;
    case 'canvas':
      f.set(canvas);
      break;
    case 'life':
      if (life.running && now >= life.next) {
        lifeStep();
        life.next = now + 1000 / life.speed;
      }
      for (let i = 0; i < life.grid.length; i++) if (life.grid[i]) f[i >> 3] |= 1 << (i & 7);
      break;
    case 'pong': {
      const dt = Math.min(0.1, (now - pong.last) / 1000);
      pong.last = now;
      pong.step(dt, now);
      pong.draw(f);
      break;
    }
    case 'schedule':
      schedule.draw(f, now);
      break;
    case 'clock':
      clock.tick(f, now);
      break;
    default:
      break;
  }
}

// ---- the engine loop: push every frame that reaches the panel ----

const wss = new WebSocketServer({ noServer: true });
function pushFrame() {
  if (same(state.frame, state.shown)) return;
  state.shown.set(state.frame);
  const data = Buffer.from(state.frame);
  for (const c of wss.clients) if (c.readyState === 1) c.send(data);
}
const nodes = () =>
  Array.from({ length: layout.boards }, (_, i) => ({
    addr: i + 1,
    // with three or more boards the last one is "offline", to show the state in the UI
    online: !(layout.boards >= 3 && i === layout.boards - 1),
  }));
function statusJson() {
  return {
    version: VERSION,
    uptime: Math.round(process.uptime()),
    mode: state.mode,
    modes: MODES,
    hostname,
    ip: '10.0.0.5',
    free_heap: 150000,
    fps: state.fps,
    wifi: { ssid: 'camp', enabled: true, connected: true, rssi: -60, ap: false },
    nodes: nodes(),
    clients: wss.clients.size,
    display: {
      topology: layout.rs485 ? 'rs485' : 'module',
      panels: layout.panels,
      boards: layout.boards,
      board: layout.board,
      width: state.w,
      height: 16,
      panel_w: 28,
      transition: settings.transition,
      flip_speed: settings.flip_speed,
    },
    led: { r: led.r, g: led.g, b: led.b, fade: led.fade, count: led.count, type: led.type },
  };
}
function stateJson() {
  const now = Date.now();
  const side = (s) => ({ y: Math.round(s.y), score: s.score, dir: s.dir, player: s.session ? 'web' : s.manual > now ? null : 'cpu', joined: !!s.session });
  return {
    t: 'state',
    mode: state.mode,
    gen: life.gen,
    pop: life.pop,
    fps: state.fps,
    life: state.mode === 'life' ? { running: life.running, rule: LIFE_RULES[life.rule], speed: life.speed, wrap: life.wrap } : null,
    pong:
      state.mode === 'pong'
        ? {
            ball: [pong.x, pong.y],
            left: side(pong.left),
            right: side(pong.right),
            serving: pong.serving,
            options: { speed: PONG_SPEEDS[pong.speed], paddle: PONG_PADDLES[pong.paddle], score: pong.scoreTo, cpu: PONG_CPUS[pong.cpu], paused: pong.paused },
          }
        : null,
    clock:
      state.mode === 'clock'
        ? { hours12: clock.hours12, delay: clock.delay, direction: clock.direction ? 'down' : 'up', synced: clock.synced }
        : null,
    nodes: nodes(),
    clients: wss.clients.size,
  };
}
function settingsJson(secrets) {
  return {
    ...settings,
    schedule: { ...settings.schedule, token: secrets ? settings.schedule.token : '' },
    secrets: !!secrets,
    reboot_needed: rebootNeeded() || ledDiffers(),
  };
}

// ---- the shell, as net/shell.cpp ----

function pongStatus() {
  return `pong ${pong.left.score}:${pong.right.score}, left ${pong.left.session ? 'human' : 'cpu'}, right ${pong.right.session ? 'human' : 'cpu'}${pong.paused ? ', paused' : ''}\nball ${PONG_SPEEDS[pong.speed]}, paddle ${PONG_PADDLES[pong.paddle]}, cpu ${PONG_CPUS[pong.cpu]}, ${pong.scoreTo > 0 ? 'first to ' + pong.scoreTo : 'endless'}\n`;
}
function clockStatus() {
  return `clock ${clock.hours12 ? '12h' : '24h'}, ${clock.delay} ms per card, turning ${clock.direction ? 'down' : 'up'}${clock.synced ? '' : ', time not synchronised'}\n`;
}
const FADES = ['immediate', 'linear-slow', 'linear-medium', 'linear-quick', 'slide-slow', 'slide-medium', 'slide-quick'];
function runCommand(line, session = null) {
  const now = Date.now();
  const args = line.trim().split(/\s+/);
  const cmd = (args.shift() || '').toLowerCase();
  const num = (v) => Number(v);
  const ok = 'ok\n';
  switch (cmd) {
    case '':
      return '\n';
    case 'help':
      return 'help | status | whoami | reboot\nmode ticker|canvas|life|pong|schedule|clock   text <message>\ndraw <x> <y> <0|1>   draw clear|fill|invert|random\nlife pause|play|clear|random   life rule conway|highlife|daynight|seeds|maze   life speed <1-30>   life wrap on|off\npong join left|right   pong up|down|stop [left|right]   pong leave   pong reset\npong speed slow|normal|fast   paddle short|normal|long   cpu easy|normal|hard   score <0-99>   pause|resume\nclock 12h|24h   clock delay <10-250 ms>   clock up|down\nfahrplan [refresh|url <url>|token <token>|lookahead <min>]\npanels <1-8>   chain <boards 1-8> [addr] | chain off   led type ws2812|ws2811|sk6812w   led count <1-300>   (reboot to apply)\nled <r> <g> <b>   led fade immediate|linear-slow|...\nspeed <px/s>   transition ltr|rtl|random|down|up   default <mode>   hostname <name>   timezone [POSIX TZ]\nwifi   wifi ssid <ssid>   wifi pass <password>   wifi on|off\n';
    case 'status':
      return `flipdot-brose ${VERSION}, mode ${state.mode}, ${state.w} x 16 px\ndisplay ${layout.rs485 ? `rs485 chain, board ${layout.board} of ${layout.boards}` : `module chain, ${layout.panels} panel(s)`}, ${state.w} px${rebootNeeded() || ledDiffers() ? ', saved settings need a reboot' : ''}\nleds ${led.count} x ${led.type}\n`;
    case 'whoami':
      return `flipdot-brose ${VERSION}\n`;
    case 'reboot': {
      setTimeout(() => {
        applyLayout();
        led.count = settings.led_count;
        led.type = settings.led_type;
        hostname = settings.hostname;
        zone = parseTz(settings.timezone) || { std: 0, dst: 0, hasDst: false };
        for (const c of wss.clients) c.close(); // the UI reconnects and gets a new hello
      }, 200);
      return 'rebooting\n';
    }
    case 'mode':
      if (!args[0]) return `mode ${state.mode}\n`;
      return setMode(args[0], now) ? `mode ${state.mode}\n` : 'ERR: unknown mode\n';
    case 'text':
    case 'ticker':
      tickerSet(args.join(' '), now);
      state.mode = 'ticker';
      return 'ticker set\n';
    case 'draw':
      if (args[0] && args[1] && args[2] !== undefined) {
        set(canvas, +args[0], +args[1], +args[2]);
        state.mode = 'canvas';
        return ok;
      }
      if (args[0] === 'clear') canvas.fill(0);
      else if (args[0] === 'fill') canvas.fill(255);
      else if (args[0] === 'invert') for (let i = 0; i < canvas.length; i++) canvas[i] ^= 255;
      else if (args[0] === 'random') for (let i = 0; i < canvas.length; i++) canvas[i] = (Math.random() * 256) | 0;
      else return 'ERR: draw <x> <y> <0|1> | draw clear|fill|invert|random\n';
      state.mode = 'canvas';
      return ok;
    case 'life': {
      const a = args[0];
      if (a === 'pause') life.running = false;
      else if (a === 'play') life.running = true;
      else if (a === 'clear') life.grid.fill(0);
      else if (a === 'random') life.grid = randomGrid();
      else if (a === 'rule' && LIFE_RULES.includes(args[1])) {
        life.rule = LIFE_RULES.indexOf(args[1]);
        state.mode = 'life';
        return `rule ${args[1]}\n`;
      } else if (a === 'speed' && num(args[1]) >= 1 && num(args[1]) <= 30) life.speed = num(args[1]);
      else if (a === 'wrap') life.wrap = args[1] === 'on';
      else return 'ERR: unknown life command\n';
      return ok;
    }
    case 'pong': {
      const a = args[0];
      const side = args[1] === 'right' ? 'right' : 'left';
      if (a === 'join' && ['left', 'right'].includes(args[1])) {
        const s = args[1] === 'right' ? pong.right : pong.left;
        if (s.session && session === null) return 'ERR: side is taken\n';
        pongJoin(args[1], session || 1);
        state.mode = 'pong';
        return `joined ${args[1]} (pong up|down|stop)\n`;
      }
      if (a === 'leave') {
        pongLeave(args[1], session);
        return 'left the game\n';
      }
      if (a === 'reset') pong.reset();
      else if (a === 'pause') pong.paused = true;
      else if (a === 'resume') pong.paused = false;
      else if (['speed', 'paddle', 'cpu', 'score'].includes(a)) pongOption(a, args[1]);
      else if (['up', 'down', 'stop'].includes(a)) {
        pongLeave('', session);
        pongDir(side, a === 'up' ? -1 : a === 'down' ? 1 : 0, session, now);
        if (session === null) {
          pong.left.dir = pong.right.dir = a === 'up' ? -1 : a === 'down' ? 1 : 0;
          pong.left.manual = pong.right.manual = now + MANUAL;
        }
        return ok;
      } else return pongStatus();
      return ok;
    }
    case 'clock': {
      const a = args[0];
      if (a === '12h' || a === '24h') clock.hours12 = a === '12h';
      else if (a === 'delay' && num(args[1]) >= 10 && num(args[1]) <= 250) clock.delay = num(args[1]);
      else if (a === 'up' || a === 'down') clock.direction = a === 'down' ? 1 : 0;
      else return clockStatus();
      state.mode = 'clock';
      clock.lastSecond = -1;
      return ok;
    }
    case 'fahrplan':
      return 'fahrplan: ok, fetched 12 s ago, 4 talks in the next 45 minutes\n';
    case 'debug':
      return JSON.stringify({ now, w: state.w, mode: state.mode, index: schedule.index, since: now - schedule.start, duration: schedule.duration, scroll: schedule.scroll, entries: schedule.entries }) + '\n';
    case 'panels':
      settings.topology = 'module';
      settings.panels = Math.min(8, Math.max(1, num(args[0]) || 4));
      return 'saved, reboot to apply\n';
    case 'chain':
      if (args[0] === 'off') {
        settings.topology = 'module';
        return 'saved, reboot to apply\n';
      }
      settings.topology = 'rs485';
      settings.chain.count = Math.min(8, Math.max(1, num(args[0]) || 1));
      settings.chain.addr = Math.min(settings.chain.count, Math.max(1, num(args[1]) || 1));
      return 'saved, reboot to apply\n';
    case 'led': {
      const a = args[0];
      if (a === 'type' && LED_TYPES.includes(args[1])) settings.led_type = args[1];
      else if (a === 'count') settings.led_count = Math.min(300, Math.max(1, num(args[1]) || 36));
      else if (a === 'fade' && FADES.includes(args[1])) led.fade = args[1];
      else if (a === undefined) return `leds ${led.count} x ${led.type}, rgb(${led.r},${led.g},${led.b}), fade ${led.fade}\n`;
      else if ([args[0], args[1], args[2]].every((v) => v !== undefined && num(v) >= 0 && num(v) <= 255)) {
        [led.r, led.g, led.b] = [num(args[0]), num(args[1]), num(args[2])];
        return `leds rgb(${led.r},${led.g},${led.b})\n`;
      } else return 'ERR: led <r> <g> <b> | led fade <mode> | led type <type> | led count <n>\n';
      return a === 'fade' ? ok : 'saved, reboot to apply\n';
    }
    case 'speed':
      if (!(num(args[0]) >= 10)) return 'ERR: speed <pixels per second>\n';
      settings.flip_speed = num(args[0]);
      return `speed ${settings.flip_speed}\n`;
    case 'transition':
      if (!['ltr', 'rtl', 'random', 'down', 'up'].includes(args[0])) return 'ERR: transition ltr|rtl|random|down|up\n';
      settings.transition = args[0];
      return `transition ${args[0]}\n`;
    case 'default':
      if (!MODES.includes(args[0])) return 'ERR: default ticker|canvas|life|pong|schedule|clock\n';
      settings.default_mode = args[0];
      return `default mode ${args[0]}\n`;
    case 'hostname':
      if (!args[0] || args[0].length > 31) return 'ERR: hostname <name>\n';
      settings.hostname = args[0];
      return 'saved, reboot to apply\n';
    case 'timezone':
      if (!args[0]) return `timezone ${settings.timezone}\n`;
      if (!parseTz(args[0]) && args[0] !== 'UTC0') return 'ERR: timezone <POSIX TZ, e.g. CET-1CEST,M3.5.0,M10.5.0/3>\n';
      settings.timezone = args[0];
      zone = parseTz(args[0]);
      clock.lastSecond = -1;
      return `timezone ${settings.timezone}\n`;
    case 'wifi':
      return 'wifi station, connected, ssid camp, ip 10.0.0.5\n';
    default:
      return "ERR: unknown command, try 'help'\n";
  }
}

// ---- WebSocket: frames out, commands in ----

wss.on('connection', (ws) => {
  ws.send(JSON.stringify({ t: 'hello', w: state.w, h: 16, nodes: layout.boards, board: layout.board, boards: layout.boards, panels_per_node: layout.panels, panel_w: 28, version: VERSION, modes: MODES }));
  ws.send(Buffer.from(state.frame));
  ws.on('message', (data) => {
    let m;
    try {
      m = JSON.parse(data.toString());
    } catch {
      return;
    }
    lastInteraction = Date.now();
    switch (m.t) {
      case 'cmd': {
        const reply = runCommand(String(m.line ?? ''), ws);
        ws.send(JSON.stringify({ t: 'reply', id: m.id ?? 0, text: reply }));
        break;
      }
      case 'mode':
        setMode(m.mode);
        break;
      case 'text':
        tickerSet(String(m.text ?? ''));
        state.mode = 'ticker';
        break;
      case 'draw':
        for (const [x, y, v] of m.pts ?? []) set(canvas, x, y, v);
        state.mode = 'canvas';
        break;
      case 'canvas': {
        const a = m.action;
        if (a === 'clear') canvas.fill(0);
        else if (a === 'fill') canvas.fill(255);
        else if (a === 'invert') for (let i = 0; i < canvas.length; i++) canvas[i] ^= 255;
        else if (a === 'random') for (let i = 0; i < canvas.length; i++) canvas[i] = (Math.random() * 256) | 0;
        state.mode = 'canvas';
        break;
      }
      case 'life': {
        const cmd = m.action ? `life ${m.action}` : m.rule ? `life rule ${m.rule}` : m.speed ? `life speed ${m.speed}` : 'wrap' in m ? `life wrap ${m.wrap ? 'on' : 'off'}` : null;
        if (cmd) runCommand(cmd, ws);
        else if (Array.isArray(m.tap)) {
          life.grid[m.tap[0] * 16 + m.tap[1]] ^= 1;
          life.stuck = 0;
        }
        break;
      }
      case 'pong': {
        if (m.join && ['left', 'right'].includes(m.join)) {
          pongJoin(m.join, ws);
          setMode('pong');
        } else if (m.dir && typeof m.dir === 'object') pongDir(m.dir.side, Math.max(-1, Math.min(1, Number(m.dir.dir) || 0)), ws, Date.now());
        else if (m.leave && ['left', 'right'].includes(m.leave)) pongLeave(m.leave, ws);
        else if (m.action === 'reset') pong.reset();
        else if (m.action === 'pause') pongOption('pause');
        else if (m.action === 'resume') pongOption('resume');
        else if (m.options && typeof m.options === 'object') for (const [k, v] of Object.entries(m.options)) pongOption(k, v);
        break;
      }
      case 'clock':
        if (m.options && typeof m.options === 'object') {
          const o = m.options;
          if (typeof o.hours12 === 'boolean') clock.hours12 = o.hours12;
          if (Number.isFinite(o.delay)) clock.delay = Math.max(10, Math.min(250, o.delay));
          if (typeof o.direction === 'string') clock.direction = o.direction.toLowerCase() === 'down' ? 1 : 0;
          clock.lastSecond = -1;
        }
        break;
      case 'led':
        if ([m.r, m.g, m.b].every((v) => Number.isFinite(v))) [led.r, led.g, led.b] = [m.r, m.g, m.b];
        if (FADES.includes(m.fade)) led.fade = m.fade;
        ws.send(JSON.stringify({ t: 'log', text: `leds rgb(${led.r},${led.g},${led.b}), ${led.count} x ${led.type}, fade ${led.fade}` }));
        break;
      default:
        break;
    }
  });
  ws.on('close', () => {
    // the session is gone: free its paddles
    pongLeave('', ws);
  });
});

// ---- HTTP: the UI, REST and the WebSocket upgrade ----

const json = (o) => JSON.stringify(o);
const server = http
  .createServer((req, res) => {
    const url = req.url.split('?')[0];
    const send = (code, body, type = 'application/json') => {
      res.writeHead(code, { 'Content-Type': type, 'Cache-Control': 'no-store' });
      res.end(body);
    };
    let body = '';
    req.on('data', (c) => (body += c));
    req.on('end', () => {
      let input = {};
      try {
        input = body ? JSON.parse(body) : {};
      } catch {
        return send(400, json({ error: 'invalid JSON' }));
      }
      if (url === '/api/status') return send(200, json(statusJson()));
      if (url === '/api/settings') {
        if (req.method === 'PUT') {
          // like the firmware: unknown fields are ignored, a missing
          // url/token keeps the stored value
          if (typeof input.hostname === 'string') settings.hostname = input.hostname;
          if (MODES.includes(input.default_mode)) settings.default_mode = input.default_mode;
          if (Number.isFinite(input.flip_speed)) settings.flip_speed = input.flip_speed;
          if (typeof input.transition === 'string') settings.transition = input.transition;
          if (Number.isFinite(input.idle_timeout)) settings.idle_timeout = input.idle_timeout;
          if (input.topology === 'module' || input.topology === 'rs485') settings.topology = input.topology;
          if (Number.isFinite(input.panels)) settings.panels = Math.min(8, Math.max(1, input.panels));
          for (const k of ['addr', 'count']) if (Number.isFinite(input.chain?.[k])) settings.chain[k] = input.chain[k];
          settings.chain.count = Math.min(8, Math.max(1, settings.chain.count));
          settings.chain.addr = Math.min(settings.chain.count, Math.max(1, settings.chain.addr));
          for (const k of ['url', 'token']) if (typeof input.schedule?.[k] === 'string') settings.schedule[k] = input.schedule[k];
          if (Number.isFinite(input.schedule?.lookahead)) settings.schedule.lookahead = input.schedule.lookahead;
          if (LED_TYPES.includes(input.led_type)) settings.led_type = input.led_type;
          if (Number.isFinite(input.led_count)) settings.led_count = Math.min(300, Math.max(1, input.led_count));
          if (typeof input.timezone === 'string') {
            settings.timezone = input.timezone.slice(0, 47) || 'UTC0';
            zone = parseTz(settings.timezone) || { std: 0, dst: 0, hasDst: false }; // the time zone applies at once
            clock.lastSecond = -1;
          }
        }
        return send(200, json(settingsJson(req.url.includes('secrets=1'))));
      }
      if (url === '/api/frame') return send(200, Buffer.from(state.frame), 'application/octet-stream');
      if (url === '/api/cmd') return send(200, json({ text: runCommand(String(input.line ?? '')) }));
      if (url === '/api/schedule' || url === '/api/schedule/refresh') {
        if (settings.schedule.token === 'denied') return send(200, json({ state: 'error', error: '401 Unauthorized: invalid token', fetched_at: Date.now() / 1000, events: [] }));
        return send(200, json({ state: 'ok', error: '', fetched_at: Date.now() / 1000, events: scheduleTalks() }));
      }
      if (url === '/api/networks') return send(200, json([{ ssid: 'camp', rssi: -50, auth: true }, { ssid: 'eduroam', rssi: -62, auth: true }, { ssid: 'free-wifi', rssi: -80, auth: false }]));
      if (url === '/api/wifi') return send(200, json({ ok: true }));
      if (url === '/ws') return;
      send(200, fs.readFileSync(HTML), 'text/html');
    });
  })
  .on('upgrade', (req, sock, head) => wss.handleUpgrade(req, sock, head, (ws) => wss.emit('connection', ws, req)));

applyLayout();
state.mode = settings.default_mode;
setMode('life', Date.now());

// The firmware blocks while the dots flip: a frame with 400 changed dots at
// 2000 dots/s takes 200 ms before the next one is started.  The mock does
// the same, so fast modes run at the speed the panel allows.
let busyUntil = 0;
let frames = 0;
setInterval(() => {
  const now = Date.now();
  if (now < busyUntil) return;
  const before = Buffer.from(state.shown);
  idle(now);
  render(now);
  pushFrame();
  let changed = 0;
  for (let i = 0; i < before.length; i++) changed += popcount(before[i] ^ state.shown[i]);
  busyUntil = now + (changed * 1000) / settings.flip_speed;
  frames++;
}, 5);
setInterval(() => {
  const text = json(stateJson());
  for (const c of wss.clients) if (c.readyState === 1) c.send(text);
}, 200);
setInterval(() => {
  state.fps = frames;
  frames = 0;
}, 1000);
function popcount(x) {
  let n = 0;
  while (x) {
    x &= x - 1;
    n++;
  }
  return n;
}
server.listen(PORT, () => console.log(`mock flipdot on http://localhost:${PORT}/  (topology: ${settings.topology})`));
