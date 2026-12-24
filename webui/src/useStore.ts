import { useEffect, useRef, useState } from 'preact/hooks';
import { store } from './store';
import type { UIState } from './types';

/** Subscribe to a slice of the store; re-renders only when the selector result changes. */
export function useStore<T>(selector: (s: UIState) => T): T {
  const [, bump] = useState(0);
  const value = selector(store.state);
  const ref = useRef(value);
  if (!Object.is(value, ref.current)) ref.current = value;

  useEffect(() => store.subscribe(() => bump((n) => (n + 1) & 0xffff)), []);

  return ref.current;
}
