// WebSocket connection to ws://<page host>/ws with automatic reconnect + backoff.
import { appendLog, store, toast } from './store';
import type { Hello, Mode, StateMsg } from './types';

let ws: WebSocket | null = null;
let retry = 0;
let timer: ReturnType<typeof setTimeout> | undefined;
let wantOpen = false;
let seq = 0;

const MIN_DELAY = 500;
const MAX_DELAY = 10000;

function url(): string {
  const proto = location.protocol === 'https:' ? 'wss' : 'ws';
  return `${proto}://${location.host}/ws`;
}

function clearTimer(): void {
  clearTimeout(timer);
  timer = undefined;
}

function schedule(): void {
  if (!wantOpen || timer) return;
  const delay = Math.min(MAX_DELAY, MIN_DELAY * 2 ** retry);
  retry++;
  store.set({ conn: 'offline', retries: retry });
  timer = setTimeout(connect, delay);
}

export function connect(): void {
  wantOpen = true;
  clearTimer();
  if (ws && (ws.readyState === WebSocket.OPEN || ws.readyState === WebSocket.CONNECTING)) return;
  store.set({ conn: retry === 0 ? 'connecting' : 'offline', retries: retry });
  let sock: WebSocket;
  try {
    sock = new WebSocket(url());
  } catch {
    schedule();
    return;
  }
  ws = sock;
  sock.binaryType = 'arraybuffer';

  sock.onopen = () => {
    retry = 0;
    store.set({ conn: 'online', retries: 0 });
  };
  sock.onclose = () => {
    if (ws === sock) ws = null;
    schedule();
  };
  sock.onerror = () => {
    /* onclose follows */
  };
  sock.onmessage = (ev) => {
    if (typeof ev.data === 'string') onJson(ev.data);
    else if (ev.data instanceof ArrayBuffer) {
      // everything the controller puts on the panel arrives here
      const frame = new Uint8Array(ev.data);
      store.set({ frame, serverFrame: frame });
    }
  };
}

export function disconnect(): void {
  wantOpen = false;
  clearTimer();
  if (ws) ws.close();
  ws = null;
  store.set({ conn: 'offline', retries: 0 });
}

// The modes the device was built with; until it says so (older firmware
// never does) every known mode is offered.
function modesOf(msg: { modes?: unknown }): Mode[] {
  const list = msg.modes;
  if (!Array.isArray(list)) return store.state.modes;
  const modes = list.filter((m): m is Mode => typeof m === 'string' && m.length > 0);
  return modes.length ? modes : store.state.modes;
}

function onJson(text: string): void {
  let msg: Record<string, unknown>;
  try {
    msg = JSON.parse(text);
  } catch {
    return;
  }
  switch (msg.t) {
    case 'hello':
      store.set({ hello: msg as unknown as Hello, modes: modesOf(msg) });
      break;
    case 'state':
      store.set({ st: msg as unknown as StateMsg });
      break;
    case 'reply':
      appendLog({ kind: 'reply', text: String(msg.text ?? ''), id: Number(msg.id ?? 0) });
      break;
    case 'log':
      appendLog({ kind: 'log', text: String(msg.text ?? '') });
      break;
    default:
      break;
  }
}

/** Send a JSON message. Returns false (with a toast) when not connected. */
export function send(msg: Record<string, unknown>): boolean {
  if (!ws || ws.readyState !== WebSocket.OPEN) {
    toast('Not connected to the display', 'err');
    return false;
  }
  ws.send(JSON.stringify(msg));
  return true;
}

export function nextId(): number {
  return ++seq;
}
