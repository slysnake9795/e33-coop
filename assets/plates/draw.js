// Draws the plates' pictures (*.png in this folder), the look Dan approved on 2026-12-31. Run: node assets/plates/draw.js   Needs Playwright.
// Every picture is the same tile: 36 x 48 units with the 24 x 36 plate at (6, 5), room for its shadow and for the tilt. native/ui/plates_ui.cpp uses these sizes.
const { chromium } = require('playwright');
const path = require('path');
const outline = 'M4 1 H20 L23 5 V29 L19 35 H5 L1 29 V5 Z';
const left = 'M4 1 H12 L9 9 L14 15 L10 23 L13 35 H5 L1 29 V5 Z', right = 'M12 1 H20 L23 5 V29 L19 35 H13 L10 23 L14 15 L9 9 Z';
const rivets = (kind, xs) => xs.flatMap(x => [6.5, 28].map(y => `<circle cx="${x}" cy="${y}" r="2" fill="url(#riv-${kind})" stroke="#1a100a" stroke-width=".5"/>`)).join('');
const body = (kind, d = outline, xs = [5.5, 18.5]) => `<path d="${d}" fill="url(#${kind})" stroke="#1c1008" stroke-width="1.3"/>${rivets(kind, xs)}`;
const whole = kind => `<path d="${outline}" fill="url(#${kind})" stroke="#1c1008" stroke-width="1.3"/><path d="M5 2.6 H19.4 L21.6 5.6" fill="none" stroke="#fff" stroke-opacity=".45" stroke-width=".9"/>
  <path d="M8 11 H16 M8 23.5 H16" stroke="#000" stroke-opacity=".3"/><path d="M7 14 l4 -1 M13 19 l4 -1.4 M8 20 l2.6 -.4" stroke="#fff" stroke-opacity=".18" stroke-width=".8"/>${rivets(kind, [5.5, 18.5])}`;
const shadow = inner => `<g filter="url(#sh)">${inner}</g>`;
const pictures = {
  up: shadow(whole('bronze')),
  off: `<path d="${outline}" fill="#0b0a09" fill-opacity=".45" stroke="#c9a56a" stroke-opacity=".55" stroke-dasharray="3 2"/>`,
  loose: shadow(`<g transform="rotate(9 12 2)">${whole('grey')}<path d="M12 1 L9 9 L14 15 L10 23 L13 35" fill="none" stroke="#0d0b0a" stroke-width="1.3"/></g>`),
  half_left: shadow(body('bronze', left, [5.5])),
  half_right: shadow(body('bronze', right, [18.5])),
  sparks: `<g stroke="#ffd98a" stroke-width="1.3" stroke-linecap="round"><path d="M1 0 l-4 -4 M12 1 l0 -5 M23 0 l5 -4 M25 10 l4 -1 M-1 10 l-4 -1 M12 14 l-4 5 M13 14 l5 4"/></g>`,
};
const grad = (id, tag, stops) => `<${tag}>${stops.map(([o, c]) => `<stop offset="${o}" stop-color="${c}"/>`).join('')}</${tag.split(' ')[0]}>`.replace(' ', ` id="${id}" `);
const defs = `<defs>${grad('bronze', 'linearGradient x1="0" y1="0" x2="1" y2="1"', [[0, '#e3a765'], [.35, '#a9672f'], [.6, '#7c451c'], [1, '#b87a3e']])}
  ${grad('grey', 'linearGradient x1="0" y1="0" x2="1" y2="1"', [[0, '#8d8a85'], [.5, '#4c4a47'], [1, '#6d6a65']])}
  ${grad('riv-bronze', 'radialGradient cx=".35" cy=".35"', [[0, '#ffe2b0'], [1, '#6b3d18']])}${grad('riv-grey', 'radialGradient cx=".35" cy=".35"', [[0, '#c9c6c0'], [1, '#3a3836']])}
  <filter id="sh" x="-40%" y="-40%" width="180%" height="190%"><feDropShadow dx="0" dy="1" stdDeviation="1.1" flood-opacity=".75"/></filter></defs>`;
(async () => {
  const browser = await chromium.launch();
  const page = await browser.newPage({ viewport: { width: 36, height: 48 }, deviceScaleFactor: 2.5 });
  for (const [name, inner] of Object.entries(pictures)) {
    await page.setContent(`<style>body{margin:0;background:transparent}svg{display:block}</style><svg width="36" height="48" viewBox="-6 -5 36 48">${defs}${inner}</svg>`);
    await page.screenshot({ path: path.join(__dirname, name + '.png'), omitBackground: true });
  }
  await page.setViewportSize({ width: 36 * 6, height: 48 });
  if (process.argv[2]) {
    const fs = require('fs');
    await page.setContent(`<style>body{margin:0;background:#5a5650;display:flex}img{width:36px}</style>${Object.keys(pictures).map(n => `<img src="data:image/png;base64,${fs.readFileSync(path.join(__dirname, n + '.png')).toString('base64')}">`).join('')}`);
    await page.screenshot({ path: process.argv[2] });
  }
  await browser.close();
})();
