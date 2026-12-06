/* hudlink.js - Ahead HUD link, phone side (part of ahead-hud, MIT licence). Pure logic (no DOM, no sockets): turns the navigation
   app's current turn / camera / limit / report / talking state into the BLA1 HUD lines a head unit draws (PROTOCOL.md).
   Works in a browser (global DriveHudLink) and in Node (require).
   Transport: the paired session on TCP 6803 (PROTOCOL.md); send HUD lines only when the car's HELLO caps list HUD, ALR / TLK only with
   HUD2, SET and lanes only with HUD3. Lines (ASCII, one per change, max 3 a second, road text always LAST because it may hold spaces):
     BLA1 HUD NAV <type 0..53> <angle|-> <L|R> <state> <dist> <unit> <road...>    next turn (type = CPManeuverType number)
     BLA1 HUD CAM <fixed|section|red|zone> <limit|0> <dist> <unit>                  camera ahead, only where the country allows (mode)
     BLA1 HUD LIM <limit> <kmh|mph> [s=<speed>]                                     the road's speed limit (0 = unknown); s= = the car's
                                                                                    speed (same unit), sent ONLY while the app's own
                                                                                    over-limit rule says over: the car blinks the sign
                                                                                    with '38 mph' (older cars ignore s=)
     BLA1 HUD CLR <nav|cam|lim|alr|tlk|all>                                         gone (route ended, camera passed, alerts off)
     BLA1 HUD ALR <police|hazard|crash|closure|traffic> <dist> <unit>               HUD2: a live report ahead
     BLA1 HUD TLK <name>                                                            HUD2: a convoy member talking (ASCII, <= 14 chars)
   HUD3 (only when the car's HELLO caps list HUD3):
     BLA1 HUD SET c=<tlscrk|-> h=<tlscrk|->                                          what the cluster / the HUD show (the user's tick boxes)
     NAV ... <unit> l=<lanes> <road...>                                             the lane row near a junction (s/l/r, CAPITAL = take)
   state = c / i / p / x (continue / initial / prepare / execute). The car clears anything not refreshed for 4 s (link lost).
     L.ascii(s, n)                    -> plain printable ASCII, accents folded ("Strasse"), at most n characters
     L.dist(m, imperial)              -> ['450', 'm'] | ['1.2', 'km'] | ['0.3', 'mi'] | ['500', 'yd']
     L.nav(meta, imperial)            -> one NAV line; meta = { raw: 0..53, angle?: degrees (+ right), traffic: 'left'|'right',
                                         state: 'continue'|'initial'|'prepare'|'execute', m: metres to the turn, road, exit? }
     L.cam(c, mode, imperial)         -> one CAM line (c = { kind, limit, m }), or null when mode is 'off' (never sent where banned)
     L.lim(n, imperial, speed) / L.clr(what)   (speed: s= only when above the limit; the caller passes it only while over)
     L.alr(a, imperial) / L.tlk(name) -> one ALR / TLK line (null when not a known report kind / no name)
     L.set(c, h) / L.lanes(lanes, leftTraffic) -> the SET line / the l= lane letters (HUD3)
     L.session()                      -> { feed({ now, meta, cam, mode, limit, imperial, over, speed, v2, alert, talk }) -> lines to send now }
                                         (dedupe + rate limit + 3 s keep-alive resend so the car's 4 s stale timer never fires while
                                         the data is still good). v2 = the car's caps list HUD2; v3 = HUD3 (then also show = { c, h } and meta.lanes). */
(function (root, f) {
  if (typeof module === 'object' && module.exports) module.exports = f();
  else root.DriveHudLink = f();
})(typeof self !== 'undefined' ? self : this, function () {
  'use strict';
  const FOLD = { 'ß': 'ss', 'ẞ': 'SS', 'æ': 'ae', 'Æ': 'AE', 'ø': 'o', 'Ø': 'O', 'œ': 'oe', 'Œ': 'OE', 'ł': 'l', 'Ł': 'L', 'đ': 'd', 'Đ': 'D', 'ı': 'i', 'þ': 'th' };
  function ascii(s, n) {
    s = String(s == null ? '' : s).replace(/[ßẞæÆøØœŒłŁđĐıþ]/g, c => FOLD[c]).normalize('NFD').replace(/[̀-ͯ]/g, '');
    s = s.replace(/[^\x20-\x7e]/g, '').replace(/\s+/g, ' ').trim();
    return s.slice(0, n || 22).trim();
  }
  function dist(m, imperial) {
    m = Math.max(0, +m || 0);
    if (imperial) { const yd = m * 1.09361; if (yd < 1000) return [String(Math.round(yd / 10) * 10), 'yd']; return [(m / 1609.344).toFixed(1), 'mi']; }
    if (m < 1000) return [String(m < 100 ? Math.round(m / 5) * 5 : Math.round(m / 10) * 10), 'm'];
    return [m < 10000 ? (m / 1000).toFixed(1) : String(Math.round(m / 1000)), 'km'];
  }
  const ST = { continue: 'c', initial: 'i', prepare: 'p', execute: 'x' };
  function nav(meta, imperial) {
    const t = meta && meta.raw >= 0 && meta.raw <= 53 ? meta.raw : 3;
    const a = meta && typeof meta.angle === 'number' && isFinite(meta.angle) ? String(Math.max(-180, Math.min(180, Math.round(meta.angle)))) : '-';
    const [d, u] = dist(meta && meta.m, imperial);
    const road = ascii((meta && meta.exit ? meta.exit + ' ' : '') + (meta && meta.road || ''), 32);
    const ln = meta && meta.lanes ? lanes(meta.lanes, meta.traffic === 'left') : '';
    return ('BLA1 HUD NAV ' + t + ' ' + a + ' ' + (meta && meta.traffic === 'left' ? 'L' : 'R') + ' ' + (ST[meta && meta.state] || 'c') + ' ' + d + ' ' + u + (ln ? ' l=' + ln : '') + ' ' + road).trim();
  }
  /* (HUD3): the router's lanes (the router's [{ i: 'left' | 'slight right' | 'straight' | 'uturn' ..., v: this lane goes your way }],
     left to right) as the car's lane row: s / l / r = straight / left / right, CAPITAL = a lane to take. 2..6 lanes, else none. */
  function lanes(L, leftTraffic) {
    if (!Array.isArray(L) || L.length < 2 || L.length > 6) return '';
    let o = '';
    for (const x of L) { const k = String(x && x.i || 'straight');
      const c = /uturn/.test(k) ? (leftTraffic ? 'r' : 'l') : /left/.test(k) ? 'l' : /right/.test(k) ? 'r' : 's';
      o += x && x.v ? c.toUpperCase() : c; }
    return /[SLR]/.test(o) ? o : '';
  }
  /* (HUD3: tick boxes per screen): what the cluster (c) and the HUD (h) show: letters of 'tlscrk' (t turns, l speed limit,
     s blink the limit sign while speeding, c cameras, r reports, k convoy talking), '-' = nothing */
  const SHOW = 'tlscrk';
  function show(x) { const o = SHOW.split('').filter(k => String(x || '').includes(k)).join(''); return o || '-'; }
  const set = (c, h) => 'BLA1 HUD SET c=' + show(c) + ' h=' + show(h);
  const KINDS = ['fixed', 'section', 'red', 'zone'];
  function cam(c, mode, imperial) {
    if (!c || mode === 'off' || (mode !== 'full' && mode !== 'zone')) return null;
    const kind = mode === 'zone' ? 'zone' : (KINDS.includes(c.kind) ? c.kind : 'fixed');
    const lim = mode === 'zone' ? 0 : Math.max(0, Math.min(250, Math.round(+c.limit || 0)));
    const [d, u] = dist(c.m, imperial);
    return 'BLA1 HUD CAM ' + kind + ' ' + lim + ' ' + d + ' ' + u;
  }
  const lim = (n, imperial, speed) => { const l = Math.max(0, Math.min(250, Math.round(+n || 0))), v = Math.round(+speed || 0);
    return 'BLA1 HUD LIM ' + l + ' ' + (imperial ? 'mph' : 'kmh') + (l > 0 && v > l && v <= 400 ? ' s=' + v : ''); };
  const clr = w => 'BLA1 HUD CLR ' + (['nav', 'cam', 'lim', 'alr', 'tlk', 'all'].includes(w) ? w : 'all');
  const AK = { police: 'police', mobile: 'police', hazard: 'hazard', crash: 'crash', closure: 'closure', traffic: 'traffic' };
  function alr(a, imperial) {
    const k = a && AK[a.kind]; if (!k) return null;
    const [d, u] = dist(a.m, imperial);
    return 'BLA1 HUD ALR ' + k + ' ' + d + ' ' + u;
  }
  function tlk(name) { const n = ascii(name, 14); return n ? 'BLA1 HUD TLK ' + n : null; }

  function session() {
    const last = { nav: null, cam: null, lim: null, alr: null, tlk: null, set: null }, at = { nav: 0, cam: 0, lim: 0, alr: 0, tlk: 0, set: 0 };
    let sentAt = [];
    function feed(o) {
      const now = +o.now || 0, out = [];
      const meta = o.meta && !o.v3 && o.meta.lanes ? Object.assign({}, o.meta, { lanes: null }) : o.meta;   /* lanes only to a HUD3 car */
      const want = { nav: meta ? nav(meta, o.imperial) : null, cam: o.cam ? cam(o.cam, o.mode, o.imperial) : null,
        lim: o.limit != null ? lim(o.limit, o.imperial, o.over ? o.speed : 0) : null,
        alr: o.v2 && o.alert ? alr(o.alert, o.imperial) : null, tlk: o.v2 && o.talk ? tlk(o.talk) : null };
      sentAt = sentAt.filter(t => now - t < 1000);
      /* camera first: it is the most urgent; then the report, the turn, the limit, talking. alr / tlk only with HUD2 (o.v2): never even a CLR to an older car */
      /* speeding starting / ending goes right after the camera (the cluster shows the sign only while speeding) */
      const flip = / s=/.test(want.lim || '') !== / s=/.test(last.lim || '');
      let order = o.v2 ? ['cam', 'alr', 'nav', 'lim', 'tlk'] : ['cam', 'nav', 'lim'];
      /* (HUD3): the screens' tick boxes first (a setting: sent on change, then again every 30 s for a car that restarted) */
      if (o.v3 && o.show) { const l = set(o.show.c, o.show.h);
        if ((l !== last.set || now - at.set >= 30000) && sentAt.length < 3) { out.push(l); last.set = l; at.set = now; sentAt.push(now); } }
      if (flip) order = ['cam', 'lim'].concat(order.filter(k => k !== 'cam' && k !== 'lim'));
      /* (drive review): a line the car would drop in under a second (no resend for 3 s, car stale at 4 s) goes first, so a camera +
         turn both changing every second never starve the limit; max 3 lines a second (the car takes 4) */
      const due = k => want[k] !== null && want[k] === last[k] && now - at[k] >= 3000;
      order = order.filter(due).concat(order.filter(k => !due(k)));
      for (const k of order) {
        if (want[k] === last[k] && (want[k] === null || now - at[k] < 3000)) continue;
        if (sentAt.length >= 3) break;            /* max 3 lines a second; the rest goes next tick */
        out.push(want[k] === null ? clr(k) : want[k]);
        last[k] = want[k]; at[k] = now; sentAt.push(now);
      }
      return out;
    }
    return { feed };
  }
  return { ascii, dist, nav, cam, lim, clr, alr, tlk, set, lanes, show, session };
});
