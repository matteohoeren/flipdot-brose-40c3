// REST helpers (docs/PROTOCOL.md)

export class ApiError extends Error {
  status: number;
  constructor(status: number, message: string) {
    super(message);
    this.status = status;
  }
}

async function request<T>(path: string, init?: RequestInit): Promise<T> {
  let res: Response;
  try {
    res = await fetch(path, init);
  } catch (e) {
    throw new ApiError(0, 'device unreachable');
  }
  if (!res.ok) {
    let msg = `HTTP ${res.status}`;
    try {
      const body = await res.json();
      if (body && typeof body.error === 'string') msg = body.error;
    } catch {
      /* ignore */
    }
    throw new ApiError(res.status, msg);
  }
  return (await res.json()) as T;
}

const jsonInit = (method: string, body: unknown): RequestInit => ({
  method,
  headers: { 'Content-Type': 'application/json' },
  body: JSON.stringify(body),
});

export const api = {
  status: () => request<import('./types').Status>('/api/status'),
  settings: () => request<import('./types').Settings>('/api/settings?secrets=1'),
  saveSettings: (s: import('./types').Settings) => request<import('./types').Settings>('/api/settings', jsonInit('PUT', s)),
  cmd: (line: string) => request<{ text: string }>('/api/cmd', jsonInit('POST', { line })),
  schedule: () => request<import('./types').Schedule>('/api/schedule'),
  refreshSchedule: () => request<import('./types').Schedule>('/api/schedule/refresh', { method: 'POST' }),
  networks: () => request<import('./types').Network[]>('/api/networks'),
  saveWifi: (ssid: string, password: string) =>
    request<Record<string, unknown>>('/api/wifi', jsonInit('POST', { ssid, password })),
  frame: async (): Promise<Uint8Array> => {
    const res = await fetch('/api/frame');
    if (!res.ok) throw new ApiError(res.status, `HTTP ${res.status}`);
    return new Uint8Array(await res.arrayBuffer());
  },
};
