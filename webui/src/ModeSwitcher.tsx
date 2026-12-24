import { modeLabel } from './types';
import type { Mode } from './types';
import { send } from './socket';
import { setTab, store } from './store';
import { useStore } from './useStore';

export function ModeSwitcher({ active }: { active: Mode }) {
  const modes = useStore((s) => s.modes);
  const pick = (m: Mode) => {
    setTab(m);
    if (store.state.st?.mode !== m) send({ t: 'mode', mode: m });
  };
  return (
    <nav class="tabs" role="tablist" aria-label="Display mode">
      {modes.map((m) => (
        <button key={m} role="tab" aria-selected={m === active} class={`tab${m === active ? ' on' : ''}`} onClick={() => pick(m)}>
          {modeLabel(m)}
        </button>
      ))}
    </nav>
  );
}
