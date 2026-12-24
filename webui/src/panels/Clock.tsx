// Split-flap clock: the digits turn through their cards to the current time.
import { useStore } from '../useStore';
import { send } from '../socket';
import { Box } from './Ticker';

const DELAYS = [20, 40, 80, 150];

export function ClockPanel() {
  const clock = useStore((s) => s.st?.clock ?? null);
  const online = useStore((s) => s.conn === 'online');
  const display = useStore((s) => s.status?.display ?? null);
  const o = clock ?? { hours12: false, delay: 40, direction: 'up' as const, synced: false };
  const set = (patch: Record<string, unknown>) => send({ t: 'clock', options: patch });
  const busy = !online || !clock;

  // what the firmware shows for this display, see engine/clock.cpp
  const width = display?.width ?? 112;
  const layout = width < 56 ? 'HH:MM in small digits' : width < 168 ? 'HH:MM in big digits' : 'HH:MM:SS in big digits';

  return (
    <Box title="Clock" right={o.synced ? <span class="tag">synced</span> : <span class="tag warn">no time yet</span>}>
      <div class="pong-options">
        <label class="field">
          <span>Format</span>
          <div class="seg" role="radiogroup" aria-label="Hour format">
            <button class={`btn seg-btn${!o.hours12 ? ' on' : ''}`} role="radio" aria-checked={!o.hours12} disabled={busy} onClick={() => set({ hours12: false })}>
              24 h
            </button>
            <button class={`btn seg-btn${o.hours12 ? ' on' : ''}`} role="radio" aria-checked={o.hours12} disabled={busy} onClick={() => set({ hours12: true })}>
              12 h
            </button>
          </div>
        </label>
        <label class="field">
          <span>Flaps turn</span>
          <div class="seg" role="radiogroup" aria-label="Turning direction">
            <button class={`btn seg-btn${o.direction === 'up' ? ' on' : ''}`} role="radio" aria-checked={o.direction === 'up'} disabled={busy} onClick={() => set({ direction: 'up' })}>
              up
            </button>
            <button class={`btn seg-btn${o.direction === 'down' ? ' on' : ''}`} role="radio" aria-checked={o.direction === 'down'} disabled={busy} onClick={() => set({ direction: 'down' })}>
              down
            </button>
          </div>
        </label>
        <label class="field">
          <span>
            Flap speed <b>{o.delay} ms per card</b>
          </span>
          <div class="seg wrap" role="radiogroup" aria-label="Flap speed">
            {DELAYS.map((d) => (
              <button key={d} class={`btn seg-btn${o.delay === d ? ' on' : ''}`} role="radio" aria-checked={o.delay === d} disabled={busy} onClick={() => set({ delay: d })}>
                {d === 20 ? 'quick' : d === 40 ? 'normal' : d === 80 ? 'slow' : 'lazy'}
              </button>
            ))}
          </div>
        </label>
      </div>
      <p class="hint">
        Shows {layout} on this display. The time comes from the network (SNTP); the time zone is in the settings.
        {!o.synced && ' The display shows --:-- until the device has the time.'}
      </p>
    </Box>
  );
}
