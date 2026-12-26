// Renders the program icon (the tape of docs/brand/lobby-tapes/app/svg) at each Windows icon size into PNGs.
// node tools/make-icon.js <out-dir>; then tools/make-icon.py packs the .ico.
const { chromium } = require('playwright');
const fs = require('fs'), path = require('path');
const out = process.argv[2];
const svg = (name) => fs.readFileSync(path.join(__dirname, '../docs/brand/lobby-tapes/app/svg', name + '.svg'), 'utf8');
(async () => {
  const b = await chromium.launch();
  const p = await b.newPage();
  for (const s of [16, 20, 24, 32, 40, 48, 64, 128, 256]) {
    const [name, h] = s < 40 ? ['tape-small', s] : s < 96 ? ['tape-medium', s / 1.5] : ['tape-large', s * 0.64];
    await p.setViewportSize({ width: s, height: s });
    await p.setContent(`<html><body style="margin:0;background:transparent;display:flex;align-items:center;height:${s}px">${svg(name).replace('<svg', `<svg width="${s}" height="${h}"`)}</body></html>`);
    await p.screenshot({ path: `${out}/icon-${s}.png`, omitBackground: true });
  }
  await b.close();
})();
