import { Box } from './Ticker';

/** For a mode this UI has no controls for: the terminal below takes its commands. */
export function GenericPanel({ name }: { name: string }) {
  return (
    <Box title={name} color="lime">
      <p class="muted">This mode has no controls in this web UI. The display above shows it, and its commands work on the terminal below; <code>help</code> lists them.</p>
    </Box>
  );
}
