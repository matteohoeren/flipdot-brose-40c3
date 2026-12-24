import { useEffect, useRef, useState } from 'preact/hooks';
import { appendLog } from '../store';
import { useStore } from '../useStore';
import { nextId, send } from '../socket';
import { Box } from './Ticker';

const EXAMPLES = ['status', 'mode life', 'text hello 40C3', 'mode clock', 'life rule highlife', 'led 255 80 0', 'chain status', 'whoami'];

const HELP: [string, string][] = [
  ['help', 'list commands'],
  ['status', 'device status'],
  ['mode', 'show / set mode (ticker|canvas|life|pong|schedule|clock)'],
  ['text <message>', 'ticker with a message'],
  ['draw <x> <y> <0|1> | clear|fill|invert|random', 'set pixel / canvas actions'],
  ['pen up|down, move <dx> <dy>, cursor <x> <y>', 'terminal drawing'],
  ['life pause|play|clear|random', 'game of life'],
  ['life rule conway|highlife|daynight|seeds|maze', ''],
  ['life speed <1-30>', ''],
  ['life wrap on|off', ''],
  ['pong join left|right, pong up|down|stop [side], pong leave, pong reset', ''],
  ['pong speed slow|normal|fast, paddle short|normal|long, cpu easy|normal|hard', ''],
  ['pong score <0-99, 0 = endless>, pong pause|resume', ''],
  ['clock 12h|24h, clock delay <10-250 ms>, clock up|down', 'split-flap clock'],
  ['fahrplan [refresh]', 'schedule fetch status'],
  ['panels <1-8> | chain <boards> [addr] | chain off', 'display setup (reboot to apply)'],
  ['led <r> <g> <b>', 'all LEDs, 0-255'],
  ['led fade immediate|linear-slow|linear-medium|linear-quick|slide-slow|slide-medium|slide-quick', ''],
  ['led type ws2812|ws2811|sk6812w, led count <1-300>', 'LED strip (reboot to apply)'],
  ['speed <pixels per second>', 'flip speed'],
  ['transition ltr|rtl|random|down|up', ''],
  ['default <mode>', 'default mode'],
  ['timezone <POSIX TZ>', 'time zone of the clock'],
  ['wifi | wifi ssid <ssid> | wifi pass <pw> | wifi on|off', ''],
  ['reboot', ''],
  ['whoami', ''],
];

export function TerminalPanel() {
  const log = useStore((s) => s.log);
  const online = useStore((s) => s.conn === 'online');
  const [line, setLine] = useState('');
  const [hist, setHist] = useState<string[]>([]);
  const hidx = useRef(-1);
  const listRef = useRef<HTMLDivElement>(null);
  const inputRef = useRef<HTMLInputElement>(null);

  useEffect(() => {
    const el = listRef.current;
    if (el) el.scrollTop = el.scrollHeight;
  }, [log]);

  const submit = (text: string) => {
    const t = text.trim();
    if (!t) return;
    if (!send({ t: 'cmd', id: nextId(), line: t })) return;
    appendLog({ kind: 'in', text: t });
    setHist((h) => h.concat([t]).slice(-50));
    hidx.current = -1;
    setLine('');
  };

  const onKey = (e: KeyboardEvent) => {
    if (e.key === 'ArrowUp') {
      e.preventDefault();
      if (!hist.length) return;
      hidx.current = hidx.current < 0 ? hist.length - 1 : Math.max(0, hidx.current - 1);
      setLine(hist[hidx.current]);
    } else if (e.key === 'ArrowDown') {
      e.preventDefault();
      if (hidx.current < 0) return;
      hidx.current++;
      if (hidx.current >= hist.length) {
        hidx.current = -1;
        setLine('');
      } else setLine(hist[hidx.current]);
    }
  };

  return (
    <Box
      title="Terminal"
      color="teal"
      right={
        <span class="muted small">
          {log.length} line{log.length === 1 ? '' : 's'}
        </span>
      }
    >
      <div class="term" ref={listRef} onClick={() => inputRef.current?.focus()}>
        <div class="term-lines">
          {log.length === 0 && <div class="term-line muted">— no output yet. try "status" —</div>}
          {log.map((l, i) => (
            <div key={i} class={`term-line ${l.kind}`}>
              {l.kind === 'in' ? <span class="term-prompt">&gt; </span> : null}
              <span>{l.text}</span>
            </div>
          ))}
        </div>
      </div>
      <form
        class="term-input"
        onSubmit={(e) => {
          e.preventDefault();
          submit(line);
        }}
      >
        <span class="term-prompt">&gt;</span>
        <input ref={inputRef} class="input mono" value={line} spellcheck={false} autocomplete="off" autocapitalize="off" placeholder="type a command" disabled={!online} onInput={(e) => setLine((e.target as HTMLInputElement).value)} onKeyDown={onKey} aria-label="Terminal command" />
      </form>
      <div class="chips-wrap">
        {EXAMPLES.map((c) => (
          <button key={c} class="btn tiny" disabled={!online} onClick={() => submit(c)} title={`Run "${c}"`}>
            {c}
          </button>
        ))}
      </div>
      <details class="help">
        <summary>Command reference</summary>
        <table class="help-table">
          {HELP.map(([c, d]) => (
            <tr>
              <td class="mono">{c}</td>
              <td>{d}</td>
            </tr>
          ))}
        </table>
      </details>
    </Box>
  );
}
