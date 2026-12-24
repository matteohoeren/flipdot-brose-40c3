import { useEffect, useState } from 'preact/hooks';
import { api } from '../api';
import type { Schedule, ScheduleEvent } from '../types';
import { IconRefresh } from '../icons';
import { Box } from './Ticker';

const DAY = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];

function sameDay(a: Date, b: Date): boolean {
  return a.getFullYear() === b.getFullYear() && a.getMonth() === b.getMonth() && a.getDate() === b.getDate();
}

export function fmtWhen(iso: string, now = new Date()): string {
  const d = new Date(iso);
  if (isNaN(d.getTime())) return iso;
  const hm = `${String(d.getHours()).padStart(2, '0')}:${String(d.getMinutes()).padStart(2, '0')}`;
  return sameDay(d, now) ? hm : `${DAY[d.getDay()]} ${hm}`;
}

function fmtDuration(a: string, b: string): string {
  const s = (new Date(b).getTime() - new Date(a).getTime()) / 60000;
  return isNaN(s) || s <= 0 ? '' : `${Math.round(s)}m`;
}

export function isNow(ev: ScheduleEvent, now: number): boolean {
  if (ev.now) return true;
  const s = new Date(ev.start).getTime();
  const e = new Date(ev.end).getTime();
  return s <= now && e > now;
}

type Load = { state: 'idle' | 'loading' | 'ok' | 'error'; error: string; data: Schedule | null };

export function useSchedule() {
  const [load, setLoad] = useState<Load>({ state: 'loading', error: '', data: null });
  const run = async (refresh: boolean) => {
    setLoad((l) => ({ ...l, state: 'loading', error: '' }));
    try {
      const data = refresh ? await api.refreshSchedule() : await api.schedule();
      setLoad({ state: 'ok', error: '', data });
    } catch (e) {
      setLoad((l) => ({ ...l, state: 'error', error: e instanceof Error ? e.message : String(e) }));
    }
  };
  useEffect(() => {
    void run(false);
    const t = setInterval(() => void run(false), 60_000);
    return () => clearInterval(t);
  }, []);
  return { load, reload: () => run(false), refresh: () => run(true) };
}

function statusLine(load: Load): preact.ComponentChildren {
  const sched = load.data;
  if (load.state === 'loading' && !sched) return <span class="muted">Loading schedule…</span>;
  if (load.state === 'error') return <span class="err">Cannot reach device: {load.error}</span>;
  if (sched?.state === 'error') {
    const auth = /auth|token|401|403/i.test(sched.error);
    return <span class="err">{auth ? 'Authentication required — set a token in the settings (gear icon).' : `Schedule error: ${sched.error || 'unknown'}`}</span>
  }
  if (sched?.state === 'idle' && !sched.events?.length) return <span class="muted">No schedule loaded yet. Set a URL in the settings (gear icon), then refresh.</span>;
  return <span class="ok">Fetched {sched?.fetched_at ? new Date(sched.fetched_at * 1000).toLocaleTimeString() : '—'}</span>;
}

function upcoming(events: ScheduleEvent[]): ScheduleEvent[] {
  const now = Date.now();
  return events
    .filter((e) => new Date(e.end).getTime() > now)
    .sort((a, b) => new Date(a.start).getTime() - new Date(b.start).getTime());
}

export function TalkList({ events, limit }: { events: ScheduleEvent[]; limit?: number }) {
  const list = upcoming(events);
  if (!list.length) return <p class="muted">No upcoming talks.</p>;
  const shown = limit ? list.slice(0, limit) : list;
  const now = Date.now();
  return (
    <ol class="talks">
      {shown.map((ev, i) => (
        <li key={`${ev.start}-${ev.name}-${i}`} class={isNow(ev, now) ? 'talk now' : 'talk'}>
          <span class="talk-time">
            {fmtWhen(ev.start)}
            <small>{fmtDuration(ev.start, ev.end)}</small>
          </span>
          <span class="talk-body">
            <span class="talk-name">{ev.name || '(untitled)'}</span>
            <span class="talk-room">{ev.room || '—'}</span>
          </span>
          {isNow(ev, now) && <span class="tag">now</span>}
        </li>
      ))}
    </ol>
  );
}

/** Compact panel shown when the display is in schedule mode. */
export function SchedulePanel() {
  const { load, refresh } = useSchedule();
  return (
    <Box title="Fahrplan" color="pink" right={<button class="btn icon" onClick={refresh} aria-label="Refresh schedule" title="Refresh"><IconRefresh /></button>}>
      <div class="status">{statusLine(load)}</div>
      <TalkList events={load.data?.events ?? []} limit={5} />
      <p class="hint">The panel cycles through the next talks: when and where on the top line, the title below (one line on a single module). Full list further down.</p>
    </Box>
  );
}

/** Full list, always on the page. */
export function FahrplanBox() {
  const { load, refresh } = useSchedule();
  return (
    <Box title="Fahrplan" color="pink" right={<button class="btn icon" onClick={refresh} aria-label="Refresh schedule" title="Refresh"><IconRefresh /></button>}>
      <div class="status">{statusLine(load)}</div>
      <TalkList events={load.data?.events ?? []} />
    </Box>
  );
}

export function InlineStatus({ ok, err }: { ok: string; err: string }) {
  if (!ok && !err) return null;
  return <div class={`inline-status ${err ? 'err' : 'ok'}`}>{err || ok}</div>;
}
