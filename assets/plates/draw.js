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
// The Wards (Dan, 2027-01-01): tiles of 48 x 60 units with the Ward's own 24 x 36 at (12, 12), room for its glow and its shards. ward_worn1 to 3: more and more drained.
const gem = 'M12 -1 L23 9 L20 28 L12 37 L4 28 L1 9 Z';
const rune = color => `<path d="M12 8 V28 M7.5 14 L12 18.5 L16.5 14 M8.5 24 L12 20.5 L15.5 24" fill="none" stroke="${color}" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round"/>`;
const drained = from => `<path d="${gem}" fill="#0c1440" stroke="#050a24" stroke-width="1.6" filter="url(#sh)"/><clipPath id="low"><rect x="-12" y="${from}" width="48" height="60"/></clipPath><g clip-path="url(#low)"><path d="${gem}" fill="url(#blue)" filter="url(#glow)"/></g>${rune('#9fb8ee')}`;
const crack = d => `<path d="${d}" fill="none" stroke="#dce8ff" stroke-width="1.1"/>`;
const wards = {
  ward_up: `<path d="${gem}" fill="url(#blue)" stroke="#071038" stroke-width="1.5" filter="url(#glow)"/><path d="M12 -1 L8 11 L1 9 M12 -1 L16 11 L23 9 M8 11 L4 28 M16 11 L20 28" fill="none" stroke="#a9c8ff" stroke-opacity=".5" stroke-width=".7"/>${rune('#eef6ff')}`,
  ward_worn1: drained(9) + crack('M3 6 L9 12 L7 18'),
  ward_worn2: drained(19) + crack('M3 6 L9 12 L7 18 L14 22 M20 5 L15 11 L19 17'),
  ward_worn3: drained(28) + crack('M3 6 L9 12 L7 18 L14 22 L11 30 M20 5 L15 11 L19 17 L15 25'),
  ward_off: `<path d="${gem}" fill="#070a18" fill-opacity=".5" stroke="#8fb2ff" stroke-opacity=".75" stroke-dasharray="3 2"/>`,
  ward_burst: `<g filter="url(#glow)"><g fill="url(#blue)" stroke="#071038" stroke-width=".9"><path d="M-3 5 L5 1 L6 12 Z"/><path d="M14 -6 L21 -2 L17 7 Z"/><path d="M22 12 L31 16 L23 24 Z"/><path d="M-4 20 L5 20 L1 31 Z"/><path d="M13 27 L21 29 L14 40 Z"/></g><path d="M12 -5 v-6 M27 3 l6 -5 M-4 0 l-6 -5 M29 29 l5 4 M-5 34 l-5 4" stroke="#cfe0ff" stroke-width="1.5" stroke-linecap="round"/></g>`,
};
const grad = (id, tag, stops) => `<${tag}>${stops.map(([o, c]) => `<stop offset="${o}" stop-color="${c}"/>`).join('')}</${tag.split(' ')[0]}>`.replace(' ', ` id="${id}" `);
const defs = `<defs>${grad('bronze', 'linearGradient x1="0" y1="0" x2="1" y2="1"', [[0, '#e3a765'], [.35, '#a9672f'], [.6, '#7c451c'], [1, '#b87a3e']])}
  ${grad('grey', 'linearGradient x1="0" y1="0" x2="1" y2="1"', [[0, '#8d8a85'], [.5, '#4c4a47'], [1, '#6d6a65']])}
  ${grad('riv-bronze', 'radialGradient cx=".35" cy=".35"', [[0, '#ffe2b0'], [1, '#6b3d18']])}${grad('riv-grey', 'radialGradient cx=".35" cy=".35"', [[0, '#c9c6c0'], [1, '#3a3836']])}
  <filter id="sh" x="-40%" y="-40%" width="180%" height="190%"><feDropShadow dx="0" dy="1" stdDeviation="1.1" flood-opacity=".75"/></filter>
  ${grad('blue', 'radialGradient cx=".5" cy=".48" r=".62"', [[0, '#7fa6ff'], [.45, '#2f5cf0'], [1, '#1426a0']])}
  <filter id="glow" x="-90%" y="-70%" width="280%" height="240%"><feDropShadow dx="0" dy="0" stdDeviation="1" flood-color="#02061c" flood-opacity=".9"/><feDropShadow dx="0" dy="0" stdDeviation="3" flood-color="#5b8bff" flood-opacity=".95"/></filter></defs>`;
// The icons of frost, frozen, brittle and bleed (Dan, 2026-12-31), shock, Conductive Shock and Overloaded in the same style: tiles of 40 x 40 units. The number on them is written by the mod.
const blot = 'M20 2 C27 1 33 4 36 10 C40 16 38 22 37 28 C34 35 27 38 20 38 C12 39 6 35 3 28 C1 21 2 15 5 10 C8 4 14 2 20 2Z';
const bolt = 'M23.5 4 L10.5 22.5 H18.5 L15.5 36 L30 16 H21.5 Z';
const icons = {
  icon_frost: `<g fill="none" stroke="#bfe9ff" stroke-width="2.5" stroke-linecap="round">${[0, 60, 120].map(a => `<path transform="rotate(${a} 20 20)" d="M20 5.5V34.5M15.8 8.2L20 12.2L24.2 8.2M15.8 31.8L20 27.8L24.2 31.8"/>`).join('')}</g><circle cx="20" cy="20" r="3" fill="#fff"/>`,
  icon_frozen: `<path d="M20 4 32 12 33 27 20 36 7 27 8 12Z" fill="url(#ice)" stroke="#f2fcff" stroke-width="1.3"/><path d="M20 4 17 17 8 12M17 17 27 20 32 12M27 20 33 27M27 20 20 36M17 17 7 27" fill="none" stroke="#fff" stroke-opacity=".85" stroke-width="1.1"/>`,
  icon_brittle: `<path d="M19 4 31 11 33 26 21 36 8 28 7 12Z" fill="url(#stone)" stroke="#f4e9d6" stroke-width="1.2"/><path d="M22 4 17 13 23 18 16 26 20 36M17 13 8 15M23 18 33 20M16 26 9 28" fill="none" stroke="#1a1410" stroke-width="2"/>`,
  icon_shock: `<path d="${bolt}" fill="url(#spark)" stroke="#f3ecff" stroke-width="1.2" stroke-linejoin="round"/>`,
  icon_conductive: `<path d="M9 29 C4 20 7 9 17 6 M31 11 C36 20 33 31 23 34" fill="none" stroke="#c9b2ff" stroke-width="2.2" stroke-linecap="round"/><path d="${bolt}" fill="url(#spark)" stroke="#f3ecff" stroke-width="1.2" stroke-linejoin="round"/>`,
  icon_overload: `<path d="M20 2 L23.6 11.5 L32.7 7.3 L28.5 16.4 L38 20 L28.5 23.6 L32.7 32.7 L23.6 28.5 L20 38 L16.4 28.5 L7.3 32.7 L11.5 23.6 L2 20 L11.5 16.4 L7.3 7.3 L16.4 11.5Z" fill="url(#burst)" stroke="#fff3c4" stroke-width="1.1"/><path transform="translate(20 20) scale(.62) translate(-20 -20)" d="${bolt}" fill="#2a1746" stroke="#2a1746" stroke-width="1" stroke-linejoin="round"/>`,
  icon_bleed: `<path d="M20 4 C25 13 31 18 31 25.5 A11 11 0 0 1 9 25.5 C9 18 15 13 20 4Z" fill="url(#blood)" stroke="#ffb3a8" stroke-width="1.1"/><path d="M14 25c0 4 2 6 5 7" fill="none" stroke="#fff" stroke-opacity=".65" stroke-width="1.6" stroke-linecap="round"/>`,
};
const icon_defs = `<defs>${grad('ice', 'linearGradient x1="0" y1="0" x2="1" y2="1"', [[0, '#e8f9ff'], [.5, '#6cbbe6'], [1, '#2a6c9f']])}${grad('stone', 'linearGradient x1="0" y1="0" x2="1" y2="1"', [[0, '#f1e6d2'], [1, '#9a7f58']])}${grad('blood', 'linearGradient x1="0" y1="0" x2="0" y2="1"', [[0, '#ff6a55'], [1, '#8d0f14']])}${grad('spark', 'linearGradient x1="0" y1="0" x2="0" y2="1"', [[0, '#e6dbff'], [.5, '#a884ff'], [1, '#5b34c9']])}${grad('burst', 'linearGradient x1="0" y1="0" x2="1" y2="1"', [[0, '#fff0a8'], [.5, '#ffc53d'], [1, '#e07b12']])}</defs>`;
(async () => {
  const browser = await chromium.launch();
  const page = await browser.newPage({ viewport: { width: 36, height: 48 }, deviceScaleFactor: 2.5 });
  for (const [name, inner] of Object.entries(pictures)) {
    await page.setContent(`<style>body{margin:0;background:transparent}svg{display:block}</style><svg width="36" height="48" viewBox="-6 -5 36 48">${defs}${inner}</svg>`);
    await page.screenshot({ path: path.join(__dirname, name + '.png'), omitBackground: true });
  }
  await page.setViewportSize({ width: 48, height: 60 });
  for (const [name, inner] of Object.entries(wards)) {
    await page.setContent(`<style>body{margin:0;background:transparent}svg{display:block}</style><svg width="48" height="60" viewBox="-12 -12 48 60">${defs}${inner}</svg>`);
    await page.screenshot({ path: path.join(__dirname, name + '.png'), omitBackground: true });
  }
  const icon_page = await browser.newPage({ viewport: { width: 40, height: 40 }, deviceScaleFactor: 2.4 });
  for (const [name, inner] of Object.entries(icons)) {
    await icon_page.setContent(`<style>body{margin:0;background:transparent}svg{display:block}</style><svg width="40" height="40">${icon_defs}<path d="${blot}" fill="#0a0d11" fill-opacity=".82"/>${inner}</svg>`);
    await icon_page.screenshot({ path: path.join(__dirname, name + '.png'), omitBackground: true });
  }
  await page.setViewportSize({ width: 36 * 6 + 48 * 6, height: 60 });
  if (process.argv[2]) {
    const fs = require('fs');
    await page.setContent(`<style>body{margin:0;background:#5a5650;display:flex}img{width:36px;height:48px}img[alt^=ward]{width:48px;height:60px}</style>${[...Object.keys(pictures), ...Object.keys(wards)].map(n => `<img alt="${n}" src="data:image/png;base64,${fs.readFileSync(path.join(__dirname, n + '.png')).toString('base64')}">`).join('')}`);
    await page.screenshot({ path: process.argv[2] });
  }
  await browser.close();
})();
