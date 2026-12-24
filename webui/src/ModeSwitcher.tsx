import { MODES, MODE_LABEL } from './types';
import type { Mode } from './types';
import { send } from './socket';
import { setTab, store } from './store';

export function ModeSwitcher({ active }: { active: Mode }) {
  const pick = (m: Mode) => {
    setTab(m);
    if (store.state.st?.mode !== m) send({ t: 'mode', mode: m });
  };
  return (
    <nav class="tabs" role="tablist" aria-label="Display mode">
      {MODES.map((m) => (
        <button key={m} role="tab" aria-selected={m === active} class={`tab${m === active ? ' on' : ''}`} onClick={() => pick(m)}>
          {MODE_LABEL[m]}
        </button>
      ))}
    </nav>
  );
}
