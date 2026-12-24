import { KNOWN_MODES } from './types';
import type { LogLine, Mode, UIState } from './types';

const TAB_KEY = 'flipdot.tab';

function initialTab(): UIState['tab'] {
  try {
    const t = localStorage.getItem(TAB_KEY);
    if (t && (KNOWN_MODES as string[]).includes(t)) return t as Mode;
  } catch {
    /* ignore */
  }
  return 'ticker';
}

export const initialState: UIState = {
  conn: 'connecting',
  retries: 0,
  hello: null,
  status: null,
  st: null,
  frame: null,
  serverFrame: null,
  log: [],
  modes: [...KNOWN_MODES],
  tab: initialTab(),
  joined: null,
  settingsOpen: false,
  notice: null,
};

type Listener = () => void;

class Store {
  state: UIState = initialState;
  private listeners = new Set<Listener>();

  subscribe(fn: Listener): () => void {
    this.listeners.add(fn);
    return () => {
      this.listeners.delete(fn);
    };
  }

  set(patch: Partial<UIState>): void {
    this.state = { ...this.state, ...patch };
    this.listeners.forEach((l) => l());
  }
}

export const store = new Store();

let noticeTimer: ReturnType<typeof setTimeout> | undefined;
let noticeId = 0;

export function toast(text: string, kind: 'ok' | 'err' = 'ok', ms = 2500): void {
  const id = ++noticeId;
  store.set({ notice: { text, kind, id } });
  clearTimeout(noticeTimer);
  noticeTimer = setTimeout(() => {
    if (store.state.notice?.id === id) store.set({ notice: null });
  }, ms);
}

export function setTab(tab: UIState['tab']): void {
  try {
    localStorage.setItem(TAB_KEY, tab);
  } catch {
    /* ignore */
  }
  store.set({ tab });
}

const MAX_LOG = 300;

export function appendLog(line: Omit<LogLine, 'id'> & { id?: number }): void {
  const log = store.state.log.concat([{ ...line, id: line.id ?? 0 } as LogLine]);
  store.set({ log: log.length > MAX_LOG ? log.slice(log.length - MAX_LOG) : log });
}
