// "Display setup": how the panels are wired.  Two topologies that exclude
// each other (see docs/PROTOCOL.md):
//   module chain  this board addresses 1..8 Brose modules on its panel bus
//   RS485 chain   several boards, one module each; board 1 is the master
import { useState } from 'preact/hooks';
import type { ComponentChildren } from 'preact';
import { api } from '../api';
import { toast } from '../store';
import { useStore } from '../useStore';
import type { DisplayInfo, Settings } from '../types';

const MAX = 8;

function describe(d: DisplayInfo): string {
  const panels = Math.max(1, Math.round(d.width / (d.panel_w || 28)));
  if (d.boards > 1) return `${d.boards} boards with ${panels} panels, ${d.width} × ${d.height} dots`;
  return `${panels} panel${panels === 1 ? '' : 's'}, ${d.width} × ${d.height} dots`;
}

function Stepper({ label, value, min, max, onChange, children }: { label: string; value: number; min: number; max: number; onChange: (n: number) => void; children?: ComponentChildren }) {
  return (
    <div class="field">
      <span>
        {label} <b>{value}</b>
      </span>
      <div class="stepper">
        <button class="btn" aria-label={`Fewer ${label.toLowerCase()}`} disabled={value <= min} onClick={() => onChange(Math.max(min, value - 1))}>
          −
        </button>
        {children}
        <button class="btn" aria-label={`More ${label.toLowerCase()}`} disabled={value >= max} onClick={() => onChange(Math.min(max, value + 1))}>
          +
        </button>
      </div>
    </div>
  );
}

function CountPicker({ value, max, onChange, label }: { value: number; max: number; onChange: (n: number) => void; label: string }) {
  return (
    <div class="picker" role="radiogroup" aria-label={label}>
      {Array.from({ length: max }, (_, i) => i + 1).map((n) => (
        <button key={n} class={`pick${n <= value ? ' on' : ''}`} role="radio" aria-checked={n === value} aria-label={`${n} (${label.toLowerCase()})`} title={`${n}`} onClick={() => onChange(n)} />
      ))}
    </div>
  );
}

export function DisplaySetup({ s, set, onRebooted, heading = true }: { s: Settings; set: (patch: Partial<Settings>) => void; onRebooted: () => void; heading?: boolean }) {
  const display = useStore((st) => st.status?.display ?? null);
  const [busy, setBusy] = useState(false);
  const rs485 = s.topology === 'rs485';
  const count = Math.min(MAX, Math.max(1, s.chain?.count ?? 1));
  const addr = Math.min(count, Math.max(1, s.chain?.addr ?? 1));
  const panels = Math.min(MAX, Math.max(1, s.panels ?? 1));
  const setChain = (patch: Partial<Settings['chain']>) => set({ chain: { ...(s.chain ?? {}), addr, count, ...patch } });

  const reboot = async () => {
    setBusy(true);
    try {
      await api.cmd('reboot');
      toast('Rebooting … the page reconnects by itself', 'ok', 5000);
      setTimeout(onRebooted, 3000);
    } catch (e) {
      toast(`Reboot failed: ${e instanceof Error ? e.message : String(e)}`, 'err');
    } finally {
      setBusy(false);
    }
  };

  return (
    <>
      {heading && <h3 class="sub">Display setup</h3>}
      <div class="seg topo" role="radiogroup" aria-label="Topology">
        <button class={`btn seg-btn${rs485 ? '' : ' on'}`} role="radio" aria-checked={!rs485} onClick={() => set({ topology: 'module' })}>
          <b>Module chain</b>
          <small>one board, 1–8 panels on its bus</small>
        </button>
        <button class={`btn seg-btn${rs485 ? ' on' : ''}`} role="radio" aria-checked={rs485} onClick={() => set({ topology: 'rs485' })}>
          <b>RS485 chain</b>
          <small>several boards, one panel each</small>
        </button>
      </div>

      {rs485 ? (
        <>
          <Stepper label="Boards in the chain" value={count} min={1} max={MAX} onChange={(n) => setChain({ count: n, addr: Math.min(addr, n) })}>
            <CountPicker label="Boards in the chain" value={count} max={MAX} onChange={(n) => setChain({ count: n, addr: Math.min(addr, n) })} />
          </Stepper>
          <div class="field">
            <span>
              This board <b>{addr === 1 ? 'board 1 (master)' : `board ${addr}`}</b>
            </span>
            <div class="picker" role="radiogroup" aria-label="This board">
              {Array.from({ length: count }, (_, i) => i + 1).map((n) => (
                <button
                  key={n}
                  class={`pick labeled${n === addr ? ' this' : n === 1 ? ' master' : ''}`}
                  role="radio"
                  aria-checked={n === addr}
                  aria-label={`This is board ${n}`}
                  onClick={() => setChain({ addr: n })}
                >
                  {n}
                </button>
              ))}
            </div>
          </div>
          <p class="hint">
            Board 1 (the leftmost) runs the modes and this web UI and feeds the other boards over RS485. Use the same board count on every board and give each board its own
            position. {count} × 28 = {count * 28} × 16 dots in total.
          </p>
        </>
      ) : (
        <>
          <Stepper label="Panels on this board" value={panels} min={1} max={MAX} onChange={(n) => set({ panels: n })}>
            <CountPicker label="Panels on this board" value={panels} max={MAX} onChange={(n) => set({ panels: n })} />
          </Stepper>
          <p class="hint">
            The modules are addressed 1–8 on the panel bus of this board. {panels} × 28 = {panels * 28} × 16 dots.
          </p>
        </>
      )}

      {display && <p class="hint">Running now: {describe(display)}.</p>}
      {s.reboot_needed && (
        <div class="inline-status warn">
          <span>The saved setup differs from the running one.</span>
          <button class="btn tiny" onClick={() => void reboot()} disabled={busy}>
            {busy ? '…' : 'Reboot device'}
          </button>
        </div>
      )}
    </>
  );
}
