import { useStore } from './useStore';
import { IconGear, IconWifi } from './icons';
import { store } from './store';
import type { DisplayInfo } from './types';

function fmtUptime(s: number): string {
  const d = Math.floor(s / 86400);
  const h = Math.floor((s % 86400) / 3600);
  const m = Math.floor((s % 3600) / 60);
  return d ? `${d}d ${h}h` : h ? `${h}h ${m}m` : `${m}m ${s % 60}s`;
}

function describeDisplay(display: DisplayInfo | null, hello: { w: number; panel_w?: number } | null): string {
  const width = display?.width ?? hello?.w ?? 112;
  const panelW = display?.panel_w ?? hello?.panel_w ?? 28;
  const panels = Math.max(1, Math.round(width / panelW));
  const boards = display?.boards ?? 1;
  if (boards > 1) return `${boards} boards · ${panels} panels`;
  return `${panels} panel${panels === 1 ? '' : 's'}`;
}

export function TopBar({ mode }: { mode: string }) {
  const conn = useStore((s) => s.conn);
  const retries = useStore((s) => s.retries);
  const hello = useStore((s) => s.hello);
  const status = useStore((s) => s.status);
  const st = useStore((s) => s.st);
  const wifi = status?.wifi;
  const offline = st?.nodes?.filter((n) => !n.online).length ?? status?.nodes?.filter((n) => !n.online).length ?? 0;
  const displayLabel = describeDisplay(status?.display ?? null, hello);
  const connLabel = conn === 'online' ? 'online' : conn === 'connecting' ? 'connecting' : retries > 1 ? `retry ${retries}` : 'offline';

  return (
    <header class="topbar">
      <div class="topbar-row">
        <h1 class="title">
          Flip<span class="title-accent">dot</span>
        </h1>
        <div class="topbar-actions">
          <div class="mode-badge" aria-live="polite">
            <span class="mode-label">mode</span>
            <span class="mode-name">{mode}</span>
          </div>
          <button class="btn icon gear" aria-label="Open settings" title="Settings" onClick={() => store.set({ settingsOpen: true })}>
            <IconGear size={18} />
          </button>
        </div>
      </div>
      <div class="chips">
        <span class={`chip chip-conn ${conn}`} title="WebSocket /ws">
          <span class="dot" />
          {connLabel}
        </span>
        <span class={`chip${wifi?.connected ? '' : ' warn'}`} title={wifi?.connected ? `RSSI ${wifi.rssi} dBm` : 'Wi-Fi'}>
          <IconWifi size={13} />
          {wifi ? (wifi.connected ? wifi.ssid || 'connected' : wifi.enabled ? 'no wifi' : 'wifi off') : 'wifi ?'}
        </span>
        <span class={`chip${offline ? ' warn' : ''}`} title={hello ? `version ${hello.version}` : ''}>
          {displayLabel}
          {offline ? ` (${offline} off)` : ''}
        </span>
        {st && (
          <span class="chip" title="generation / population / fps">
            {st.fps} fps
          </span>
        )}
      </div>
      {status && (
        <div class="statusline">
          {status.hostname}
          {status.ip ? ` · ${status.ip}` : ''} · up {fmtUptime(status.uptime)} · v{status.version} · {st?.clients ?? status.clients} client{(st?.clients ?? status.clients) === 1 ? '' : 's'}
        </div>
      )}
    </header>
  );
}
