import { useState } from 'preact/hooks';

import { send } from '../socket';
import { toast } from '../store';
import { useStore } from '../useStore';

const MAX = 512;

export function TickerPanel() {
  const [text, setText] = useState('');
  const online = useStore((s) => s.conn === 'online');
  const go = () => {
    const t = text.trim();
    if (!t) return;
    if (send({ t: 'text', text: t.slice(0, MAX) })) toast('Ticker updated');
  };
  return (
    <Box title="Ticker" color="green">
      <form
        class="row"
        onSubmit={(e) => {
          e.preventDefault();
          go();
        }}
      >
        <input class="input" value={text} maxLength={MAX} onInput={(e) => setText((e.target as HTMLInputElement).value)} placeholder="hello congress" aria-label="Ticker text" autocomplete="off" />
        <button class="btn primary" type="submit" disabled={!online || !text.trim()}>
          Send
        </button>
      </form>
      <p class="hint">Scrolls across the panel. Flip speed and transition live in Settings.</p>
    </Box>
  );
}

export function CanvasPanel() {
  const online = useStore((s) => s.conn === 'online');
  const act = (action: string) => send({ t: 'canvas', action });
  return (
    <Box title="Canvas" color="green">
      <div class="row wrap">
        <button class="btn" onClick={() => act('clear')} disabled={!online}>
          Clear
        </button>
        <button class="btn" onClick={() => act('fill')} disabled={!online}>
          Fill
        </button>
        <button class="btn" onClick={() => act('invert')} disabled={!online}>
          Invert
        </button>
        <button class="btn" onClick={() => act('random')} disabled={!online}>
          Random
        </button>
      </div>
      <p class="hint">
        Draw on the preview above. Pen/eraser and brush size are in the toolbar under the panel; right-click, Shift or Ctrl always erases.
      </p>
    </Box>
  );
}

export function Box({ title, color = 'green', children, right }: { title: string; color?: string; children: preact.ComponentChildren; right?: preact.ComponentChildren }) {
  return (
    <section class={`box box-${color}`}>
      <div class="box-head">
        <h2>{title}</h2>
        {right && <div class="box-head-right">{right}</div>}
      </div>
      <div class="box-body">{children}</div>
    </section>
  );
}
