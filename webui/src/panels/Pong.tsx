// Pong: two paddles, one ball.  Every side can be driven from this page
// (hold the ▲/▼ buttons or use the keys), by a second person on another
// phone, or by the CPU.  Options: speed, paddle length, CPU strength and
// the score a game goes to.
import { useEffect, useRef } from 'preact/hooks';
import { useStore } from '../useStore';
import { send } from '../socket';
import { store } from '../store';
import { Box } from './Ticker';
import { IconUsers } from '../icons';
import type { PongState } from '../types';

type Side = 'left' | 'right';
type Joined = 'left' | 'right' | 'both' | null;

const SPEEDS = ['slow', 'normal', 'fast'];
const PADDLES = ['short', 'normal', 'long'];
const CPUS = ['easy', 'normal', 'hard'];
const SCORES = [0, 3, 5, 7, 10, 15, 21];
const UP = ['w', 'ArrowUp'];
const DOWN = ['s', 'ArrowDown'];

const isUp = (k: string) => UP.includes(k);
const isDown = (k: string) => DOWN.includes(k);
const isControl = (k: string) => isUp(k) || isDown(k);

/** Which paddle a key moves, given what this client joined. */
function sideFor(key: string, joined: Joined): Side | null {
  const k = key.length === 1 ? key.toLowerCase() : key;
  if (joined === 'both') return isDown(k) || isUp(k) ? (k === 'w' || k === 's' ? 'left' : 'right') : null;
  if (joined === 'left' || joined === 'right') return isControl(k) ? joined : null;
  return isControl(k) ? 'left' : null;
}

function typing(e: KeyboardEvent): boolean {
  const el = e.target as HTMLElement | null;
  if (!el) return false;
  const tag = el.tagName;
  return tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT' || el.isContentEditable;
}

function Pad({ side, joined, state, onJoin, onLeave }: { side: Side; joined: boolean; state: PongState | null; onJoin: () => void; onLeave: () => void }) {
  const held = useRef(false);
  const press = (dir: number) => {
    if (!joined || held.current) return;
    held.current = true;
    send({ t: 'pong', dir: { side, dir } });
  };
  const release = () => {
    if (!held.current) return;
    held.current = false;
    send({ t: 'pong', dir: { side, dir: 0 } });
  };
  // make sure a lost pointer / tab switch never leaves the paddle running
  useEffect(() => () => release(), []);
  useEffect(() => {
    if (!joined) release();
  }, [joined]);

  const p = state?.[side];
  const who = !p || p.player === 'cpu' ? 'CPU' : joined ? 'you' : p.player === null ? 'CPU' : 'player';
  const keys = store.state.joined === 'both' ? (side === 'left' ? 'W / S' : '↑ / ↓') : 'W/S · ↑/↓';
  return (
    <div class={`pad${joined ? ' joined' : ''}`}>
      <div class="pad-score">
        <b>{p?.score ?? 0}</b>
        <span>{who}</span>
      </div>
      <div class="pad-buttons">
        <button
          class="pad-btn up"
          disabled={!joined}
          aria-label={`Move ${side} paddle up`}
          onPointerDown={(e) => {
            e.preventDefault();
            press(-1);
          }}
          onPointerUp={release}
          onPointerCancel={release}
          onPointerLeave={release}
          onContextMenu={(e) => e.preventDefault()}
        >
          ▲
        </button>
        <button
          class="pad-btn down"
          disabled={!joined}
          aria-label={`Move ${side} paddle down`}
          onPointerDown={(e) => {
            e.preventDefault();
            press(1);
          }}
          onPointerUp={release}
          onPointerCancel={release}
          onPointerLeave={release}
          onContextMenu={(e) => e.preventDefault()}
        >
          ▼
        </button>
      </div>
      {joined ? (
        <button class="btn" onClick={onLeave}>
          Leave {side}
        </button>
      ) : (
        <button class="btn" onClick={onJoin} disabled={!!p && p.player !== 'cpu' && p.player !== null}>
          {p && p.player !== 'cpu' && p.player !== null ? 'taken' : `Join ${side}`}
        </button>
      )}
      <span class="hint pad-keys">keys: {keys}</span>
    </div>
  );
}

export function PongPanel() {
  const pong = useStore((s) => s.st?.pong ?? null);
  const joined = useStore((s) => s.joined);
  const online = useStore((s) => s.conn === 'online');
  const held = useRef<Record<Side, Set<string>>>({ left: new Set(), right: new Set() });

  const join = (side: Side) => {
    send({ t: 'pong', join: side });
    store.set({ joined: store.state.joined === (side === 'left' ? 'right' : 'left') ? 'both' : side });
  };
  const leave = (side?: Side) => {
    if (side) send({ t: 'pong', leave: side });
    else {
      send({ t: 'pong', leave: 'left' });
      send({ t: 'pong', leave: 'right' });
    }
    const j = store.state.joined;
    store.set({ joined: !side || j === side ? null : j === 'both' ? (side === 'left' ? 'right' : 'left') : j });
  };
  const joinBoth = () => {
    send({ t: 'pong', join: 'left' });
    send({ t: 'pong', join: 'right' });
    store.set({ joined: 'both' });
  };

  const option = (key: 'speed' | 'paddle' | 'cpu', value: string) => send({ t: 'pong', options: { [key]: value } });

  // Net direction of the keys held for a side.
  const direction = (side: Side) => {
    const keys = held.current[side];
    const up = [...keys].some(isUp);
    const down = [...keys].some(isDown);
    return up === down ? 0 : up ? -1 : 1;
  };
  const steer = (side: Side) => send({ t: 'pong', dir: { side, dir: direction(side) } });

  // The keyboard: W/S and ↑/↓ steer the joined paddle, "both" splits them
  // between the two players.  Pressing a key without having joined joins the
  // left side, so a single player just starts playing.
  useEffect(() => {
    const down = (e: KeyboardEvent) => {
      if (typing(e) || e.metaKey || e.ctrlKey || e.altKey) return;
      const side = sideFor(e.key, store.state.joined ?? null);
      if (!side) return;
      e.preventDefault();
      if (!store.state.joined) join('left');
      if (!held.current[side].has(e.key)) {
        held.current[side].add(e.key);
        steer(side);
      }
    };
    const up = (e: KeyboardEvent) => {
      let handled = false;
      for (const side of ['left', 'right'] as Side[]) {
        if (held.current[side].delete(e.key)) {
          handled = true;
          steer(side);
        }
      }
      if (handled) e.preventDefault();
    };
    const releaseAll = () => {
      for (const side of ['left', 'right'] as Side[]) {
        held.current[side].clear();
        send({ t: 'pong', dir: { side, dir: 0 } });
      }
    };
    window.addEventListener('keydown', down);
    window.addEventListener('keyup', up);
    window.addEventListener('blur', releaseAll);
    document.addEventListener('visibilitychange', releaseAll);
    return () => {
      window.removeEventListener('keydown', down);
      window.removeEventListener('keyup', up);
      window.removeEventListener('blur', releaseAll);
      document.removeEventListener('visibilitychange', releaseAll);
      releaseAll();
    };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  const o = pong?.options;
  const score = o?.score ?? 0;
  const busy = !online || !pong;

  return (
    <Box title="Pong" right={pong?.serving ? <span class="tag">serving</span> : o?.paused ? <span class="tag">paused</span> : null}>
      <div class="pads">
        <Pad side="left" joined={joined === 'left' || joined === 'both'} state={pong} onJoin={() => join('left')} onLeave={() => leave('left')} />
        <Pad side="right" joined={joined === 'right' || joined === 'both'} state={pong} onJoin={() => join('right')} onLeave={() => leave('right')} />
      </div>

      <div class="row wrap">
        <button class={`btn${joined === 'both' ? ' on' : ''}`} onClick={joined === 'both' ? () => leave() : joinBoth} disabled={!online}>
          <IconUsers /> 2 players on this keyboard
        </button>
        {joined && joined !== 'both' && (
          <button class="btn" onClick={joinBoth} disabled={!online}>
            <IconUsers /> Take both sides
          </button>
        )}
        {joined && (
          <button class="btn" onClick={() => leave()} disabled={!online}>
            Leave game
          </button>
        )}
      </div>
      <p class="hint">
        Two people on two phones: each joins a side. One keyboard: left plays with W/S, right with ↑/↓. A side without a player is driven by the CPU.
      </p>

      <div class="pong-options">
        <label class="field">
          <span>Ball speed</span>
          <div class="seg" role="radiogroup" aria-label="Ball speed">
            {SPEEDS.map((v) => (
              <button key={v} class={`btn seg-btn${(o?.speed ?? 'normal') === v ? ' on' : ''}`} role="radio" aria-checked={(o?.speed ?? 'normal') === v} disabled={busy} onClick={() => option('speed', v)}>
                {v}
              </button>
            ))}
          </div>
        </label>
        <label class="field">
          <span>Paddle</span>
          <div class="seg" role="radiogroup" aria-label="Paddle length">
            {PADDLES.map((v) => (
              <button key={v} class={`btn seg-btn${(o?.paddle ?? 'normal') === v ? ' on' : ''}`} role="radio" aria-checked={(o?.paddle ?? 'normal') === v} disabled={busy} onClick={() => option('paddle', v)}>
                {v}
              </button>
            ))}
          </div>
        </label>
        <label class="field">
          <span>CPU</span>
          <div class="seg" role="radiogroup" aria-label="CPU strength">
            {CPUS.map((v) => (
              <button key={v} class={`btn seg-btn${(o?.cpu ?? 'normal') === v ? ' on' : ''}`} role="radio" aria-checked={(o?.cpu ?? 'normal') === v} disabled={busy} onClick={() => option('cpu', v)}>
                {v}
              </button>
            ))}
          </div>
        </label>
        <label class="field">
          <span>Game goes to</span>
          <div class="seg wrap" role="radiogroup" aria-label="Points to win">
            {SCORES.map((v) => (
              <button key={v} class={`btn seg-btn${score === v ? ' on' : ''}`} role="radio" aria-checked={score === v} disabled={busy} onClick={() => send({ t: 'pong', options: { score: v } })}>
                {v === 0 ? '∞' : v}
              </button>
            ))}
          </div>
        </label>
      </div>

      <div class="row">
        <button class="btn" onClick={() => send({ t: 'pong', action: o?.paused ? 'resume' : 'pause' })} disabled={!online}>
          {o?.paused ? 'Resume' : 'Pause'}
        </button>
        <button class="btn" onClick={() => send({ t: 'pong', action: 'reset' })} disabled={!online}>
          Reset
        </button>
      </div>
    </Box>
  );
}
