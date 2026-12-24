import { useEffect } from 'preact/hooks';
import { api } from './api';
import { DisplayPreview } from './DisplayPreview';
import { ModeSwitcher } from './ModeSwitcher';
import { QrBox } from './QrBox';
import { TopBar } from './TopBar';
import { LifePanel } from './panels/Life';
import { LedsPanel } from './panels/Leds';
import { PongPanel } from './panels/Pong';
import { FahrplanBox, SchedulePanel } from './panels/Schedule';
import { SettingsOverlay } from './panels/Settings';
import { ClockPanel } from './panels/Clock';
import { TerminalPanel } from './panels/Terminal';
import { CanvasPanel, TickerPanel } from './panels/Ticker';
import { GenericPanel } from './panels/Generic';
import { connect, disconnect } from './socket';
import { setTab, store } from './store';
import { useStore } from './useStore';
import { isKnownMode, modeLabel } from './types';
import type { KnownMode, Mode } from './types';

// what this UI offers for the modes it knows; any other mode gets the
// terminal and the preview
const PANELS: Record<KnownMode, preact.ComponentType> = {
  ticker: TickerPanel,
  canvas: CanvasPanel,
  life: LifePanel,
  pong: PongPanel,
  schedule: SchedulePanel,
  clock: ClockPanel,
};

// The modes the device reports, when it reports them (older firmware does not).
function modesOf(status: { modes?: unknown } | null): Mode[] | null {
  const list = status?.modes;
  if (!Array.isArray(list)) return null;
  const modes = list.filter((m): m is Mode => typeof m === 'string' && m.length > 0);
  return modes.length ? modes : null;
}

export function App() {
  useEffect(() => {
    connect();
    const poll = () => {
      api
        .status()
        .then((s) => store.set({ status: s, modes: modesOf(s) ?? store.state.modes }))
        .catch(() => {});
    };
    poll();
    const t = setInterval(poll, 10_000);

    // Everything the controller puts on the panel comes over the socket. The
    // preview also compares against /api/frame now and then, so a frame that
    // got lost on the way can never leave the preview behind the real dots.
    const sync = () =>
      api
        .frame()
        .then((f) => {
          if (!f.length) return;
          const last = store.state.serverFrame;
          const same = !!last && last.length === f.length && last.every((b, i) => b === f[i]);
          if (!same) store.set({ frame: f, serverFrame: f });
        })
        .catch(() => {});
    sync();
    const s = setInterval(sync, 2000);
    return () => {
      disconnect();
      clearInterval(t);
      clearInterval(s);
    };
  }, []);

  const mode = useStore((s) => s.st?.mode ?? s.status?.mode ?? null);
  const tab = useStore((s) => s.tab);
  const modes = useStore((s) => s.modes);
  const notice = useStore((s) => s.notice);
  const hello = useStore((s) => s.hello);
  // after a (re)connect the device may have rebooted with another setup:
  // refresh the status at once instead of waiting for the next poll
  useEffect(() => {
    api
      .status()
      .then((s) => store.set({ status: s, modes: modesOf(s) ?? store.state.modes }))
      .catch(() => {});
  }, [hello]);

  const slave = useStore((s) => s.hello?.boards ?? 0) > 1 && !!(hello && hello.board && hello.board > 1);

  // follow mode changes made elsewhere (telnet, another phone, idle timeout)
  useEffect(() => {
    if (mode && mode !== tab) setTab(mode);
  }, [mode]);

  // a tab the device does not have (switched off in its firmware) falls back
  // to the ticker
  const active: Mode = modes.includes(tab) ? tab : modes.includes('ticker') ? 'ticker' : modes[0];
  const Panel = isKnownMode(active) ? PANELS[active] : GenericPanel;
  const url = location.href;

  return (
    <>
      <div class="sticky">
        <TopBar mode={mode ? modeLabel(mode) : '…'} />
        <DisplayPreview mode={mode ?? active} />
        {slave && (
          <p class="hint chain-note">
            This is board {hello?.board} of {hello?.boards} in the RS485 chain. Board 1 runs the modes; this board only shows its part of the
            picture. Its setup is in the settings (gear icon).
          </p>
        )}
      </div>

      <main class="layout">
        <div class="col">
          <ModeSwitcher active={active} />
          <Panel key={active} name={active} />
          <TerminalPanel />
          {modes.includes('schedule') && <FahrplanBox />}
        </div>
        <div class="col">
          <LedsPanel />
          <QrBox url={url} />
          <footer class="footer">
            flip · dot · flip · dot{hello ? ` · fw ${hello.version}` : ''}
          </footer>
        </div>
      </main>

      <SettingsOverlay />

      {notice && (
        <div class={`toast ${notice.kind}`} role="status">
          {notice.text}
        </div>
      )}
    </>
  );
}
