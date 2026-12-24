import { defineConfig } from 'vite';
import { viteSingleFile } from 'vite-plugin-singlefile';

// Everything (JS, CSS, fonts) is inlined into one dist/index.html which gets
// embedded into the ESP32 flash. `publicDir` is disabled on purpose: the fonts
// in public/fonts are referenced from src/styles.css so that Vite inlines them
// as base64 data URIs instead of copying them as loose files.
export default defineConfig({
  plugins: [viteSingleFile()],
  publicDir: false,
  build: {
    target: 'es2020',
    assetsInlineLimit: 100_000_000,
    cssCodeSplit: false,
    minify: 'esbuild',
    chunkSizeWarningLimit: 2000,
  },
});
