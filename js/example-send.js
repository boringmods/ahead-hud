/* example-send.js - feed a simulated drive to a HUD receiver (part of ahead-hud, MIT licence).
   node js/example-send.js [host] [port] [phone id] [token hex]
   Without a token the receiver must run with --open (development only). With one, it answers HELLO's nonce with
   AUTH <id> <first 32 bytes of HMAC-SHA512(token, "BLA1auth" | nonce)> (PROTOCOL.md section 3). */
'use strict';
const net = require('net'), crypto = require('crypto');
const L = require('./hudlink.js');
const [host = '127.0.0.1', port = '6802', id = 'p-example', token = ''] = process.argv.slice(2);

const sock = net.connect(+port, host);
let buf = '', waiting = null;
sock.on('data', d => { buf += d; let i; while ((i = buf.indexOf('\n')) >= 0) { const l = buf.slice(0, i); buf = buf.slice(i + 1); console.log('car:', l); if (waiting) { const w = waiting; waiting = null; w(l); } } });
sock.on('error', e => { console.error(e.message); process.exit(1); });
const ask = line => new Promise(ok => { waiting = ok; sock.write(line + '\n'); });
const send = line => { console.log('phone:', line); sock.write(line + '\n'); };
const sleep = ms => new Promise(r => setTimeout(r, ms));

(async () => {
  const hello = await ask('BLA1 HELLO');
  const caps = (/caps=(\S+)/.exec(hello) || [, ''])[1].split(',');
  if (!caps.includes('HUD')) { console.error('this car has no HUD'); return sock.end(); }
  if (token) {
    const nonce = Buffer.from((/nonce=([0-9a-f]+)/.exec(hello) || [, ''])[1], 'hex');
    const mac = crypto.createHmac('sha512', Buffer.from(token, 'hex')).update('BLA1auth').update(nonce).digest().subarray(0, 32);
    const r = await ask('BLA1 AUTH ' + id + ' ' + mac.toString('hex'));
    if (!/^BLA1 OK/.test(r)) { console.error('not paired'); return sock.end(); }
  }
  const v2 = caps.includes('HUD2'), s = L.session();
  // a short drive (~12 s): approach a right turn, a camera on the way, a police report, the turn, then a stretch over the limit
  const t0 = Date.now();
  for (let k = 0; k <= 30; k++) {
    const m = 600 - k * 30, now = Date.now() - t0, turning = k <= 20, speeding = k >= 23 && k <= 28;
    const lines = s.feed({ now, imperial: false, v2, limit: 50, over: speeding, speed: speeding ? 58 : 45,
      meta: turning ? { raw: 2, angle: 90, traffic: 'right', state: m < 60 ? 'execute' : 'prepare', m, road: 'Station Road' } : null,
      cam: k >= 4 && k <= 8 ? { kind: 'fixed', limit: 50, m: 500 - (k - 4) * 100 } : null, mode: 'full',
      alert: k >= 10 && k <= 12 ? { kind: 'police', m: 300 } : null });
    lines.forEach(send);
    await sleep(400);
  }
  send(L.clr('all')); send('BLA1 BYE');
  await sleep(200); sock.end();
})();
