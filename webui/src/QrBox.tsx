import { qrEncode } from './qr';

/** QR code of the page URL so people at the booth can open the UI on their phone. */
export function QrBox({ url }: { url: string }) {
  let qr;
  try {
    qr = qrEncode(url);
  } catch {
    return null;
  }
  const n = qr.size;
  const quiet = 2;
  const cells: string[] = [];
  for (let r = 0; r < n; r++) {
    for (let c = 0; c < n; c++) if (qr.get(r, c)) cells.push(`M${c + quiet} ${r + quiet}h1v1h-1z`);
  }
  const total = n + quiet * 2;
  return (
    <div class="qr">
      <svg viewBox={`0 0 ${total} ${total}`} shape-rendering="crispEdges" role="img" aria-label={`QR code for ${url}`}>
        <rect width={total} height={total} fill="#DFEED5" />
        <path d={cells.join('')} fill="#031202" />
      </svg>
      <div class="qr-text">
        <div class="qr-title">Scan to open</div>
        <div class="qr-url">{url.replace(/^https?:\/\//, '')}</div>
      </div>
    </div>
  );
}
