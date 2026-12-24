import { useEffect, useRef, useState } from 'preact/hooks';
import { nextId, send } from '../socket';
import { LED_TYPES } from '../types';
import { useStore } from '../useStore';
import { Box } from './Ticker';

const FADES = ['immediate', 'linear-slow', 'linear-medium', 'linear-quick', 'slide-slow', 'slide-medium', 'slide-quick'];
const DEBOUNCE = 150;

const PRESETS = ['#75B54B', '#FAB93E', '#F28931', '#EB5D9D', '#13AEA3', '#999FCD', '#DFEED5', '#000000'];

export function LedsPanel() {
  const [rgb, setRgb] = useState([0, 0, 0]);
  const [fade, setFade] = useState('linear-medium');
  const timer = useRef<ReturnType<typeof setTimeout> | undefined>(undefined);
  const led = useStore((s) => s.status?.led ?? null);
  const typeLabel = LED_TYPES.find((t) => t.id === led?.type)?.label ?? led?.type ?? '—';

  const push = (c: number[]) => {
    clearTimeout(timer.current);
    timer.current = setTimeout(() => {
      send({ t: 'led', r: c[0], g: c[1], b: c[2] });
    }, DEBOUNCE);
  };
  useEffect(() => () => clearTimeout(timer.current), []);

  const setChannel = (i: number, v: number) => {
    const c = rgb.slice();
    c[i] = v;
    setRgb(c);
    push(c);
  };
  const hex = `#${rgb.map((v) => v.toString(16).padStart(2, '0')).join('')}`;

  return (
    <Box
      title="LEDs"
      color="amber"
      right={
        <span class="muted small" title="Count and type are set in the settings">
          {led ? `${led.count} × ${typeLabel}` : '—'}
        </span>
      }
    >
      <div class="led-row">
        <input
          class="led-swatch"
          type="color"
          value={hex}
          aria-label="LED colour"
          onInput={(e) => {
            const v = (e.target as HTMLInputElement).value;
            const c = [parseInt(v.slice(1, 3), 16), parseInt(v.slice(3, 5), 16), parseInt(v.slice(5, 7), 16)];
            setRgb(c);
            push(c);
          }}
        />
        <div class="sliders">
          {(['r', 'g', 'b'] as const).map((k, i) => (
            <label class="field slider">
              <span class="mono">{k}</span>
              <input type="range" min={0} max={255} step={1} value={rgb[i]} onInput={(e) => setChannel(i, Number((e.target as HTMLInputElement).value))} />
              <span class="mono val">{rgb[i]}</span>
            </label>
          ))}
        </div>
      </div>
      <div class="row wrap">
        {PRESETS.map((p) => (
          <button
            key={p}
            class="swatch"
            style={{ background: p }}
            aria-label={`Set ${p}`}
            onClick={() => {
              const c = [parseInt(p.slice(1, 3), 16), parseInt(p.slice(3, 5), 16), parseInt(p.slice(5, 7), 16)];
              setRgb(c);
              push(c);
            }}
          />
        ))}
        <button
          class="btn tiny"
          onClick={() => {
            const c = [0, 0, 0];
            setRgb(c);
            push(c);
          }}
        >
          Off
        </button>
      </div>
      <label class="field">
        <span>Fade mode</span>
        <select class="input" value={fade} onChange={(e) => {
            const v = (e.target as HTMLSelectElement).value;
            setFade(v);
            send({ t: 'cmd', id: nextId(), line: `led fade ${v}` });
          }}>
          {FADES.map((f) => (
            <option key={f} value={f}>
              {f}
            </option>
          ))}
        </select>
      </label>
    </Box>
  );
}
