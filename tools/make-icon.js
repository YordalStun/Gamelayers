// Renders the app icon (logo tile) at each Windows icon size into PNGs.
// node tools/make-icon.js <out-dir>; then tools/make-icon.py packs the .ico.
const { chromium } = require('playwright');
const out = process.argv[2];
const svg = (big) => `
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 96 96" width="100%" height="100%">
 <defs>
  <linearGradient id="o" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#22d3ee"/><stop offset="1" stop-color="#a855f7"/></linearGradient>
  <linearGradient id="i" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#f472b6"/><stop offset="1" stop-color="#f59e0b"/></linearGradient>
  <linearGradient id="t" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1c1836"/><stop offset="1" stop-color="#0d0b1c"/></linearGradient>
 </defs>
 ${big ? `<rect x="4" y="4" width="88" height="88" rx="22" fill="url(#t)" stroke="rgba(255,255,255,.12)"/>
 <g transform="translate(14 14) scale(${68/96})">
  <path d="M24 18 L76 48 L24 78 Z" fill="url(#o)" stroke="url(#o)" stroke-width="6" stroke-linejoin="round"/>
  <path d="M30.2 28.8 L63.5 48 L30.2 67.2 Z" fill="#0b0a1a" opacity=".45" stroke="#0b0a1a" stroke-opacity=".45" stroke-width="4" stroke-linejoin="round"/>
  <path d="M35.4 37.8 L53.1 48 L35.4 58.2 Z" fill="url(#i)" stroke="url(#i)" stroke-width="3" stroke-linejoin="round"/>
 </g>` : `<rect x="2" y="2" width="92" height="92" rx="18" fill="#141129"/>
 <path d="M20 12 L82.4 48 L20 84 Z" fill="url(#o)" stroke="url(#o)" stroke-width="8" stroke-linejoin="round"/>
 <path d="M32.5 33.6 L57.4 48 L32.5 62.4 Z" fill="url(#i)"/>`}
</svg>`;
(async () => {
  const b = await chromium.launch();
  const p = await b.newPage();
  for (const s of [16, 20, 24, 32, 40, 48, 64, 128, 256]) {
    await p.setViewportSize({ width: s, height: s });
    await p.setContent(`<html><body style="margin:0;background:transparent">${svg(s >= 40)}</body></html>`);
    await p.screenshot({ path: `${out}/icon-${s}.png`, omitBackground: true });
  }
  await b.close();
})();
