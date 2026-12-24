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
import { connect, disconnect } from './socket';
import { setTab, store } from './store';
import { useStore } from './useStore';
import { MODES } from './types';
import type { Mode } from './types';

const PANELS: Record<Mode, preact.ComponentType> = {
  ticker: TickerPanel,
  canvas: CanvasPanel,
  life: LifePanel,
  pong: PongPanel,
  schedule: SchedulePanel,
  clock: ClockPanel,
};

function isMode(m: unknown): m is Mode {
  return MODES.includes(m as Mode);
}

export function App() {
  useEffect(() => {
    connect();
    const poll = () => {
      api
        .status()
        .then((s) => store.set({ status: s }))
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
  const notice = useStore((s) => s.notice);
  const hello = useStore((s) => s.hello);
  // after a (re)connect the device may have rebooted with another setup:
  // refresh the status at once instead of waiting for the next poll
  useEffect(() => {
    api
      .status()
      .then((s) => store.set({ status: s }))
      .catch(() => {});
  }, [hello]);

  const slave = useStore((s) => s.hello?.boards ?? 0) > 1 && !!(hello && hello.board && hello.board > 1);

  // follow mode changes made elsewhere (telnet, another phone, idle timeout)
  useEffect(() => {
    if (mode && isMode(mode) && mode !== tab) setTab(mode);
  }, [mode]);

  const active: Mode = isMode(tab) ? tab : 'ticker';
  const Panel = PANELS[active];
  const url = location.href;

  return (
    <>
      <div class="sticky">
        <TopBar mode={mode ?? '…'} />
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
          <Panel key={active} />
          <TerminalPanel />
          <FahrplanBox />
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
