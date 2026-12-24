// A few hand-drawn inline icons (no icon pack).

export function IconRefresh({ size = 16 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
      <path d="M20 11a8 8 0 1 0-2.3 6.3" />
      <path d="M20 5v6h-6" />
    </svg>
  );
}

export function IconWifi({ size = 16 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" aria-hidden="true">
      <path d="M2.5 9a14 14 0 0 1 19 0" />
      <path d="M6 12.8a9 9 0 0 1 12 0" />
      <path d="M9.5 16.6a4.2 4.2 0 0 1 5 0" />
      <circle cx="12" cy="20" r="1.3" fill="currentColor" />
    </svg>
  );
}

export function IconPen({ size = 16 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
      <path d="M4 20l4-1 11-11-3-3L5 16l-1 4z" />
      <path d="M13 8l3 3" />
    </svg>
  );
}

export function IconEraser({ size = 16 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
      <path d="M8 19l-5-5 9.5-9.5a2 2 0 0 1 2.8 0l4.2 4.2a2 2 0 0 1 0 2.8L12 19H8z" />
      <path d="M9.5 7.5l7 7" />
      <path d="M4 22h16" />
    </svg>
  );
}

/** Small decorative four-point star in the 40C3 style (optional ornament). */
export function DecoStar({ size = 14 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 54.1 54.1" fill="currentColor" aria-hidden="true">
      <polygon points="27.1 0 34.4 19.8 54.1 27.1 34.4 34.4 27.1 54.1 19.8 34.4 0 27.1 19.8 19.8 27.1 0" />
    </svg>
  );
}

export function DecoSquares({ size = 16 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 56.9 54.1" fill="currentColor" aria-hidden="true">
      <path d="M28.5,0H0v54.1h56.9V0H28.5z M54.7,51.9h-24V2.3h24V51.9z" />
    </svg>
  );
}

export function IconGear({ size = 16 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
      <circle cx="12" cy="12" r="3.2" />
      <path d="M12 2.5v2.6M12 18.9v2.6M21.5 12h-2.6M5.1 12H2.5M18.7 5.3l-1.8 1.8M7.1 16.9l-1.8 1.8M18.7 18.7l-1.8-1.8M7.1 7.1 5.3 5.3" />
    </svg>
  );
}

export function IconClose({ size = 16 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" aria-hidden="true">
      <path d="M5 5l14 14M19 5 5 19" />
    </svg>
  );
}

export function IconUsers({ size = 16 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
      <circle cx="8.5" cy="8" r="3.2" />
      <path d="M2.8 19.5c0-3.2 2.6-5.4 5.7-5.4s5.7 2.2 5.7 5.4" />
      <circle cx="17" cy="9" r="2.4" />
      <path d="M16.2 14.3c2.8-.2 5 1.7 5 4.4" />
    </svg>
  );
}
