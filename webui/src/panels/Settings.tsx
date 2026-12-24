// The settings live in an overlay: a viewport over the page that scrolls on
// its own, so the preview and the mode panel stay where they are.  It holds
// everything that is configured once per event (display, LEDs, time zone,
// Fahrplan source, device name, Wi-Fi) instead of filling the main page.
import { useEffect, useState } from 'preact/hooks';
import { api } from '../api';
import { IconClose } from '../icons';
import { store, toast } from '../store';
import { useStore } from '../useStore';
import { LED_TYPES, modeLabel } from '../types';
import type { Mode, Network, Settings } from '../types';
import { DisplaySetup } from './DisplaySetup';
import { InlineStatus } from './Schedule';

const TRANSITIONS = ['ltr', 'rtl', 'random', 'down', 'up'];

const DEFAULTS: Settings = {
  hostname: 'flipdot',
  default_mode: 'life',
  flip_speed: 2000,
  transition: 'ltr',
  idle_timeout: 300,
  topology: 'module',
  panels: 4,
  chain: { addr: 1, count: 1 },
  schedule: { url: '', token: '', lookahead: 60 },
  led_type: 'ws2812',
  led_count: 36,
  timezone: 'CET-1CEST,M3.5.0,M10.5.0/3',
};

// POSIX TZ strings (what the device understands) for the zones people at a
// European congress usually ask for; everything else goes in as text.
const ZONES: { label: string; tz: string }[] = [
  { label: 'Germany / Netherlands / France / Switzerland / Spain', tz: 'CET-1CEST,M3.5.0,M10.5.0/3' },
  { label: 'United Kingdom / Ireland / Portugal', tz: 'GMT0BST,M3.5.0/1,M10.5.0' },
  { label: 'Finland / Greece / Ukraine / Romania', tz: 'EET-2EEST,M3.5.0/3,M10.5.0/4' },
  { label: 'USA Eastern', tz: 'EST5EDT,M3.2.0,M11.1.0' },
  { label: 'USA Pacific', tz: 'PST8PDT,M3.2.0,M11.1.0' },
  { label: 'Japan', tz: 'JST-9' },
  { label: 'Australia (Sydney)', tz: 'AEST-10AEDT,M10.1.0,M4.1.0/3' },
  { label: 'UTC', tz: 'UTC0' },
];

function num(v: string | number | undefined, fallback: number): number {
  const n = typeof v === 'number' ? v : Number(v);
  return Number.isFinite(n) ? n : fallback;
}

function clamp(n: number, min: number, max: number): number {
  return Math.min(max, Math.max(min, n));
}

function Section({ title, children }: { title: string; children: preact.ComponentChildren }) {
  return (
    <section class="ov-section">
      <h3 class="sub">{title}</h3>
      {children}
    </section>
  );
}

export function SettingsOverlay() {
  const open = useStore((s) => s.settingsOpen);
  const [epoch, setEpoch] = useState(0);
  const close = () => store.set({ settingsOpen: false });

  useEffect(() => {
    if (!open) return;
    setEpoch((n) => n + 1);
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Escape') close();
    };
    window.addEventListener('keydown', onKey);
    const before = document.body.style.overflow;
    document.body.style.overflow = 'hidden';
    return () => {
      window.removeEventListener('keydown', onKey);
      document.body.style.overflow = before;
    };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [open]);

  if (!open) return null;
  return (
    <div
      class="overlay"
      onClick={(e) => {
        if (e.target === e.currentTarget) close();
      }}
    >
      <div class="overlay-viewport" role="dialog" aria-modal="true" aria-labelledby="settings-title">
        <div class="overlay-head">
          <h2 id="settings-title" class="overlay-title">
            Settings
          </h2>
          <button class="btn icon" aria-label="Close settings" title="Close (Esc)" onClick={close}>
            <IconClose />
          </button>
        </div>
        <SettingsForm key={epoch} />
      </div>
    </div>
  );
}

function SettingsForm() {
  const [s, setS] = useState<Settings>(DEFAULTS);
  const [loaded, setLoaded] = useState(false);
  const [tokenTouched, setTokenTouched] = useState(false);
  const [tokenSet, setTokenSet] = useState(false);
  const [busy, setBusy] = useState(false);
  const [msg, setMsg] = useState<{ ok: string; err: string }>({ ok: '', err: '' });
  const online = useStore((st) => st.conn !== 'offline');
  const led = useStore((st) => st.status?.led ?? null);
  // only the modes of this firmware can be the default one
  const modes = useStore((st) => st.modes);
  const defaultMode = modes.includes(s.default_mode) ? s.default_mode : modes[0];

  const load = async () => {
    try {
      const d = await api.settings();
      setS({
        ...DEFAULTS,
        ...d,
        chain: { ...DEFAULTS.chain, ...(d.chain ?? {}) },
        schedule: { ...DEFAULTS.schedule, ...(d.schedule ?? {}) },
      });
      if (d.topology !== 'rs485' && d.topology !== 'module') setS((p) => ({ ...p, topology: 'module' }));
      setTokenSet(!!d.schedule?.token);
      setTokenTouched(false);
      setLoaded(true);
    } catch (e) {
      setMsg({ ok: '', err: `Could not load settings: ${e instanceof Error ? e.message : String(e)}` });
      setLoaded(true);
    }
  };
  useEffect(() => {
    void load();
  }, []);

  const set = (patch: Partial<Settings>) => setS((p) => ({ ...p, ...patch }));
  const setSched = (patch: Partial<Settings['schedule']>) => setS((p) => ({ ...p, schedule: { ...p.schedule, ...patch } }));

  const save = async () => {
    setBusy(true);
    setMsg({ ok: '', err: '' });
    try {
      // Never send an untouched token field: "" clears it on the device.
      const body: Settings = { ...s, default_mode: defaultMode, schedule: { ...s.schedule } };
      if (!tokenTouched) delete (body.schedule as Partial<Settings['schedule']>).token;
      const saved = await api.saveSettings(body);
      // the device tells us whether a reboot is needed to apply the hardware setup
      setS((p) => ({ ...p, reboot_needed: !!saved?.reboot_needed }));
      setTokenSet(!!s.schedule.token);
      setTokenTouched(false);
      setMsg({ ok: saved?.reboot_needed ? 'Saved. The display, hostname and LED setup apply after a reboot.' : 'Saved.', err: '' });
      toast('Settings saved');
    } catch (e) {
      setMsg({ ok: '', err: `Save failed: ${e instanceof Error ? e.message : String(e)}` });
    } finally {
      setBusy(false);
    }
  };

  if (!loaded) return <div class="overlay-body">Loading…</div>;

  const zone = ZONES.find((z) => z.tz === s.timezone);

  return (
    <>
      <div class="overlay-body">
        <Section title="Display">
          <DisplaySetup s={s} set={set} onRebooted={() => void load()} heading={false} />
          <div class="grid2">
            <label class="field">
              <span>Flip speed (px/s)</span>
              <input class="input" type="number" min={10} max={100000} step={10} value={num(s.flip_speed, 2000)} onInput={(e) => set({ flip_speed: num((e.target as HTMLInputElement).value, 2000) })} />
            </label>
            <label class="field">
              <span>Transition</span>
              <select class="input" value={s.transition} onChange={(e) => set({ transition: (e.target as HTMLSelectElement).value })}>
                {TRANSITIONS.map((t) => (
                  <option key={t} value={t}>
                    {t}
                  </option>
                ))}
              </select>
            </label>
          </div>
          <p class="hint">The preview on the page shows the displays as they are wired: one bezel per module, one frame per board in an RS485 chain. The number of modules decides how the modes lay out: 16 dot letters on three or more modules, two 7 dot lines on two, one line on a single module.</p>
        </Section>

        <Section title="LEDs">
          <div class="grid2">
            <label class="field">
              <span>
                Count <b>{s.led_count}</b>
              </span>
              <div class="stepper">
                <button class="btn" aria-label="Fewer LEDs" disabled={s.led_count <= 1} onClick={() => set({ led_count: clamp(s.led_count - 1, 1, 300) })}>
                  −
                </button>
                <input
                  class="input"
                  type="number"
                  min={1}
                  max={300}
                  step={1}
                  value={num(s.led_count, 36)}
                  aria-label="Number of LEDs"
                  onInput={(e) => set({ led_count: clamp(num((e.target as HTMLInputElement).value, 36), 1, 300) })}
                />
                <button class="btn" aria-label="More LEDs" disabled={s.led_count >= 300} onClick={() => set({ led_count: clamp(s.led_count + 1, 1, 300) })}>
                  +
                </button>
              </div>
            </label>
            <label class="field">
              <span>Type</span>
              <select class="input" value={s.led_type} onChange={(e) => set({ led_type: (e.target as HTMLSelectElement).value as Settings['led_type'] })}>
                {LED_TYPES.map((t) => (
                  <option key={t.id} value={t.id}>
                    {t.label}
                  </option>
                ))}
              </select>
            </label>
          </div>
          <p class="hint">
            {LED_TYPES.find((t) => t.id === s.led_type)?.hint}. Running now: {led ? `${led.count} × ${led.type}` : '—'}. Applies after a reboot.
          </p>
        </Section>

        <Section title="Clock">
          <label class="field">
            <span>Time zone</span>
            <select class="input" value={zone ? s.timezone : 'custom'} onChange={(e) => set({ timezone: (e.target as HTMLSelectElement).value })}>
              {ZONES.map((z) => (
                <option key={z.tz} value={z.tz}>
                  {z.label}
                </option>
              ))}
              <option value="custom">Other (POSIX TZ string)</option>
            </select>
          </label>
          {!zone && (
            <label class="field">
              <span>POSIX TZ string</span>
              <input class="input mono" value={s.timezone} placeholder="CET-1CEST,M3.5.0,M10.5.0/3" onInput={(e) => set({ timezone: (e.target as HTMLInputElement).value })} />
            </label>
          )}
          <p class="hint">The device gets the time over the network (SNTP); the zone decides what the clock and the Fahrplan show.</p>
        </Section>

        {modes.includes('schedule') && (
        <Section title="Fahrplan source">
          <label class="field">
            <span>Schedule URL</span>
            <input class="input mono" type="url" value={s.schedule.url} placeholder="https://api.events.ccc.de/congress/2026" onInput={(e) => setSched({ url: (e.target as HTMLInputElement).value })} />
          </label>
          <div class="grid2">
            <label class="field">
              <span>Token {tokenSet && !tokenTouched ? '(set — leave untouched to keep)' : ''}</span>
              <input
                class="input"
                type="password"
                value={s.schedule.token}
                autocomplete="off"
                placeholder={tokenSet ? '••••••••' : 'none'}
                onInput={(e) => {
                  setTokenTouched(true);
                  setSched({ token: (e.target as HTMLInputElement).value });
                }}
              />
            </label>
            <label class="field">
              <span>Lookahead (min)</span>
              <input class="input" type="number" min={0} max={1440} step={5} value={num(s.schedule.lookahead, 60)} onInput={(e) => setSched({ lookahead: clamp(num((e.target as HTMLInputElement).value, 60), 0, 1440) })} />
            </label>
          </div>
          <p class="hint">Enter a token and save to set it; clear the field and save to remove it. An untouched field is left as is.</p>
        </Section>
        )}

        <Section title="Device">
          <div class="grid2">
            <label class="field">
              <span>Hostname</span>
              <input class="input" value={s.hostname} onInput={(e) => set({ hostname: (e.target as HTMLInputElement).value })} />
            </label>
            <label class="field">
              <span>Default mode</span>
              <select class="input" value={defaultMode} onChange={(e) => set({ default_mode: (e.target as HTMLSelectElement).value as Mode })}>
                {modes.map((m) => (
                  <option key={m} value={m}>
                    {modeLabel(m)}
                  </option>
                ))}
              </select>
            </label>
            <label class="field">
              <span>Idle timeout (s, 0 = off)</span>
              <input class="input" type="number" min={0} max={86400} step={10} value={num(s.idle_timeout, 300)} onInput={(e) => set({ idle_timeout: num((e.target as HTMLInputElement).value, 300) })} />
            </label>
          </div>
          <p class="hint">After the idle timeout the display goes back to the default mode.</p>
        </Section>

        <Section title="Wi-Fi">
          <WifiBox />
        </Section>
      </div>

      <div class="overlay-foot">
        <div class="status">
          <InlineStatus ok={msg.ok} err={msg.err} />
        </div>
        <div class="row">
          <button class="btn" onClick={() => void load()} disabled={busy}>
            Reload
          </button>
          <button class="btn primary" onClick={() => void save()} disabled={busy || !online}>
            {busy ? 'Saving…' : 'Save'}
          </button>
        </div>
      </div>
    </>
  );
}

function WifiBox() {
  const [nets, setNets] = useState<Network[] | null>(null);
  const [scanning, setScanning] = useState(false);
  const [ssid, setSsid] = useState('');
  const [pass, setPass] = useState('');
  const [busy, setBusy] = useState(false);
  const [msg, setMsg] = useState<{ ok: string; err: string }>({ ok: '', err: '' });
  const current = useStore((s) => s.status?.wifi?.ssid ?? '');

  const scan = async () => {
    setScanning(true);
    setMsg({ ok: '', err: '' });
    try {
      const list = await api.networks();
      setNets([...list].sort((a, b) => b.rssi - a.rssi));
      if (list.length && !ssid) setSsid(list[0].ssid);
    } catch (e) {
      setMsg({ ok: '', err: `Scan failed: ${e instanceof Error ? e.message : String(e)}` });
    } finally {
      setScanning(false);
    }
  };

  const save = async () => {
    if (!ssid) {
      setMsg({ ok: '', err: 'Pick or type an SSID.' });
      return;
    }
    setBusy(true);
    setMsg({ ok: '', err: '' });
    try {
      await api.saveWifi(ssid, pass);
      setPass('');
      setMsg({ ok: `Saved "${ssid}". The device reconnects now — it may be reachable under a new address.`, err: '' });
    } catch (e) {
      setMsg({ ok: '', err: `Save failed: ${e instanceof Error ? e.message : String(e)}` });
    } finally {
      setBusy(false);
    }
  };

  return (
    <>
      <div class="row">
        <button class="btn" onClick={() => void scan()} disabled={scanning}>
          {scanning ? 'Scanning…' : nets ? 'Scan again' : 'Scan networks'}
        </button>
        {current && <span class="muted small">connected: {current}</span>}
      </div>
      {nets && (
        <ul class="nets" role="radiogroup" aria-label="Networks">
          {nets.map((n) => (
            <li key={n.ssid}>
              <label class={`net${n.ssid === ssid ? ' on' : ''}`}>
                <input type="radio" name="net" checked={n.ssid === ssid} onChange={() => setSsid(n.ssid)} />
                <span class="net-ssid">{n.ssid || '(hidden)'}</span>
                <span class="bars" aria-label={`signal ${n.rssi} dBm`}>
                  {[0, 1, 2, 3].map((i) => (
                    <i class={n.rssi > -75 + i * 10 ? 'on' : ''} />
                  ))}
                </span>
                <span class="muted small">{n.auth ? 'secured' : 'open'}</span>
              </label>
            </li>
          ))}
        </ul>
      )}
      <div class="grid2">
        <label class="field">
          <span>SSID</span>
          <input class="input" value={ssid} onInput={(e) => setSsid((e.target as HTMLInputElement).value)} autocomplete="off" />
        </label>
        <label class="field">
          <span>Password</span>
          <input class="input" type="password" value={pass} onInput={(e) => setPass((e.target as HTMLInputElement).value)} autocomplete="off" />
        </label>
      </div>
      <div class="row">
        <button class="btn primary" onClick={() => void save()} disabled={busy || !ssid}>
          {busy ? 'Saving…' : 'Save Wi-Fi'}
        </button>
      </div>
      <InlineStatus ok={msg.ok} err={msg.err} />
    </>
  );
}
