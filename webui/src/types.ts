// Shapes from docs/PROTOCOL.md

/** Modes this UI knows about: it has a label and a panel for each of them. */
export type KnownMode = 'ticker' | 'canvas' | 'life' | 'pong' | 'schedule' | 'clock';
/**
 * Any mode the device reports. The firmware decides which modes it has
 * (`Hello.modes`); a mode this UI does not know gets its raw name and a
 * plain panel with the terminal.
 */
export type Mode = KnownMode | (string & {});
export const KNOWN_MODES: KnownMode[] = ['ticker', 'canvas', 'life', 'pong', 'schedule', 'clock'];
export const MODE_LABEL: Record<KnownMode, string> = { ticker: 'Ticker', canvas: 'Canvas', life: 'Life', pong: 'Pong', schedule: 'Fahrplan', clock: 'Clock' };

export function isKnownMode(m: unknown): m is KnownMode {
  return (KNOWN_MODES as string[]).includes(m as string);
}

export function modeLabel(m: string): string {
  return isKnownMode(m) ? MODE_LABEL[m] : m;
}

export interface Hello {
  t: 'hello';
  w: number;
  h: number;
  /** boards ("nodes") the frame covers: the whole chain on the master, one on a slave */
  nodes: number;
  /** position of this board in an RS485 chain, 1 = leftmost = master */
  board?: number;
  /** boards in the RS485 chain */
  boards?: number;
  /** modules per board */
  panels_per_node?: number;
  /** dots per module */
  panel_w?: number;
  version: string;
  /** the modes this firmware was built with; missing means all the known ones */
  modes?: Mode[];
}

/** Display setup the firmware is running with (differs from Settings until a reboot). */
export interface DisplayInfo {
  topology: Topology;
  panels: number;
  boards: number;
  board: number;
  width: number;
  height: number;
  panel_w: number;
  transition: string;
  flip_speed: number;
}

export type Topology = 'module' | 'rs485';

export interface LifeState {
  running: boolean;
  rule: string;
  speed: number;
  wrap: boolean;
}

export interface PongSide {
  y: number;
  score: number;
  dir: number;
  player: string | null; // null | "cpu" | session label
}

export type PongChoice = 0 | 1 | 2; // speed: slow/normal/fast, paddle: short/normal/long, cpu: easy/normal/hard

export interface PongOptions {
  speed: string;
  paddle: string;
  /** points to win, 0 = endless */
  score: number;
  cpu: string;
  paused: boolean;
}

export interface PongState {
  ball: [number, number];
  left: PongSide;
  right: PongSide;
  serving: boolean;
  options: PongOptions;
}

export interface ClockState {
  hours12: boolean;
  /** milliseconds between two cards of the split-flap animation */
  delay: number;
  direction: 'up' | 'down';
  /** the device knows the time (SNTP) */
  synced: boolean;
}

export interface StateMsg {
  t: 'state';
  mode: Mode;
  gen: number;
  pop: number;
  fps: number;
  life: LifeState | null;
  pong: PongState | null;
  clock: ClockState | null;
  nodes: { addr: number; online: boolean }[];
  clients: number;
}

export interface Status {
  version: string;
  uptime: number;
  mode: Mode;
  hostname: string;
  ip: string;
  free_heap: number;
  fps: number;
  wifi: { ssid: string; enabled: boolean; connected: boolean; rssi: number; ap?: boolean };
  nodes: { addr: number; online: boolean }[];
  clients: number;
  display: DisplayInfo;
  led: { r: number; g: number; b: number; fade: string; count: number; type: string };
  modes?: Mode[];
}

export interface Settings {
  hostname: string;
  default_mode: Mode;
  flip_speed: number;
  transition: string;
  idle_timeout: number;
  /** module: one board with 1..8 panels on its bus; rs485: a chain of boards, one panel each */
  topology: Topology;
  panels: number;
  chain: { addr: number; count: number };
  schedule: { url: string; token: string; lookahead: number };
  /** addressable LEDs: count and chip type (applies after a reboot) */
  led_type: LedType;
  led_count: number;
  /** POSIX TZ string for the clock and the schedule, e.g. "CET-1CEST,M3.5.0,M10.5.0/3" */
  timezone: string;
  /** read only: the saved setup differs from the running one */
  reboot_needed?: boolean;
}

export type LedType = 'ws2812' | 'ws2811' | 'sk6812w';
export const LED_TYPES: { id: LedType; label: string; hint: string }[] = [
  { id: 'ws2812', label: 'WS2812 / SK6812', hint: 'RGB, 800 kHz, G-R-B order' },
  { id: 'ws2811', label: 'WS2811', hint: 'RGB, 400 kHz, R-G-B order' },
  { id: 'sk6812w', label: 'SK6812 RGBW', hint: 'RGB + white, 800 kHz' },
];

export interface Schedule {
  state: 'idle' | 'ok' | 'error';
  error: string;
  fetched_at: number;
  events: ScheduleEvent[];
}

export interface ScheduleEvent {
  name: string;
  room: string;
  start: string;
  end: string;
  now: boolean;
}

export interface Network {
  ssid: string;
  rssi: number;
  auth: boolean;
}

export type LogLine = { kind: 'in' | 'reply' | 'log'; text: string; id: number };

export type Conn = 'connecting' | 'online' | 'offline';

export interface UIState {
  conn: Conn;
  retries: number;
  hello: Hello | null;
  status: Status | null;
  st: StateMsg | null;
  /** what the display is told to show (server frames and local strokes) */
  frame: Uint8Array | null;
  /** last frame the server confirmed, used to notice dropped updates */
  serverFrame: Uint8Array | null;
  log: LogLine[];
  /** the modes of the device, in the order it lists them */
  modes: Mode[];
  tab: Mode;
  /** which pong paddles this client has joined, "both" = two players on one keyboard */
  joined: 'left' | 'right' | 'both' | null;
  settingsOpen: boolean;
  notice: { text: string; kind: 'ok' | 'err'; id: number } | null;
}

// Frame helpers (column-wise packed, LSB first, index = x * height + y)
export function getPixel(frame: Uint8Array, x: number, y: number, h: number): number {
  const i = x * h + y;
  return (frame[i >> 3] >> (i & 7)) & 1;
}

export function setPixel(frame: Uint8Array, x: number, y: number, h: number, v: number): void {
  const i = x * h + y;
  if (i < 0 || i >= frame.length * 8) return;
  if (v) frame[i >> 3] |= 1 << (i & 7);
  else frame[i >> 3] &= ~(1 << (i & 7));
}
