/* agree.js - proves the phone side (js/hudlink.js) and the car side (src/core/cl_nav.c) agree: every line hudlink makes for a set of
   cases must be taken by the C parser (nav_test --lines prints "0 ..." for a taken line). Usage: node tools/agree.js <nav_test binary> */
'use strict';
const { execFileSync } = require('child_process');
const L = require('../js/hudlink.js');
const lines = [];
for (let raw = 0; raw <= 53; raw++) for (const imp of [false, true]) for (const m of [5, 95, 450, 1234, 25000])
  lines.push(L.nav({ raw, angle: raw % 3 ? (raw * 37 % 361) - 180 : undefined, traffic: raw % 2 ? 'left' : 'right', state: ['continue', 'initial', 'prepare', 'execute'][raw % 4], m, road: 'Straße Nº ' + raw, exit: raw % 5 ? '' : 'Exit 18' }, imp));
for (const kind of ['fixed', 'section', 'red', 'zone', 'odd']) for (const mode of ['full', 'zone']) lines.push(L.cam({ kind, limit: 80, m: 700 }, mode, false));
for (const kind of ['police', 'mobile', 'hazard', 'crash', 'closure', 'traffic']) lines.push(L.alr({ kind, m: 1500 }, true));
/* HUD3: lanes on NAV and the per-screen SET */
const LN = [[{ i: 'left', v: true }, { i: 'straight' }], [{ i: 'uturn', v: true }, { i: 'slight right' }, { i: 'sharp right', v: true }], new Array(6).fill({ i: 'straight', v: true })];
for (const ln of LN) for (const tr of ['left', 'right']) lines.push(L.nav({ raw: 2, angle: 90, traffic: tr, state: 'prepare', m: 300, road: 'High Street', lanes: ln }, false));
for (const [c, h] of [['tscrk', 'tlscrk'], ['', ''], ['t', 'k'], ['klt', 'rcs']]) lines.push(L.set(c, h));
lines.push(L.lim(30, true), L.lim(0, false), L.lim(30, true, 38), L.lim(50, false, 64), L.lim(50, false, 40), L.tlk('Zoë Ångström-Long-Name'), ...['nav', 'cam', 'lim', 'alr', 'tlk', 'all'].map(L.clr));
const out = execFileSync(process.argv[2], ['--lines'], { input: lines.map((l, i) => (1000 + i) + ' ' + l).join('\n') + '\n' }).toString().trim().split('\n');
const bad = out.map((o, i) => o.startsWith('0 ') ? null : lines[i]).filter(Boolean);
if (out.length !== lines.length || bad.length) { console.log('FAIL', out.length, lines.length, bad.slice(0, 5)); process.exit(1); }
console.log('phone/car agree: ' + lines.length + ' lines taken');
