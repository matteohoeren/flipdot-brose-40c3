import { useStore } from '../useStore';
import { send } from '../socket';
import { Box } from './Ticker';

const RULES = ['conway', 'highlife', 'daynight', 'seeds', 'maze'];

export function LifePanel() {
  const life = useStore((s) => s.st?.life ?? null);
  const gen = useStore((s) => s.st?.gen ?? 0);
  const pop = useStore((s) => s.st?.pop ?? 0);
  const fps = useStore((s) => s.st?.fps ?? 0);
  const online = useStore((s) => s.conn === 'online');
  const running = life?.running ?? false;

  return (
    <Box
      title="Life"
      right={
        <div class="counters">
          <span>
            gen <b>{gen}</b>
          </span>
          <span>
            pop <b>{pop}</b>
          </span>
          <span>
            <b>{fps}</b> fps
          </span>
        </div>
      }
    >
      <div class="row wrap">
        <button class={`btn ${running ? '' : 'primary'}`} onClick={() => send({ t: 'life', action: running ? 'pause' : 'play' })} disabled={!online}>
          {running ? 'Pause' : 'Play'}
        </button>
        <button class="btn" onClick={() => send({ t: 'life', action: 'random' })} disabled={!online}>
          Random
        </button>
        <button class="btn" onClick={() => send({ t: 'life', action: 'clear' })} disabled={!online}>
          Clear
        </button>
      </div>
      <label class="field">
        <span>Rule</span>
        <select class="input" value={life?.rule ?? 'conway'} onChange={(e) => send({ t: 'life', rule: (e.target as HTMLSelectElement).value })}>
          {RULES.map((r) => (
            <option key={r} value={r}>
              {r}
            </option>
          ))}
        </select>
      </label>
      <label class="field">
        <span>
          Speed <b>{life?.speed ?? 10}</b>
        </span>
        <input type="range" min={1} max={30} step={1} value={life?.speed ?? 10} onInput={(e) => send({ t: 'life', speed: Number((e.target as HTMLInputElement).value) })} disabled={!online} />
      </label>
      <label class="field check">
        <input type="checkbox" checked={life?.wrap ?? true} onChange={(e) => send({ t: 'life', wrap: (e.target as HTMLInputElement).checked })} disabled={!online} />
        <span>Wrap edges (torus)</span>
      </label>
      <p class="hint">Tap the preview to toggle a cell.</p>
    </Box>
  );
}
