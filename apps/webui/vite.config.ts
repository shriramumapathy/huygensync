// The daemon serves exactly three files (index.html, app.js, style.css) with a strict content security
// policy and no network access, so the build is one script and one stylesheet, everything else inlined.
import react from '@vitejs/plugin-react';
import type { Plugin } from 'vite';
import { defineConfig } from 'vitest/config';

// Astryx writes the rules its popovers and tooltips slide by into a <style> element when the first one
// opens, unless an element with this id exists. The page's policy forbids inline styles, so the rules go
// into style.css at build time and the stylesheet link carries the id.
const SLIDE_RULES_ID = 'astryx-layer-slide-rules';
function astryxSlideRules(): Plugin {
  return {
    name: 'huysync-astryx-slide-rules',
    enforce: 'post',
    transformIndexHtml(html) {
      return html.replace(/<link rel="stylesheet"([^>]*)>/, `<link rel="stylesheet" id="${SLIDE_RULES_ID}"$1>`);
    },
    async generateBundle(_options, bundle) {
      const css = Object.values(bundle).find((a) => a.type === 'asset' && a.fileName === 'style.css');
      if (!css || css.type !== 'asset') return;
      const mod = (await import('./node_modules/@astryxdesign/core/dist/Layer/layerSlideRules.js')) as {
        slideRulesCss: () => string;
        SLIDE_RULES_ID: string;
      };
      if (mod.SLIDE_RULES_ID !== SLIDE_RULES_ID) this.error('Astryx renamed its slide rules: update vite.config.ts');
      css.source = `${String(css.source)}\n${mod.slideRulesCss()}\n`;
    },
  };
}

export default defineConfig({
  plugins: [react(), astryxSlideRules()],
  base: './',
  build: {
    outDir: 'dist',
    emptyOutDir: true,
    cssCodeSplit: false,
    assetsInlineLimit: 100_000_000,
    modulePreload: false,
    rollupOptions: {
      output: {
        entryFileNames: 'app.js',
        assetFileNames: 'style.css',
        inlineDynamicImports: true,
      },
    },
  },
  test: {
    include: ['src/**/*.test.ts', 'scripts/**/*.test.mjs'],
    environment: 'node',
  },
});
