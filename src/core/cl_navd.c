/* cl_navd.c - the Ahead HUD nav layer (cl_navd.h). Part of ahead-hud, MIT licence. */
#include <stdio.h>
#include <string.h>
#include "cl_navd.h"

#define LOG(...) do { char l_[200]; if (n->s->log) { snprintf(l_, sizeof l_, __VA_ARGS__); n->s->log(n->s->u, l_); } } while (0)

/* ---- geometry: integer only (no libm on the head unit's import list) ---- */
static const int k_sin5[19] = { 0, 89, 178, 265, 350, 433, 512, 587, 658, 724, 784, 839, 887, 928, 962, 989, 1008, 1020, 1024 };
static int isin(int deg) {   /* sin * 1024, deg snapped to 5 */
    int s = 1;
    deg %= 360; if (deg < 0) deg += 360;
    deg = (deg + 2) / 5 * 5; if (deg >= 360) deg -= 360;
    if (deg >= 180) { deg -= 180; s = -1; }
    if (deg > 90) deg = 180 - deg;
    return s * k_sin5[deg / 5];
}
static int icos(int deg) { return isin(deg + 90); }
static int clamp100(int v) { return v < 0 ? 0 : v > 100 ? 100 : v; }
static int rdiv(int a) { return a >= 0 ? (a + 512) / 1024 : -((-a + 512) / 1024); }   /* /1024, rounded */

typedef struct { uint16_t (*xy)[16]; unsigned *np, n, max; } pb_t;   /* polygon builder */
static void pt(pb_t *b, unsigned k, int x, int y) { b->xy[b->n][2 * k] = (uint16_t)clamp100(x); b->xy[b->n][2 * k + 1] = (uint16_t)clamp100(y); }
static void done(pb_t *b, unsigned np) { b->np[b->n] = np; b->n++; }
/* a thick straight piece from (x,y) along angle (0 = up, + right), length len, width w; the end point comes back in *ex, *ey */
static void seg(pb_t *b, int x, int y, int ang, int len, int w, int *ex, int *ey) {
    int dx = isin(ang), dy = -icos(ang), px = icos(ang), py = isin(ang), x2 = x + rdiv(dx * len), y2 = y + rdiv(dy * len);
    int hx = rdiv(px * w / 2), hy = rdiv(py * w / 2);
    if (ex) *ex = x2;
    if (ey) *ey = y2;
    if (b->n >= b->max) return;
    pt(b, 0, x - hx, y - hy); pt(b, 1, x2 - hx, y2 - hy); pt(b, 2, x2 + hx, y2 + hy); pt(b, 3, x + hx, y + hy); done(b, 4);
}
static void head(pb_t *b, int x, int y, int ang, int len, int hw) {   /* arrow head: base centred on (x,y), tip len further on */
    int dx = isin(ang), dy = -icos(ang), px = icos(ang), py = isin(ang);
    if (b->n >= b->max) return;
    pt(b, 0, x + rdiv(dx * len), y + rdiv(dy * len)); pt(b, 1, x + rdiv(px * hw), y + rdiv(py * hw)); pt(b, 2, x - rdiv(px * hw), y - rdiv(py * hw));
    done(b, 3);
}
static void joint(pb_t *b, int x, int y, int w) {   /* a square that fills the notch where two pieces meet */
    int h = w / 2;
    if (b->n >= b->max) return;
    pt(b, 0, x - h, y - h); pt(b, 1, x + h, y - h); pt(b, 2, x + h, y + h); pt(b, 3, x - h, y + h); done(b, 4);
}
static void ring(pb_t *b, int cx, int cy, int r_in, int r_out, unsigned parts, int gap) {   /* a ring of parts (no holes in a fill) */
    unsigned k; int step = 360 / (int)parts;
    for (k = 0; k < parts && b->n < b->max; k++) {
        int a1 = (int)k * step + gap / 2, a2 = (int)(k + 1) * step - gap / 2;
        pt(b, 0, cx + rdiv(isin(a1) * r_out), cy - rdiv(icos(a1) * r_out)); pt(b, 1, cx + rdiv(isin(a2) * r_out), cy - rdiv(icos(a2) * r_out));
        pt(b, 2, cx + rdiv(isin(a2) * r_in), cy - rdiv(icos(a2) * r_in)); pt(b, 3, cx + rdiv(isin(a1) * r_in), cy - rdiv(icos(a1) * r_in));
        done(b, 4);
    }
}

static void arc(pb_t *b, int cx, int cy, int r_in, int r_out, int a0, int step, unsigned parts) {   /* part of a ring from a0 (0 = up), parts x step degrees (no division: no __aeabi_idiv on the head unit) */
    unsigned k;
    for (k = 0; k < parts && b->n < b->max; k++) {
        int x1 = a0 + (int)k * step, x2 = x1 + step;
        pt(b, 0, cx + rdiv(isin(x1) * r_out), cy - rdiv(icos(x1) * r_out)); pt(b, 1, cx + rdiv(isin(x2) * r_out), cy - rdiv(icos(x2) * r_out));
        pt(b, 2, cx + rdiv(isin(x2) * r_in), cy - rdiv(icos(x2) * r_in)); pt(b, 3, cx + rdiv(isin(x1) * r_in), cy - rdiv(icos(x1) * r_in));
        done(b, 4);
    }
}
static void rect(pb_t *b, int x0, int y0, int x1, int y1) {
    if (b->n >= b->max) return;
    pt(b, 0, x0, y0); pt(b, 1, x1, y0); pt(b, 2, x1, y1); pt(b, 3, x0, y1); done(b, 4);
}

/* CPManeuverType raw (0..53, the phone app NAMES) -> our picture */
void cl_navd_shape(const struct cl_nav_view *v, enum cl_navd_shape *shape, int *angle) {
    int t = v->type, a = 0, lt = v->left_traffic; enum cl_navd_shape sh = CLS_ARROW;
    if (v->kind == CLN_CAMERA) { *shape = CLS_CAMERA; *angle = 0; return; }
    if (v->kind == CLN_ZONE) { *shape = CLS_ZONE; *angle = 0; return; }
    if (v->kind == CLN_LIMIT) { *shape = CLS_LIMIT; *angle = 0; return; }
    if (v->kind == CLN_ALERT) {
        *angle = 0;
        *shape = v->alert == CLA_POLICE ? CLS_POLICE : v->alert == CLA_CRASH ? CLS_CRASH : v->alert == CLA_CLOSURE ? CLS_CLOSURE
               : v->alert == CLA_TRAFFIC ? CLS_TRAFFIC : CLS_HAZARD;
        return;
    }
    if (v->kind == CLN_TALK) { *shape = CLS_SPEAKER; *angle = 0; return; }
    if (v->kind != CLN_TURN) { *shape = CLS_NONE; *angle = 0; return; }
    switch (t) {
    case 1: case 20: a = -90; break;                    /* left turn, left at end */
    case 2: case 21: a = 90; break;                     /* right turn, right at end */
    case 4: case 18: case 26: sh = CLS_UTURN; a = lt ? 180 : -180; break;
    case 6: case 7: sh = CLS_ROUNDABOUT; a = v->has_angle ? v->angle : 0; break;
    case 8: a = lt ? -45 : 45; break;                   /* off ramp: the slow side */
    case 22: case 49: case 52: a = -45; break;          /* off ramp left, slight left, change highway left */
    case 23: case 50: case 53: a = 45; break;
    case 13: sh = CLS_KEEP; a = -30; break;
    case 14: sh = CLS_KEEP; a = 30; break;
    case 10: case 12: case 24: case 25: case 27: sh = CLS_FLAG; break;
    case 19: sh = CLS_ROUNDABOUT; a = lt ? 160 : -160; break;   /* U-turn at a roundabout */
    case 47: a = -135; break;
    case 48: a = 135; break;
    default:
        if (t >= 28 && t <= 46) {                        /* roundabout exit 1..19 */
            sh = CLS_ROUNDABOUT;
            if (v->has_angle) a = v->angle;
            else { int x = t - 27; a = x == 1 ? 90 : x == 2 ? 0 : x == 3 ? -90 : 0; if (lt) a = -a; }   /* a guess without the phone's angle */
        } else a = 0;                                    /* straight, follow road, start, ramps on, ferry, no turn */
    }
    if (sh == CLS_ROUNDABOUT && (a > 150 || a < -150)) a = a > 0 ? 160 : -160;   /* never on top of the way in */
    if (sh == CLS_ROUNDABOUT && t != 19 && v->has_angle && (v->angle == 180 || v->angle == -180)) a = lt ? 160 : -160;
    *shape = sh; *angle = a;
}

unsigned cl_navd_polys(enum cl_navd_shape shape, int angle, int lt, uint16_t xy[][16], unsigned *np, unsigned max) {
    pb_t b; int x, y, s;
    b.xy = xy; b.np = np; b.n = 0; b.max = max;
    switch (shape) {
    case CLS_ARROW:
        if (angle == 0) { seg(&b, 50, 94, 0, 52, 14, &x, &y); head(&b, x, y, 0, 22, 17); break; }
        seg(&b, 50, 94, 0, 44, 14, &x, &y); joint(&b, x, y, 14);
        seg(&b, x, y, angle, 20, 14, &x, &y); head(&b, x, y, angle, 20, 17);
        break;
    case CLS_UTURN:   /* angle > 0 = turns right (left-hand traffic) */
        s = angle > 0 ? 1 : -1;
        seg(&b, 50 - 13 * s, 94, 0, 58, 13, &x, &y); joint(&b, x, y, 13);
        seg(&b, x, y, 90 * s, 26, 13, &x, &y); joint(&b, x, y, 13);
        seg(&b, x, y, 180, 16, 13, &x, &y); head(&b, x, y, 180, 20, 16);
        break;
    case CLS_ROUNDABOUT:
        ring(&b, 50, 50, 13, 21, 8, 10);
        seg(&b, 50, 98, 0, 27, 12, 0, 0);
        x = 50 + rdiv(isin(angle) * 17); y = 50 - rdiv(icos(angle) * 17);
        seg(&b, x, y, angle, 13, 12, &x, &y); head(&b, x, y, angle, 16, 14);
        (void)lt;
        break;
    case CLS_KEEP:
        s = angle < 0 ? -1 : 1;
        seg(&b, 50, 94, 0, 36, 14, &x, &y); joint(&b, x, y, 14);
        seg(&b, x, y, -30 * s, 22, 8, 0, 0);            /* the road we leave: thin, no head */
        seg(&b, x, y, 30 * s, 22, 14, &x, &y); head(&b, x, y, 30 * s, 20, 16);
        break;
    case CLS_FLAG:
        if (b.n < b.max) { pt(&b, 0, 34, 12); pt(&b, 1, 40, 12); pt(&b, 2, 40, 90); pt(&b, 3, 34, 90); done(&b, 4); }
        if (b.n < b.max) { pt(&b, 0, 40, 12); pt(&b, 1, 78, 26); pt(&b, 2, 40, 40); done(&b, 3); }
        if (b.n < b.max) { pt(&b, 0, 22, 86); pt(&b, 1, 52, 86); pt(&b, 2, 52, 94); pt(&b, 3, 22, 94); done(&b, 4); }
        break;
    case CLS_CAMERA:
        if (b.n < b.max) { pt(&b, 0, 12, 38); pt(&b, 1, 88, 38); pt(&b, 2, 88, 80); pt(&b, 3, 12, 80); done(&b, 4); }   /* body */
        if (b.n < b.max) { pt(&b, 0, 30, 24); pt(&b, 1, 54, 24); pt(&b, 2, 60, 38); pt(&b, 3, 24, 38); done(&b, 4); }   /* top */
        if (b.n < b.max) { pt(&b, 0, 70, 26); pt(&b, 1, 82, 26); pt(&b, 2, 82, 34); pt(&b, 3, 70, 34); done(&b, 4); }   /* flash */
        break;
    case CLS_ZONE:
        if (b.n < b.max) { pt(&b, 0, 50, 10); pt(&b, 1, 94, 90); pt(&b, 2, 6, 90); done(&b, 3); }
        break;
    case CLS_LIMIT:
        ring(&b, 50, 50, 30, 44, 8, 0);
        break;
    case CLS_POLICE:   /* a roof beacon: base, dome, three rays */
        rect(&b, 20, 72, 80, 86);
        if (b.n < b.max) { pt(&b, 0, 30, 72); pt(&b, 1, 30, 46); pt(&b, 2, 40, 36); pt(&b, 3, 60, 36); pt(&b, 4, 70, 46); pt(&b, 5, 70, 72); done(&b, 6); }
        seg(&b, 50, 26, 0, 16, 7, 0, 0); seg(&b, 24, 38, -55, 16, 7, 0, 0); seg(&b, 76, 38, 55, 16, 7, 0, 0);
        break;
    case CLS_HAZARD:   /* a warning triangle drawn as its edges + '!' (the danger zone is the filled one) */
        seg(&b, 50, 10, 152, 89, 9, 0, 0); seg(&b, 50, 10, -152, 89, 9, 0, 0); seg(&b, 8, 86, 90, 84, 9, 0, 0);
        rect(&b, 46, 38, 54, 64); rect(&b, 46, 70, 54, 78);
        break;
    case CLS_CRASH: {   /* a burst: middle + 8 spikes */
        unsigned k;
        if (b.n < b.max) { for (k = 0; k < 8; k++) pt(&b, k, 50 + rdiv(isin((int)k * 45 + 22) * 22), 50 - rdiv(icos((int)k * 45 + 22) * 22)); done(&b, 8); }
        for (k = 0; k < 8 && b.n < b.max; k++) { int a = (int)k * 45, r = k % 2 ? 36 : 46;
            pt(&b, 0, 50 + rdiv(isin(a) * r), 50 - rdiv(icos(a) * r)); pt(&b, 1, 50 + rdiv(isin(a + 20) * 18), 50 - rdiv(icos(a + 20) * 18));
            pt(&b, 2, 50 + rdiv(isin(a - 20) * 18), 50 - rdiv(icos(a - 20) * 18)); done(&b, 3); }
        break; }
    case CLS_CLOSURE:   /* no entry: ring + bar */
        ring(&b, 50, 50, 34, 46, 8, 0);
        rect(&b, 26, 43, 74, 57);
        break;
    case CLS_TRAFFIC:   /* a queue: three cars, the nearest biggest */
        rect(&b, 39, 12, 61, 26); rect(&b, 32, 36, 68, 54); rect(&b, 24, 64, 76, 90);
        break;
    case CLS_SPEAKER:   /* speaker + two waves */
        rect(&b, 14, 38, 30, 62);
        if (b.n < b.max) { pt(&b, 0, 30, 38); pt(&b, 1, 52, 18); pt(&b, 2, 52, 82); pt(&b, 3, 30, 62); done(&b, 4); }
        arc(&b, 52, 50, 14, 21, 50, 40, 2); arc(&b, 52, 50, 28, 35, 45, 30, 3);
        break;
    default: break;
    }
    return b.n;
}


/* ---- BMW-style pictures (cl_navd.h). (smooth geometry): built in a fine fixed-point space (Q = 16 sub-units per
   picture unit), sines at 1 degree (sin * 16384), true arcs with evenly spaced points, exact line / circle joins (integer sqrt), and
   ONE rounding to the output grid at the very end (the old way rounded every point to whole units, snapped angles to 5 degrees and
   rounded again when fitting: visible bumps and steps). The fit is uniform (circles stay circles). No division by a variable
   anywhere (QNX: no __aeabi_idiv); every '/' below is by a constant. ---- */
#define Q 16
static const int16_t k_sin1[91] = { 0,286,572,857,1143,1428,1713,1997,2280,2563,2845,3126,3406,3686,3964,4240,4516,4790,5063,5334,5604,
    5872,6138,6402,6664,6924,7182,7438,7692,7943,8192,8438,8682,8923,9162,9397,9630,9860,10087,10311,10531,10749,10963,11174,11381,
    11585,11786,11982,12176,12365,12551,12733,12911,13085,13255,13421,13583,13741,13894,14044,14189,14330,14466,14598,14726,14849,
    14968,15082,15191,15296,15396,15491,15582,15668,15749,15826,15897,15964,16026,16083,16135,16182,16225,16262,16294,16322,16344,
    16362,16374,16382,16384 };
static int qsin(int deg) {   /* sin * 16384, 1 degree steps */
    int s = 1;
    deg %= 360; if (deg < 0) deg += 360;
    if (deg >= 180) { deg -= 180; s = -1; }
    if (deg > 90) deg = 180 - deg;
    return s * k_sin1[deg];
}
static int qcos(int deg) { return qsin(deg + 90); }
static int qmul(int s, int r) { int a = s * r; return a >= 0 ? (a + 8192) / 16384 : -((-a + 8192) / 16384); }   /* s * r / 16384, rounded */
static int qsqrt(int v) {   /* integer square root (bit by bit, no division) */
    unsigned x = v > 0 ? (unsigned)v : 0, r = 0, bit = 1u << 30;
    while (bit > x) bit >>= 2;
    while (bit) { if (x >= r + bit) { x -= r + bit; r = (r >> 1) + bit; } else r >>= 1; bit >>= 2; }
    return (int)r;
}
static int qasin(int x, int r) {   /* asin(x / r) in whole degrees (only used to place the even arc points between exact ends) */
    int ax = x < 0 ? -x : x, d = 0;
    while (d < 90 && qsin(d) * r < ax * 16384) d++;
    return x < 0 ? -d : d;
}
/* out in TENTHS of a picture unit (0..1000), so the only rounding is to the car's own
   pixels when the picture is placed (a whole-unit grid was ~1.2 px on the cluster: wobbly rings) */
/* the HUD picture
   starts this many pixels in from the image's left edge (the image is 120 wide; the drawing ~75) */
#define CL_HUD_RIGHT 102   /* the HUD shows image x ~38..~104 only (the speed sign and distance bar were cut at the right) */
#define CL_HUD_LEFT 42   /* 20 px still hid the arrows' left ends (the distance text field is ~80 px wide) */
static int qout(int v) { v = v >= 0 ? (v * 10 + Q / 2) / Q : -((-v * 10 + Q / 2) / Q); return v < 0 ? 0 : v > 1000 ? 1000 : v; }

typedef struct { int x[CL_NAVD_PTS], y[CL_NAVD_PTS]; unsigned n; uint8_t col; } bp_t;   /* points in Q units */
typedef struct { bp_t p[CL_NAVD_PMAX + 2]; unsigned n; } bb_t;
static bp_t *bnew(bb_t *b, uint8_t col) { if (b->n >= CL_NAVD_PMAX) return 0; b->p[b->n].n = 0; b->p[b->n].col = col; return &b->p[b->n++]; }
static void bptq(bp_t *p, int x, int y) {   /* a point in Q units (a repeat of the last point is skipped) */
    if (!p || p->n >= CL_NAVD_PTS) return;
    if (p->n && p->x[p->n - 1] == x && p->y[p->n - 1] == y) return;
    p->x[p->n] = x; p->y[p->n] = y; p->n++;
}
static void bpt(bp_t *p, int x, int y) { bptq(p, x * Q, y * Q); }   /* a point in picture units */
static void bdrop_if_small(bb_t *b) { if (b->n && b->p[b->n - 1].n < 3) b->n--; }
/* a point on a circle (Q units): position pos (0 = top, + clockwise), radius r */
/* of the angles pos-2..pos+2 it takes the one whose exact point lies closest to a whole pixel, so the ONE rounding at the end
   hardly moves it: the circle's points stay on the circle (no wobble from rounding), the spacing stays near even */
static int qgrid_err(int v) { int d = ((v % Q) + Q) % Q; return d < Q - d ? d : Q - d; }
static void bcpt(bp_t *p, int cx, int cy, int r, int pos) {
    int k, best = 1 << 20, bx = 0, by = 0;
    for (k = 0; k < 5; k++) { int a = pos + (k == 0 ? 0 : k == 1 ? -1 : k == 2 ? 1 : k == 3 ? -2 : 2), x = cx + qmul(qsin(a), r), y = cy - qmul(qcos(a), r);
        int e = qgrid_err(x) + qgrid_err(y) + (k >= 3 ? 2 : k >= 1 ? 1 : 0);   /* ties: the nearer angle */
        if (e < best) { best = e; bx = x; by = y; } }
    bptq(p, bx, by);
}
/* the even points of an arc strictly between positions from and to (either way round), every 'step' degrees on the absolute grid,
   none within 4 degrees of an end (the ends are exact points the caller puts in; bcpt may move a point 2 degrees) */
static void barc_in(bp_t *p, int cx, int cy, int r, int from, int to, int step) {
    int a;
    int g = -720;                                              /* the grid below any angle used here (no '%' by a variable on QNX) */
    if (to > from) { a = from + 4; while (g < a) g += step; for (a = g; a < to - 4; a += step) bcpt(p, cx, cy, r, a); }
    else { a = from - 4; while (g + step <= a) g += step; for (a = g; a > to + 4; a -= step) bcpt(p, cx, cy, r, a); }
}
/* a straight grey/white road piece from (x,y) along heading ang (0 = up, + right), length len, width w (picture units) */
static void broadq(bb_t *b, uint8_t col, int X, int Y, int ang, int len, int w) {   /* Q units */
    bp_t *p = bnew(b, col); int dx = qsin(ang), dy = -qcos(ang), nx = qcos(ang), ny = qsin(ang);
    int X2 = X + qmul(dx, len), Y2 = Y + qmul(dy, len), hx = qmul(nx, w / 2), hy = qmul(ny, w / 2);
    bptq(p, X - hx, Y - hy); bptq(p, X2 - hx, Y2 - hy); bptq(p, X2 + hx, Y2 + hy); bptq(p, X + hx, Y + hy); bdrop_if_small(b);
}
static void broad(bb_t *b, uint8_t col, int x, int y, int ang, int len, int w) { broadq(b, col, x * Q, y * Q, ang, len * Q, w * Q); }
/* the route: a stem up from (x0,y0) to (x0,yj), a TRUE arc of radius R (centre line) into heading ang (a point every 9 degrees), ext
   further on, then the head: its base square to the final heading, the shaft ending exactly on it (hl 0 = no head). One polygon.
   Returns the junction point in *jx,*jy (picture units). */
static void broute(bb_t *b, uint8_t col, int x0, int y0, int yj, int ang, int R, int ext, int w, int hl, int hw, int *jx, int *jy) {
    int cx[24], cy[24], ch[24], m = 0, k, s = ang < 0 ? -1 : 1, A = ang < 0 ? -ang : ang, X0 = x0 * Q, YJ = yj * Q, RQ = R * Q, d, hwq = w * Q / 2;
    bp_t *p;
    cx[m] = X0; cy[m] = y0 * Q; ch[m] = 0; m++;
    cx[m] = X0; cy[m] = YJ; ch[m] = 0; m++;
    for (d = 9; A && d <= A + 8 && m < 22; d += 9) {
        int h = d >= A - 3 ? A : d;
        cx[m] = X0 + s * (RQ - qmul(qcos(h), RQ)); cy[m] = YJ - qmul(qsin(h), RQ); ch[m] = s * h; m++;
        if (h == A) break;
    }
    if (ext > 0) { cx[m] = cx[m - 1] + qmul(qsin(ang), ext * Q); cy[m] = cy[m - 1] - qmul(qcos(ang), ext * Q); ch[m] = ang; m++; }
    if (jx) { *jx = x0; *jy = A >= 60 ? yj - R : yj - R / 2; if (!ang) *jy = yj; }
    p = bnew(b, col);
    for (k = 0; k < m; k++) bptq(p, cx[k] - qmul(qcos(ch[k]), hwq), cy[k] - qmul(qsin(ch[k]), hwq));
    if (hl > 0) {
        int e = m - 1, h = ch[e];
        bptq(p, cx[e] - qmul(qcos(h), hw * Q), cy[e] - qmul(qsin(h), hw * Q));
        bptq(p, cx[e] + qmul(qsin(h), hl * Q), cy[e] - qmul(qcos(h), hl * Q));
        bptq(p, cx[e] + qmul(qcos(h), hw * Q), cy[e] + qmul(qsin(h), hw * Q));
    }
    for (k = m - 1; k >= 0; k--) bptq(p, cx[k] + qmul(qcos(ch[k]), hwq), cy[k] + qmul(qsin(ch[k]), hwq));
    bdrop_if_small(b);
}
/* a band of a ring from position a0 (0 = top, + clockwise) over span degrees (+ = clockwise), radii in picture units: one polygon,
   exact ends, even points every 6 degrees between. */
static void bbandq1(bb_t *b, uint8_t col, int CX, int CY, int RI, int RO, int a0, int span, int step) {   /* Q units */
    bp_t *p = bnew(b, col);
    bcpt(p, CX, CY, RO, a0); barc_in(p, CX, CY, RO, a0, a0 + span, step); bcpt(p, CX, CY, RO, a0 + span);
    bcpt(p, CX, CY, RI, a0 + span); barc_in(p, CX, CY, RI, a0 + span, a0, step); bcpt(p, CX, CY, RI, a0);
    bdrop_if_small(b);
}
static void bbandq(bb_t *b, uint8_t col, int CX, int CY, int RI, int RO, int a0, int span, int step) {   /* > 200 degrees: two halves sharing an edge */
    if (span > 360) span = 360;
    else if (span < -360) span = -360;
    if (span > 200 || span < -200) { int h = span / 2; bbandq1(b, col, CX, CY, RI, RO, a0, h, step); bbandq1(b, col, CX, CY, RI, RO, a0 + h, span - h, step); }
    else bbandq1(b, col, CX, CY, RI, RO, a0, span, step);
}
static void bband(bb_t *b, uint8_t col, int cx, int cy, int ri, int ro, int a0, int span) { bbandq(b, col, cx * Q, cy * Q, ri * Q, ro * Q, a0, span, 6); }
static void bsmallarrow(bb_t *b, uint8_t col, int cx, int cy, int ang, int len, int w, int hl, int hw) {   /* lane arrow, centred */
    bp_t *p = bnew(b, col); int dx = qsin(ang), dy = -qcos(ang), nx = qcos(ang), ny = qsin(ang);
    int bx = cx * Q - qmul(dx, len * Q / 2), by = cy * Q - qmul(dy, len * Q / 2), ex = bx + qmul(dx, (len - hl) * Q), ey = by + qmul(dy, (len - hl) * Q);
    int w2 = w * Q / 2, HW = hw * Q;
    bptq(p, bx - qmul(nx, w2), by - qmul(ny, w2)); bptq(p, ex - qmul(nx, w2), ey - qmul(ny, w2)); bptq(p, ex - qmul(nx, HW), ey - qmul(ny, HW));
    bptq(p, ex + qmul(dx, hl * Q), ey + qmul(dy, hl * Q)); bptq(p, ex + qmul(nx, HW), ey + qmul(ny, HW)); bptq(p, ex + qmul(nx, w2), ey + qmul(ny, w2));
    bptq(p, bx + qmul(nx, w2), by + qmul(ny, w2)); bdrop_if_small(b);
}
/* polygons from..n: fit into the region (picture units) with ONE scale for x and y (circles stay round), the bottom (y 100) on the
   region's bottom, centred in x (centre: on the drawing's own middle). The scale is the region's height, made smaller only if the
   drawing would be wider than the region. */
static void bfit(bb_t *b, unsigned from, int rx, int ry, int rw, int rh, int centre) {
    unsigned i, k; int mnx = 1 << 20, mxx = -(1 << 20), sh = 0, sc = rh;
    for (i = from; i < b->n; i++) for (k = 0; k < b->p[i].n; k++) { if (b->p[i].x[k] < mnx) mnx = b->p[i].x[k]; if (b->p[i].x[k] > mxx) mxx = b->p[i].x[k]; }
    if (mxx < mnx) return;
    if (centre) { sh = 50 * Q - (mnx + mxx) / 2; sh = sh >= 0 ? (sh + Q / 2) / Q * Q : -((-sh + Q / 2) / Q * Q); }   /* whole pixels */
    else { int l = 50 * Q - mnx, r = mxx - 50 * Q; mxx = 2 * (l > r ? l : r); mnx = 0; }   /* kept centred on 50: as wide as its wider side */
    while (sc > 40 && (mxx - mnx) * sc > rw * Q * 100) sc--;
    for (i = from; i < b->n; i++) for (k = 0; k < b->p[i].n; k++) {
        b->p[i].x[k] = rx * Q + rw * Q / 2 + (b->p[i].x[k] + sh - 50 * Q) * sc / 100;
        b->p[i].y[k] = (ry + rh) * Q - (100 * Q - b->p[i].y[k]) * sc / 100;
    }
}

/* ---- colour pictures. Dark = a hole: the polygon's outline goes from its last point (the anchor) into the hole, round it the
   other way, and back to the anchor (zero-width bridge), so it fills right with the even-odd and the non-zero rule. ---- */
static void bholeq(bp_t *p, const int *hx, const int *hy, unsigned n) {   /* hole points (Q units) given clockwise; walked anticlockwise */
    int ax, ay; unsigned k;
    if (!p || !p->n || n < 3) return;
    ax = p->x[p->n - 1]; ay = p->y[p->n - 1];
    bptq(p, hx[0], hy[0]); for (k = n - 1; k >= 1; k--) bptq(p, hx[k], hy[k]);
    if (p->n < CL_NAVD_PTS) { p->x[p->n] = hx[0]; p->y[p->n] = hy[0]; p->n++; }
    if (p->n < CL_NAVD_PTS) { p->x[p->n] = ax; p->y[p->n] = ay; p->n++; }
}
static void bhole(bp_t *p, const int *hx, const int *hy, unsigned n) {   /* the same in picture units */
    int qx[24], qy[24]; unsigned k; if (n > 24) n = 24;
    for (k = 0; k < n; k++) { qx[k] = hx[k] * Q; qy[k] = hy[k] * Q; }
    bholeq(p, qx, qy, n);
}
static void bhole_rect(bp_t *p, int x0, int y0, int x1, int y1) { int hx[4] = { x0, x1, x1, x0 }, hy[4] = { y0, y0, y1, y1 }; bhole(p, hx, hy, 4); }
static void bhole_circ(bp_t *p, int cx, int cy, int r, int a0) {   /* 24 points from position a0 (0 = top, clockwise); Q units */
    int hx[24], hy[24], k; for (k = 0; k < 24; k++) { hx[k] = cx + qmul(qsin(a0 + 15 * k), r); hy[k] = cy - qmul(qcos(a0 + 15 * k), r); } bholeq(p, hx, hy, 24);
}
static void bdiscq(bb_t *b, uint8_t col, int cx, int cy, int r, int step) { bp_t *p = bnew(b, col); int a; for (a = 0; a < 360; a += step) bcpt(p, cx, cy, r, a); bdrop_if_small(b); }
static void bdisc(bb_t *b, uint8_t col, int cx, int cy, int r, int step) { bdiscq(b, col, cx * Q, cy * Q, r * Q, step); }
static void brect(bb_t *b, uint8_t col, int x0, int y0, int x1, int y1) { bp_t *p = bnew(b, col); bpt(p, x0, y0); bpt(p, x1, y0); bpt(p, x1, y1); bpt(p, x0, y1); bdrop_if_small(b); }
/* a true ring as two half rings (simple polygons, no holes), Q units, a point every 6 degrees */
static void bring2q(bb_t *b, uint8_t col, int cx, int cy, int ri, int ro) {
    int h, a;
    for (h = 0; h < 2; h++) { bp_t *p = bnew(b, col);
        for (a = h * 180; a <= h * 180 + 180; a += 6) bcpt(p, cx, cy, ro, a);
        for (a = h * 180 + 180; a >= h * 180; a -= 6) bcpt(p, cx, cy, ri, a);
        bdrop_if_small(b); }
}

/* digits in the spirit of road-sign lettering (DIN 1451-like proportions: narrow, even strokes, round bowls drawn as octagonal
   chamfers), our own contours. x 0..60, y 0..100, stroke 15; outer = the digit's outline (clockwise), islands = its closed counters. */
static const uint8_t k_dig_o[10][60] = {
    {14,0,46,0,60,14,60,86,46,100,14,100,0,86,0,14},
    {22,0,38,0,38,100,23,100,23,22,8,32,8,16},
    {12,0,48,0,60,12,60,40,53,50,18,85,60,85,60,100,0,100,0,84,44,40,44,18,40,15,20,15,15,20,15,28,0,28,0,12},
    {12,0,48,0,60,12,60,38,52,47,60,56,60,88,48,100,12,100,0,88,0,74,15,74,15,80,20,85,40,85,45,80,45,60,40,55,24,55,24,41,40,41,45,36,45,20,40,15,20,15,15,20,15,26,0,26,0,12},
    {34,0,52,0,52,62,60,62,60,76,52,76,52,100,37,100,37,76,0,76,0,62},
    {4,0,58,0,58,15,19,15,17,38,48,38,60,50,60,88,48,100,12,100,0,88,0,74,15,74,15,80,20,85,40,85,45,80,45,58,40,53,0,53},
    {16,0,52,0,52,15,24,15,17,26,17,40,48,40,60,52,60,88,48,100,12,100,0,88,0,20},
    {0,0,60,0,60,14,30,100,14,100,43,15,0,15},
    {12,0,48,0,60,12,60,38,53,46,60,54,60,88,48,100,12,100,0,88,0,54,7,46,0,38,0,12},
    {12,0,48,0,60,12,60,80,44,100,8,100,8,85,36,85,43,74,43,60,12,60,0,48,0,12},
};
static const uint8_t k_dig_on[10] = {8,7,18,29,11,20,13,7,14,13};
/* the counters' full outlines (the 4-corner table above only marks which digits have them): up to 8 points each */
static const uint8_t k_dig_c[10][2][16] = {
    {{19,15,41,15,45,19,45,81,41,85,19,85,15,81,15,19},{255}},
    {{255},{255}}, {{255},{255}}, {{255},{255}},
    {{37,24,37,62,15,62,255},{255}},
    {{255},{255}},
    {{20,55,40,55,45,60,45,80,40,85,20,85,15,80,15,60},{255}},
    {{255},{255}},
    {{19,15,41,15,45,19,45,34,41,39,19,39,15,34,15,19},{19,54,41,54,45,58,45,81,41,85,19,85,15,81,15,58}},
    {{20,15,40,15,45,20,45,40,40,45,20,45,15,40,15,20},{255}},
};
static const uint8_t k_dig_cn[10][2] = { {8,0},{0,0},{0,0},{0,0},{3,0},{0,0},{8,0},{0,0},{8,8},{8,0} };

/* the number's digits: layout (height h, centred on cx,cy; Q units); outlines as holes into p (anchor = p's last point), counters as
   new polygons (islands) */
static int numdigits(int num, char *d) { if (num < 0) num = 0; if (num > 999) num = 999; snprintf(d, 4, "%d", num); return (int)strlen(d); }
static void bnum(bb_t *b, bp_t *p, int num, int cx, int cy, int h, uint8_t col, int islands) {
    char d[4]; int nd = numdigits(num, d), xs = nd >= 3 ? 108 : nd == 2 ? 122 : 125, w = h * 60 * xs / 10000, g = h * (nd >= 3 ? 10 : 12) / 100, tw, x0, y0 = cy - h / 2, i; unsigned k;
    /* digits drawn wider (xs %), so every upright is bolder */
    tw = nd * w + (nd - 1) * g; x0 = cx - tw / 2;
    for (i = 0; i < nd; i++, x0 += w + g) {
        int c = d[i] - '0', hx[32], hy[32];
        if (!islands) {
            for (k = 0; k < k_dig_on[c]; k++) { hx[k] = x0 + k_dig_o[c][2 * k] * h * xs / 10000; hy[k] = y0 + k_dig_o[c][2 * k + 1] * h / 100; }
            bholeq(p, hx, hy, k_dig_on[c]);
        } else for (k = 0; k < 2; k++) {
            unsigned j, nn = k_dig_cn[c][k]; bp_t *r;
            if (!nn) continue;
            r = bnew(b, col);
            for (j = 0; j < nn; j++) bptq(r, x0 + k_dig_c[c][k][2 * j] * h * xs / 10000, y0 + k_dig_c[c][k][2 * j + 1] * h / 100);
            bdrop_if_small(b);
        }
    }
}
/* the speed-limit sign: red ring, a thin gap, the white disc with the number cut out of it (UK / EU style, like the car's own).
   Picture units in, built in Q. */
static void bsign(bb_t *b, int cx, int cy, int R, int num) {
    int CX = cx * Q, CY = cy * Q, RO = R * Q, RI = RO * 79 / 100, RD = RI - (R >= 30 ? 3 * Q : 2 * Q), nd, h, need = 0, i, step; char d[4]; bp_t *p;
    bring2q(b, CL_NAVD_RED, CX, CY, RI, RO);
    if (num <= 0) { bdiscq(b, CL_NAVD_WHITE, CX, CY, RD, 6); return; }
    nd = numdigits(num, d);
    for (i = 0; i < nd; i++) need += k_dig_on[d[i] - '0'] + 2;
    step = 60 + need + 1 <= CL_NAVD_PTS ? 6 : 45 + need + 1 <= CL_NAVD_PTS ? 8 : 36 + need + 1 <= CL_NAVD_PTS ? 10 : 15;
    h = nd >= 3 ? RD * 80 / 100 : nd == 2 ? RD * 108 / 100 : RD * 120 / 100;   /* bigger digits, bolder strokes */
    p = bnew(b, CL_NAVD_WHITE);
    if (!p) return;
    bcpt(p, CX, CY, RD, 0);                                    /* the top: the anchor of every digit */
    bnum(b, p, num, CX, CY, h, CL_NAVD_WHITE, 0);
    {   int a; for (a = step; a < 360; a += step) bcpt(p, CX, CY, RD, a); }
    bdrop_if_small(b);
    bnum(b, 0, num, CX, CY, h, CL_NAVD_WHITE, 1);
}
/* ---- premium alert pictograms . Flat, geometric,
   restrained, in the spirit of BMW's cluster symbols and the European road-sign pictograms (our own geometry): mostly white, red only
   for sign rings / warning borders, blue only where it means something (police light, convoy talk), amber only as a small accent.
   Strokes ~4-8 units, nothing under ~4 units (the box is 100 x 100 real pixels). ---- */
/* the roadside enforcement camera, side
   on, as on European camera-warning signs and in car navigation: a long housing with a sun-hood lip and rounded corners, a round lens
   (a ring with the glass in it), on a short post with a foot. Top left x,y, w wide, 0.92 w high. */
static void bspeedcam(bb_t *b, uint8_t col, int x, int y, int w) {
    int X = x * Q, Y = y * Q, W = w * Q, lx, ly, lr; bp_t *p = bnew(b, col);
#define SCX(u) (X + W * (u) / 100)
#define SCY(u) (Y + W * (u) / 100)
    if (!p) return;
    lx = SCX(34); ly = SCY(33); lr = W * 15 / 100; if (lr < 4 * Q) lr = 4 * Q;
    bptq(p, SCX(2), SCY(10)); bptq(p, SCX(88), SCY(10)); bptq(p, SCX(97), SCY(19)); bptq(p, SCX(97), SCY(47)); bptq(p, SCX(88), SCY(56));
    bptq(p, SCX(22), SCY(56));
    bhole_circ(p, lx, ly, lr, 180);                       /* the lens ring: cut out, joined from the housing's bottom edge */
    bptq(p, SCX(13), SCY(47)); bptq(p, SCX(13), SCY(19)); bptq(p, SCX(2), SCY(17));
    bdrop_if_small(b);
    bdiscq(b, col, lx, ly, lr * 55 / 100, 15);            /* the glass */
    p = bnew(b, col);                                     /* post + foot */
    if (p) { bptq(p, SCX(57), SCY(55)); bptq(p, SCX(67), SCY(55)); bptq(p, SCX(67), SCY(85)); bptq(p, SCX(80), SCY(85)); bptq(p, SCX(80), SCY(92));
             bptq(p, SCX(44), SCY(92)); bptq(p, SCX(44), SCY(85)); bptq(p, SCX(57), SCY(85)); bdrop_if_small(b); }
#undef SCX
#undef SCY
}
/* the warning triangle (European style): an equilateral triangle with truly rounded corners and a red border of even width round a
   dark middle; the pictogram goes inside. Built as the corner-centre triangle T grown by TRI_RO (outside) and TRI_RI (inside): the
   border is exactly TRI_RO - TRI_RI wide everywhere, the corners are circle arcs (7 points each). */
#define TRI_RO 9
#define TRI_RI 1
static void btri_contour(int *hx, int *hy, int r, int dir) {   /* 21 points, Q units; dir 1 = clockwise */
    static const int tx[3] = { 50 * Q, 88 * Q, 12 * Q };       /* T: side 76, apex up */
    static const int ty[3] = { 15 * Q, 15 * Q + 1053, 15 * Q + 1053 };   /* + 76 * 0.866 units */
    int c, k, n = 0;
    for (c = 0; c < 3; c++) for (k = 0; k <= 6; k++) {
        int pos = -60 + 120 * c + 20 * k;                           /* normals: apex -60..60, right 60..180, left 180..300 */
        hx[n] = tx[c] + qmul(qsin(pos), r * Q); hy[n] = ty[c] - qmul(qcos(pos), r * Q); n++;
    }
    if (!dir) for (k = 0; k < 10; k++) { int t = hx[1 + k]; hx[1 + k] = hx[20 - k]; hx[20 - k] = t; t = hy[1 + k]; hy[1 + k] = hy[20 - k]; hy[20 - k] = t; }
}
static void btri_ring(bb_t *b) {
    bp_t *p = bnew(b, CL_NAVD_RED); int ox[21], oy[21], ix[21], iy[21], i;
    if (!p) return;
    btri_contour(ox, oy, TRI_RO, 1);
    for (i = 0; i < 21; i++) bptq(p, ox[i], oy[i]);
    btri_contour(ix, iy, TRI_RI, 1);
    bholeq(p, ix, iy, 21);
    bdrop_if_small(b);
}
/* a car in profile (the accident-sign pictogram: low body, glasshouse, no wheels drawn), nose at (nx,ny) = the bottom of the nose,
   facing right (s = 1) or left (-1), tilted t degrees nose up, L long */
static void bcar_prof(bb_t *b, uint8_t col, int nx, int ny, int s, int t, int L) {
    static const int cx[11] = { 0, 0, 5, 28, 40, 72, 84, 100, 100, 96, 4 }, cy[11] = { 4, 20, 25, 27, 48, 48, 29, 26, 4, 0, 0 };
    bp_t *p = bnew(b, col); int i, ct = qcos(t), st = qsin(t);
    if (!p) return;
    for (i = 0; i < 11; i++) {
        int lx = -cx[i] * L * Q / 100, ly = -cy[i] * L * Q / 100, rx = qmul(lx, ct) + qmul(ly, st), ry = qmul(ly, ct) - qmul(lx, st);
        bptq(p, nx * Q + s * rx, ny * Q + ry);
    }
    bdrop_if_small(b);
}
/* a car from behind, simple: the cabin (trapezoid) on a wider body, one polygon; top left x,y, w wide, 0.86 w high */
static void bcar_rear(bb_t *b, uint8_t col, int x, int y, int w) {
    static const int rx[10] = { 20, 80, 90, 100, 100, 92, 8, 0, 0, 10 }, ry[10] = { 0, 0, 40, 46, 86, 86, 86, 86, 46, 40 };
    bp_t *p = bnew(b, col); int i;
    if (!p) return;
    for (i = 0; i < 10; i++) bptq(p, x * Q + rx[i] * w * Q / 100, y * Q + ry[i] * w * Q / 100);
    bdrop_if_small(b);
}

static void bicon(bb_t *b, const struct cl_nav_view *v, enum cl_navd_shape sh, int ang) {
    int lim = v ? v->limit : 0, i;
    switch (sh) {
    case CLS_LIMIT:
        bsign(b, 50, 50, 47, lim > 0 ? lim : 0);
        break;
    case CLS_CAMERA:
        if (v && v->cam == 1) {   /* red light camera: a slim traffic-light outline, only the red lamp lit, + the camera */
            bp_t *p = bnew(b, CL_NAVD_WHITE);
            if (p) { bpt(p, 8, 20); bpt(p, 22, 20); bpt(p, 25, 23); bpt(p, 25, 81); bpt(p, 22, 84); bpt(p, 8, 84); bpt(p, 5, 81); bpt(p, 5, 23);
                bhole_rect(p, 8, 23, 22, 81);
                bdrop_if_small(b); }
            bdisc(b, CL_NAVD_RED, 15, 34, 5, 15);
            bspeedcam(b, CL_NAVD_WHITE, 33, 30, 62);   /* slim light + the roadside camera, bottoms level */
        } else if (v && v->cam == 2) {   /* average speed: the camera over a thin grey bracket (the measured section). no
                                            small limit sign beside it any more (the limit is on show by itself whenever nothing else is) */
            bp_t *p;
            bspeedcam(b, CL_NAVD_WHITE, 18, 6, 64);
            p = bnew(b, CL_NAVD_AMBER);   /* a thin section bracket under it, a little wider than the camera;
                                             amber, so average-speed reads apart from a fixed camera at a glance */
            if (p) { bpt(p, 10, 70); bpt(p, 14, 70); bpt(p, 14, 79); bpt(p, 86, 79); bpt(p, 86, 70); bpt(p, 90, 70); bpt(p, 90, 83); bpt(p, 10, 83); bdrop_if_small(b); }
        } else bspeedcam(b, CL_NAVD_WHITE, 10, 13, 80);   /* fixed camera: the compact pictogram alone (no limit roundel beside it) */
        break;
    case CLS_ZONE:   /* danger zone (cameras that may not be named): the warning triangle, a camera pictogram inside */
        btri_ring(b);
        bspeedcam(b, CL_NAVD_WHITE, 34, 50, 32);
        break;
    case CLS_HAZARD: {   /* the warning triangle, a white '!' (tapered bar with a rounded top + round dot) */
        bp_t *p;
        btri_ring(b);
        p = bnew(b, CL_NAVD_WHITE);
        if (p) { int a; for (a = 270; a <= 450; a += 30) bcpt(p, 50 * Q, 37 * Q, 4 * Q, a);
            bptq(p, 52 * Q, 62 * Q); bptq(p, 48 * Q, 62 * Q); bdrop_if_small(b); }
        bdiscq(b, CL_NAVD_WHITE, 50 * Q, 70 * Q, 4 * Q + Q / 2, 20);
        break; }
    case CLS_CRASH:   /* the warning triangle, two cars in profile nose to nose, tilted up by the hit (the accident sign) */
        btri_ring(b);
        bcar_prof(b, CL_NAVD_WHITE, 49, 70, 1, 12, 28);
        bcar_prof(b, CL_NAVD_WHITE, 51, 70, -1, 12, 28);
        break;
    case CLS_CLOSURE: {   /* no entry: a red roundel with the bar cut out, the white bar inside it (a gap round it: reads in one colour) */
        bp_t *p = bnew(b, CL_NAVD_RED); int a;
        if (p) { for (a = 0; a < 360; a += 6) bcpt(p, 50 * Q, 50 * Q, 46 * Q, a);
            bcpt(p, 50 * Q, 50 * Q, 46 * Q, 0); bhole_rect(p, 15, 40, 85, 60); bdrop_if_small(b); }
        brect(b, CL_NAVD_WHITE, 19, 44, 81, 56);
        break; }
    case CLS_TRAFFIC:   /* the warning triangle, a queue: three car rears in a row */
        btri_ring(b);
        for (i = 0; i < 3; i++) bcar_rear(b, CL_NAVD_WHITE, 25 + i * 18, 64, 15);
        break;
    case CLS_POLICE: {   /* a low car front outline (windscreen + lamps cut out), a slim light bar on the roof: left half blue, right half red */
        static const int px[16] = { 32, 68, 76, 90, 94, 94, 82, 82, 18, 18, 6, 6, 10, 24, 24, 24 };
        static const int py[16] = { 30, 30, 46, 50, 56, 82, 82, 76, 76, 82, 82, 56, 50, 46, 46, 46 };
        bp_t *p;
        brect(b, CL_NAVD_BLUE, 36, 18, 48, 25); brect(b, CL_NAVD_RED, 52, 18, 64, 25);   /* a gap between: two-tone even as white | orange-red (no blue on the F80) */
        p = bnew(b, CL_NAVD_WHITE);
        if (!p) break;
        bpt(p, px[0], py[0]); {   int hx[4] = { 36, 64, 70, 30 }, hy[4] = { 35, 35, 46, 46 }; bhole(p, hx, hy, 4); }
        for (i = 1; i < 5; i++) bpt(p, px[i], py[i]);
        {   int hx[4] = { 74, 88, 88, 72 }, hy[4] = { 56, 56, 62, 62 }; bhole(p, hx, hy, 4); }
        for (i = 5; i < 12; i++) bpt(p, px[i], py[i]);
        {   int hx[4] = { 12, 26, 28, 12 }, hy[4] = { 56, 56, 62, 62 }; bhole(p, hx, hy, 4); }
        bpt(p, px[12], py[12]); bpt(p, px[13], py[13]);
        bdrop_if_small(b);
        break; }
    case CLS_SPEAKER: {   /* convoy talking: a slim speaker, two thin blue arcs */
        bp_t *p = bnew(b, CL_NAVD_WHITE);
        if (p) { bpt(p, 22, 42); bpt(p, 31, 42); bpt(p, 45, 30); bpt(p, 48, 30); bpt(p, 48, 70); bpt(p, 45, 70); bpt(p, 31, 58); bpt(p, 22, 58); bdrop_if_small(b); }
        bband(b, CL_NAVD_BLUE, 50, 50, 10, 14, 50, 80);   /* slimmer cone, thinner waves */
        bband(b, CL_NAVD_BLUE, 50, 50, 20, 24, 45, 90);
        break; }
    case CLS_SWATCH:   /* the colour check: 8 squares, palette indices ang .. ang+7 (left to right, top row first), all inside x <= 84
                          (the 6WA cluster cuts the box off right of ~85). 8 a view: 16 colours would need 36 calls (> 24 a step) */
        for (i = 0; i < 8; i++) brect(b, (uint8_t)(CL_NAVD_RAW + ((ang + i) & 31)), 2 + (i % 4) * 21, i < 4 ? 12 : 54, 19 + (i % 4) * 21, i < 4 ? 46 : 88);
        break;
    case CLS_CAL: {   /* calibration. A thin white frame exactly on the region's 0..100 edges and a clean right-turn arrow
                         inside; ang 5 (the ruler) = the frame with ticks every 10 units along the top and left edges (orange-red long
                         ones at 50), so a filmed HUD shows how far it reaches. Frame thickness th keeps >= ~2 px on small regions. */
        int th = ang == CL_NAVD_CAL_C || ang == CL_NAVD_CAL_D ? 5 : ang == CL_NAVD_CAL_B ? 3 : 2; unsigned from2;
        if (ang == CL_NAVD_CAL_RULER) {
            bp_t *p = bnew(b, CL_NAVD_WHITE);   /* the top edge as a comb: teeth down every 10 */
            if (p) { int x; bpt(p, 0, 0); bpt(p, 100, 0); bpt(p, 100, th);
                for (x = 90; x >= 10; x -= 10) { int L = x == 50 ? 0 : 8; bpt(p, x + 1, th); if (L) { bpt(p, x + 1, th + L); bpt(p, x - 1, th + L); } bpt(p, x - 1, th); }
                bpt(p, 0, th); bdrop_if_small(b); }
            p = bnew(b, CL_NAVD_WHITE);         /* the left edge as a comb: teeth right every 10 */
            if (p) { int y; bpt(p, 0, th); bpt(p, th, th);
                for (y = 10; y <= 90; y += 10) { int L = y == 50 ? 0 : 8; bpt(p, th, y - 1); if (L) { bpt(p, th + L, y - 1); bpt(p, th + L, y + 1); } bpt(p, th, y + 1); }
                bpt(p, th, 100); bpt(p, 0, 100); bdrop_if_small(b); }
            brect(b, CL_NAVD_RED, 49, th, 51, th + 16); brect(b, CL_NAVD_RED, th, 49, th + 16, 51);   /* the 50s: long, orange-red */
            brect(b, CL_NAVD_WHITE, 100 - th, th, 100, 100); brect(b, CL_NAVD_WHITE, th, 100 - th, 100 - th, 100);
            break;
        }
        brect(b, CL_NAVD_WHITE, 0, 0, 100, th); brect(b, CL_NAVD_WHITE, 0, 100 - th, 100, 100);
        brect(b, CL_NAVD_WHITE, 0, th, th, 100 - th); brect(b, CL_NAVD_WHITE, 100 - th, th, 100, 100 - th);
        from2 = b->n;
        broute(b, CL_NAVD_WHITE, 50, 100, 56, 90, 19, 9, 18, 19, 18, 0, 0);
        bfit(b, from2, 16, 14, 68, 72, 1);
        break; }
    default: break;
    }
}

/* the white roundabout route as ONE polygon: the entry stem (a vertical strip, x offset xo from the ring's middle), the band
   between the ring's circles round to the exit, the exit arm (radial) and its head. Every join is an exact line / circle crossing, so
   the stem and the exit run into the ring with clean straight edges and the inner and outer circles stay true arcs. t = 1: clockwise
   (left-hand traffic), -1: anticlockwise. Q units. */
static void bround_route(bb_t *b, int cx, int cy, int ri, int ro, int hw, int xo, int span, int L, int hl, int HW, int bottom, int step) {
    bp_t *p = bnew(b, CL_NAVD_WHITE); int t = span < 0 ? -1 : 1, pe = 180 + span, xb = xo + t * hw, xf = xo - t * hw;
    int di = qsqrt(ri * ri - hw * hw), dq = qsqrt(ro * ro - hw * hw), dh = dq + L;
    int ex = qsin(pe), ey = -qcos(pe), vx = qcos(pe), vy = qsin(pe);   /* the exit's outward unit and its clockwise side */
    int ti = qasin(hw, ri), to = qasin(hw, ro);
#define AP(d, off) bptq(p, cx + qmul(ex, (d)) + qmul(vx, (off)), cy + qmul(ey, (d)) + qmul(vy, (off)))
    if (!p) return;
    bptq(p, cx + xb, bottom);                                                  /* the stem, behind side */
    bptq(p, cx + xb, cy + qsqrt(ri * ri - xb * xb));
    barc_in(p, cx, cy, ri, 180 - qasin(xb, ri), pe + t * ti, step);               /* the inner circle, round to the exit */
    AP(di, t * hw); AP(dh, t * hw); AP(dh, t * HW); AP(dh + hl, 0); AP(dh, -t * HW); AP(dh, -t * hw); AP(dq, -t * hw);
    barc_in(p, cx, cy, ro, pe - t * to, 180 - qasin(xf, ro), step);              /* the outer circle, back to the stem */
    bptq(p, cx + xf, cy + qsqrt(ro * ro - xf * xf));
    bptq(p, cx + xf, bottom);
#undef AP
    bdrop_if_small(b);
}

int cl_navd_alert_pct(enum cl_navd_shape sh) {
    switch (sh) {
    case CLS_CAMERA: return CL_NAVD_CAMERA_PCT;   /* a solid block: a touch smaller to look the same weight */
    case CLS_ZONE: case CLS_LIMIT: case CLS_POLICE: case CLS_HAZARD: case CLS_CRASH: case CLS_CLOSURE: case CLS_TRAFFIC:
        return CL_NAVD_ALERT_PCT;
    case CLS_SPEAKER: return CL_NAVD_TALK_PCT;
    default: return 100;
    }
}
int cl_navd_bar(const struct cl_nav_view *v) {
    unsigned m;
    if (!v || v->kind != CLN_TURN || !v->dist[0]) return -1;
    m = cl_nav_metres(v->dist, v->unit);
    if (m > CL_NAVD_BAR_M) return -1;
    return (int)((m * 10 + CL_NAVD_BAR_M - 1) / CL_NAVD_BAR_M);
}
/* grey comes out white ('colour off'): side roads keep a gap from the route, else they would merge into it and the way to go
   would not read. With real grey they join the route . */
static int g_one_colour;
static int g_hud;   /* the HUD (picture image under 100 px tall): the limit beside a turn gets more of the box */
unsigned cl_navd_pic(const struct cl_nav_view *v, enum cl_navd_shape sh, int ang, uint16_t xy[][2 * CL_NAVD_PTS], unsigned *np, uint8_t *col, unsigned max) {
    static bb_t B; bb_t *b = &B; unsigned i, k, out = 0, from; int jx = 50, jy = 50, lt = v ? v->left_traffic : 0, s, a;
    int nl = 0, bar = cl_navd_bar(v), rw = 100, rh = 100, turnish = sh == CLS_ARROW || sh == CLS_UTURN || sh == CLS_ROUNDABOUT || sh == CLS_KEEP || sh == CLS_FLAG;
    b->n = 0;
    if (v && v->kind == CLN_TURN) { while (nl < CL_NAV_LANES && v->lanes[nl]) nl++; }
    int slim = !g_hud && turnish && sh != CLS_FLAG && v && v->kind == CLN_TURN && v->limit > 0 && v->limit < 1000;   /* not on the HUD - it squeezed the arrows and got cut; the limit shows there whenever no turn does */   /* not on arrive (the flag needs every polygon) */   /* the road's limit beside the turn */
    if (g_hud && turnish) bar = -1;   /* HUD roundabouts small): no distance bar on the HUD - the distance
                                         is written right beside the picture, so the turn takes the whole width */
    if (turnish && v && v->kind == CLN_TURN) { rw = slim ? 70 : g_hud ? 100 : 84;   /* turns with side roads came out tiny next to the sign): the arrow keeps 70 % of the width */ if (nl) rh = 78; }
    switch (sh) {
    case CLS_ARROW: case CLS_UTURN: case CLS_KEEP: {
        int A = sh == CLS_UTURN ? (ang > 0 ? 180 : -180) : ang, aa = A < 0 ? -A : A; unsigned st;
        int yj = aa == 0 ? 30 : aa <= 30 ? 56 : aa <= 60 ? 54 : aa <= 100 ? 56 : aa >= 170 ? 50 : 48;
        int R = aa <= 30 ? 34 : aa <= 60 ? 24 : aa >= 170 ? 15 : aa > 100 ? 17 : 19, ext = aa == 0 ? 0 : aa <= 30 ? 10 : aa <= 60 ? 12 : aa >= 170 ? 16 : aa > 100 ? 6 : 9;
        int hl = aa >= 170 ? 17 : 19, hw = aa >= 170 ? 16 : 18;
        /* grey first: the junction's other roads (the phone's arms), then the fork's other branch */
        st = b->n;
        if (sh == CLS_KEEP) broute(b, CL_NAVD_GREY, 50, 100, yj, -A, R, 22, 12, 0, 0, 0, 0);
        {   int gx, gy; broute(b, CL_NAVD_WHITE, 50, 100, yj, A, R, ext, 18, hl, hw, &gx, &gy);
            jx = gx; jy = gy; b->n--; }   /* only the junction point (the route is drawn after the grey) */
        if (!A) jy = 62;               /* straight on: the crossing roads lower down the stem, clear of the head */
        if (v && sh != CLS_KEEP) for (k = 0; k < (unsigned)v->narms; k++) {
            a = v->arms[k]; if (a == A || a == 180 || a == -180) continue;
            /* thinner than the route (), so the route still reads if the grey comes out white */
            { int g = g_one_colour ? 13 : 0;
              broad(b, CL_NAVD_GREY, jx + qmul(qsin(a), g), jy - qmul(qcos(a), g), a, (a == 0 ? jy - 4 : 36) - g, 9); }   /* from the junction itself */
        }
        broute(b, CL_NAVD_WHITE, 50, 100, yj, A, R, ext, 18, hl, hw, 0, 0);
        bfit(b, st, 0, 0, rw, rh, 1);
        break; }
    case CLS_ROUNDABOUT: {   /* built straight in the region's own scale (no fit afterwards), its middle on a whole pixel */
        int sc = rh, span, xo = 0, t, as, CX, CY, RI, RO, HWQ, mnx, mxx, sx; unsigned st0 = b->n;
#define RS(v) ((v) * Q * sc / 100)
        /* so a 1st-exit-left arrow is never squashed against the left edge: built, measured, moved
           sideways by whole pixels to sit inside the box, and only if still too wide built again a little smaller */
    rb_again:
        b->n = st0; xo = 0;
        CX = rw / 2 * Q; CY = rh * Q - RS(54); CY = (CY + Q / 2) / Q * Q;
        RI = RS(16); RO = RS(26); HWQ = RS(7);
        /* the route round the ring: right-hand traffic anticlockwise (positions down from 180), left-hand traffic clockwise */
        a = ang; if (a <= -180) a = -179; if (a > 180) a = 180;
        if (lt) span = a + 180; else span = -(180 - a);
        t = span < 0 ? -1 : 1;
        if (span > -50 && span < 50) span = 50 * t;
        if (span > 330 || span < -330) span = 330 * t;   /* a U-turn: the way out next to the way in, the stem moved aside */
        as = span < 0 ? -span : span;
        /* the grey ring thinner than the white route round it (the route still reads if grey comes out white) */
        bbandq(b, CL_NAVD_GREY, CX, CY, RI + RS(3), RO - RS(3), 0, 360, 6);
        if (v) for (k = 0; k < (unsigned)v->narms; k++) { a = v->arms[k]; if (a == ang || a == 180 || a == -180) continue;
            { int g = RS(g_one_colour ? 27 : 21); broadq(b, CL_NAVD_GREY, CX + qmul(qsin(a), g), CY - qmul(qcos(a), g), a, RS(41) - g, RS(8)); } }   /* joined to the ring */
        /* the stem moves aside (away from the exit) only as far as needed for the inner circle to show between the way in and out */
        while (xo * t > -RS(12) && as + qasin(-t * (xo + t * HWQ), RI) + qasin(HWQ, RI) > 350) xo -= t * Q / 2;
        bround_route(b, CX, CY, RI, RO, HWQ, xo, span, RS(6), RS(14), RS(13), rh * Q, as <= 160 ? 6 : as <= 240 ? 8 : 10);
        mnx = 1 << 20; mxx = -(1 << 20);
        for (i = st0; i < b->n; i++) for (k = 0; k < b->p[i].n; k++) { if (b->p[i].x[k] < mnx) mnx = b->p[i].x[k]; if (b->p[i].x[k] > mxx) mxx = b->p[i].x[k]; }
        if (mxx - mnx > rw * Q && sc > 50) { sc -= 2; goto rb_again; }
        sx = mnx < 0 ? -mnx : mxx > rw * Q ? rw * Q - mxx : 0;
        if (sx) { sx = sx > 0 ? (sx + Q - 1) / Q * Q : -((-sx + Q - 1) / Q * Q);
            for (i = st0; i < b->n; i++) for (k = 0; k < b->p[i].n; k++) b->p[i].x[k] += sx; }
#undef RS
        break; }
    case CLS_FLAG:   /* arrive (premium): a slim pole, a chequered flag (3 x 5 squares, white corners), a small amber dot at its foot */
        from = b->n;
        brect(b, CL_NAVD_WHITE, 34, 10, 39, 82);
        /* 5 x 3 squares, so all four corners are white and the flag's left and right edges read on black */
        for (i = 0; i < 15; i++) if ((i % 5 + i / 5) % 2 == 0) brect(b, CL_NAVD_WHITE, 39 + (i % 5) * 8, 10 + (i / 5) * 9, 47 + (i % 5) * 8, 19 + (i / 5) * 9);
        bdisc(b, CL_NAVD_AMBER, 36, 90, 5, 30);
        bfit(b, from, 0, 0, rw, rh, 1);
        break;
    default:
        bicon(b, v, sh, ang);
        break;
    }
    (void)s;
    /* lane row under the picture */
    if (nl && turnish) {
        static const int slot[7] = { 0, 84, 42, 28, 21, 17, 14 };
        int sw = slot[nl], y = 91;
        for (k = 0; k < (unsigned)nl; k++) { char c = v->lanes[k]; int up = c >= 'A' && c <= 'Z', la = (c == 'L' || c == 'l') ? -45 : (c == 'R' || c == 'r') ? 45 : 0;
            if (up) bsmallarrow(b, CL_NAVD_WHITE, sw * (int)k + sw / 2, y, la, 16, 4, 7, 6);
            else bsmallarrow(b, CL_NAVD_GREY, sw * (int)k + sw / 2, y + 1, la, 12, 2, 5, 4); }   /* lanes not to take smaller */
    }
    /* with a known limit the sign sits top-right of the turn picture (round:
       the picture box is square), the distance bar shortens under it */
    if (slim && b->n + 6 + (bar >= 0 ? 2 : 0) > CL_NAVD_PMAX) slim = 0;   /* no room left: the turn as before, never a half-drawn picture */
    if (slim) bsign(b, 85, 15, 15, v->limit);   /* cluster only: top-right corner; the distance bar gives way (the distance is in the text) */   /* bigger */
    /* distance bar on the right: grey track, white part = the distance left */
    if (bar >= 0 && turnish && !slim) {
        int y0 = slim ? (g_hud ? 54 : 50) : 6, H = 96 - y0;
        bp_t *p = bnew(b, CL_NAVD_GREY); bpt(p, 92, y0); bpt(p, 95, y0); bpt(p, 95, 96); bpt(p, 92, 96); bdrop_if_small(b);   /* thin track */
        if (bar > 0) { int top = 96 - H * bar / 10; p = bnew(b, CL_NAVD_WHITE); bpt(p, 90, top); bpt(p, 97, top); bpt(p, 97, 96); bpt(p, 90, 96); bdrop_if_small(b); }
    }
    /* out: grey first, then the rest in drawing order (later items cover earlier ones); the ONE rounding to the grid, clamped to the box.
       Points that round onto the one before are dropped (no zero-length edges) */
    for (s = 0; s < 2; s++) for (i = 0; i < b->n && out < max; i++) {
        bp_t *p = &b->p[i]; unsigned n = 0; if ((s == 0) != (p->col == CL_NAVD_GREY)) continue;
        for (k = 0; k < p->n; k++) { uint16_t X = (uint16_t)qout(p->x[k]), Y = (uint16_t)qout(p->y[k]);
            if (n && xy[out][2 * n - 2] == X && xy[out][2 * n - 1] == Y) continue;
            xy[out][2 * n] = X; xy[out][2 * n + 1] = Y; n++; }
        if (n >= 3) { np[out] = n; col[out] = p->col; out++; }
    }
    return out;
}

/* ---- drawing ---- */
/* (second car test): the HUD shows a box ~40 wide x ~45-50 tall at the top left, so the HUD region is no longer square:
   *sx / *sy = how many pixels the picture's 0..100 units span across / down. cl_navd_region = the square one (the smaller side). */
void cl_navd_region2(const cl_navd *n, int *x, int *y, int *sx, int *sy) {
    const cl_profile *p = &n->s->prof; int w = p->box_x1 - p->box_x0, h = p->box_y1 - p->box_y0, s0 = w < h ? w : h;
    int ox = p->box_x0 + (w - s0) / 2, oy = p->box_y0 + (h - s0) / 2;
    *x = ox; *y = oy; *sx = *sy = s0;
    if (n->cal) {
        if (n->cal == CL_NAVD_CAL_B) *sx = *sy = s0 * 60 / 100;
        else if (n->cal == CL_NAVD_CAL_C) *sx = *sy = s0 * 40 / 100;
        else if (n->cal == CL_NAVD_CAL_D) { *sx = *sy = s0 * 40 / 100; *y = oy + s0 * 30 / 100; }
        return;
    }
    if (n->swatch) return;                                 /* the colour check: the whole box (its squares stay inside x <= 84) */
    if (n->hudbox[2] > n->hudbox[0] && n->hudbox[3] > n->hudbox[1]) {
        *x = n->hudbox[0]; *y = n->hudbox[1]; *sx = n->hudbox[2] - n->hudbox[0]; *sy = n->hudbox[3] - n->hudbox[1]; return;
    }
    {   int bx, by, bs;   /* (car logs): the picture image's own size (ImageGetSize: HUD 120 x 72, cluster 176 x 126) = the whole image */
        if (cl_hud_imgbox(n->s, &bx, &by, &bs)) { *x = bx; *y = by; *sx = *sy = bs; return; } }
    if (n->picmode == CL_NAVD_PIC_FULL) { *sx = *sy = s0 * CL_NAVD_FULL_PCT / 100; return; }
    *sx = s0 * CL_NAVD_SAFE_PCT / 100; *sy = s0 * CL_NAVD_SAFE_H_PCT / 100;
}
void cl_navd_region(const cl_navd *n, int *x, int *y, int *sz) {
    int sx, sy; cl_navd_region2(n, x, y, &sx, &sy); *sz = sx < sy ? sx : sy;
}
/* unsigned division by a variable without libgcc's __aeabi_uidiv (its divide-by-zero path needs raise(), not in our stubs) */
static unsigned udiv(unsigned a, unsigned b) {
    unsigned q = 0, r = 0; int i;
    if (!b) return 0;
    for (i = 31; i >= 0; i--) { r = r << 1 | ((a >> i) & 1u); if (r >= b) { r -= b; q |= 1u << i; } }
    return q;
}
static int have_pics(const cl_hud *s) { return s->prof.pic_a && s->prof.pic_b && s->prof.box_x1 > s->prof.box_x0; }
void cl_navd_init(cl_navd *n, cl_hud *s) {
    static const uint8_t pal[CL_NAVD_ROLES] = CL_NAVD_PAL_DEFAULT;
    memset(n, 0, sizeof *n); n->s = s; n->shape = CLS_NONE; memcpy(n->pal, pal, sizeof pal);
}
/* texts only: the turn in words in front of the street (no arrow to show it) */
static const char *turn_word(enum cl_navd_shape sh, int a) {
    int aa = a < 0 ? -a : a;
    if (sh == CLS_ROUNDABOUT) return "ROUNDABOUT";
    if (sh == CLS_UTURN) return "U-TURN";
    if (sh == CLS_FLAG) return "ARRIVE";
    if (sh == CLS_KEEP) return a < 0 ? "KEEP LEFT" : "KEEP RIGHT";
    if (sh != CLS_ARROW) return "";
    if (!aa) return "AHEAD";
    if (aa <= 60) return a < 0 ? "BEAR LEFT" : "BEAR RIGHT";
    if (aa >= 120) return a < 0 ? "SHARP LEFT" : "SHARP RIGHT";
    return a < 0 ? "LEFT" : "RIGHT";
}

static void texts_for(const struct cl_nav_view *v, char *street, char *dist, char *unit) {
    snprintf(street, CL_TEXT_MAX + 1, "%s", v->street);
    if (v->kind == CLN_CAMERA && v->limit > 0 && v->limit <= 250 && strlen(v->street) + 4 <= CL_TEXT_MAX) {
        char num[8]; size_t k = strlen(street); snprintf(num, sizeof num, " %d", v->limit % 1000);
        if (k + strlen(num) <= CL_TEXT_MAX) memcpy(street + k, num, strlen(num) + 1);
    }
    snprintf(dist, 8, "%s", v->dist); snprintf(unit, 4, "%s", v->unit);
}

static void forget(cl_navd *n) { n->street[0] = n->dist[0] = n->unit[0] = 0; n->pic_drawn = 0; n->shape = CLS_NONE; n->text_coloured = 0; }

static void clear(cl_navd *n, unsigned long long now) {
    cl_hud *s = n->s;
    cl_hud_vis(s, s->prof.frame, 0, now);
    if (have_pics(s)) { cl_hud_remove(s, s->prof.pic_a, now); cl_hud_remove(s, s->prof.pic_b, now); cl_hud_swap(s, s->prof.pic_a, s->prof.pic_b, now); }
    cl_hud_text(s, s->prof.street, "", now); cl_hud_text(s, s->prof.dist, "", now); cl_hud_text(s, s->prof.unit, "", now);
    cl_hud_vis(s, s->prof.street, 0, now);
    n->shown = 0; n->shown_changed = 1; forget(n);
    LOG("nav cleared");
}

static void draw(cl_navd *n, const struct cl_nav_view *v, unsigned long long now) {
    cl_hud *s = n->s; char st[CL_TEXT_MAX + 1], di[8], un[4]; enum cl_navd_shape sh; int ang, bad = 0; unsigned sent0 = s->sent;
    texts_for(v, st, di, un);
    cl_navd_shape(v, &sh, &ang);
    if (n->textonly && v->kind == CLN_TURN && turn_word(sh, ang)[0]) {   /* no arrow = say the turn */
        char t[CL_TEXT_MAX + 1]; snprintf(t, sizeof t, "%s %s", turn_word(sh, ang), v->street); memcpy(st, t, sizeof t);
    }
    if (n->swatch) { sh = CLS_SWATCH; ang = (n->swatch - 1) & 31; snprintf(st, sizeof st, "COLOURS %u-%u", (unsigned)ang & 31u, ((unsigned)ang & 31u) + 7u); di[0] = un[0] = 0; }
    if (n->cal) {   /* calibration views, labelled in the street text */
        static const char *const lab[6] = { "", "SIZE A FULL BOX", "SIZE B 60 TOP LEFT", "SIZE C 40 TOP LEFT", "SIZE D 40 MID LEFT", "RULER TICKS EVERY 10" };
        sh = CLS_CAL; ang = n->cal > 0 && n->cal <= 5 ? n->cal : 1; snprintf(st, sizeof st, "%s", lab[ang]); di[0] = un[0] = 0;
    }
    if (!n->shown) {
        bad |= cl_hud_vis(s, s->prof.street, 1, now); bad |= cl_hud_vis(s, s->prof.dist, 1, now); bad |= cl_hud_vis(s, s->prof.unit, 1, now);
        bad |= cl_hud_vis(s, s->prof.frame, 1, now);
        forget(n);
        if (!bad) { n->shown = 1; n->shown_changed = 1; LOG("nav on"); }
    }
    if (!bad && n->text_amber && !n->text_coloured) {   /* opt-in: BMW's amber guidance texts (unproven call on a text handle) */
        bad |= cl_hud_fill(s, s->prof.street, n->pal[CL_NAVD_AMBER], now); bad |= cl_hud_fill(s, s->prof.dist, n->pal[CL_NAVD_AMBER], now);
        bad |= cl_hud_fill(s, s->prof.unit, n->pal[CL_NAVD_AMBER], now);
        if (!bad) { n->text_coloured = 1; LOG("texts amber (palette %u)", (unsigned)n->pal[CL_NAVD_AMBER]); }
    }
    if (!bad && strcmp(st, n->street)) { bad |= cl_hud_text(s, s->prof.street, st, now); if (!bad) memcpy(n->street, st, sizeof st); }
    if (!bad && strcmp(di, n->dist)) { bad |= cl_hud_text(s, s->prof.dist, di, now); if (!bad) memcpy(n->dist, di, sizeof di); }
    if (!bad && strcmp(un, n->unit)) { bad |= cl_hud_text(s, s->prof.unit, un, now); if (!bad) memcpy(n->unit, un, sizeof un); }
    {   /* what else the picture depends on (arms, lanes, bar step, side, style) */
        int key = v->left_traffic * 3 + n->classic * 7 + (n->classic ? 0 : cl_navd_bar(v) * 131) + v->limit * 1009 + v->cam * 17 + n->swatch * 7919 + n->cal * 104729, k;
        if (!n->classic) { for (k = 0; k < v->narms && k < CL_NAV_ARMS; k++) key = key * 31 + v->arms[k]; for (k = 0; v->lanes[k] && k < CL_NAV_LANES; k++) key = key * 31 + v->lanes[k]; }
        if (n->pic_drawn && key != n->pic_key && now - n->pic_ms >= CL_NAVD_PIC_MS) n->pic_drawn = 0;
        if (!bad && have_pics(s) && !n->textonly && (!n->pic_drawn || sh != n->shape || ang != n->angle) && (!n->pic_drawn || now - n->pic_ms >= CL_NAVD_PIC_MS)) {
            static uint16_t xy[CL_NAVD_PMAX][2 * CL_NAVD_PTS], ab[2 * CL_NAVD_PTS]; uint8_t col[CL_NAVD_PMAX]; unsigned np[CL_NAVD_PMAX], i, cnt, need, fills = 0; int last = -1;
            int sx, sy, ox, oy, fit = 0, fk = 1000, fx = 0, fy = 0, fbx = 0, fby = 0;
            cl_navd_region2(n, &ox, &oy, &sx, &sy);
            if (n->classic) { uint16_t cxy[12][16]; unsigned j; cnt = cl_navd_polys(sh, ang, v->left_traffic, cxy, np, 12);
                for (i = 0; i < cnt; i++) { col[i] = CL_NAVD_WHITE; for (j = 0; j < 16; j++) xy[i][j] = (uint16_t)(cxy[i][j] * 10); } }
            else { int iw0, ih0; g_one_colour = n->pal[CL_NAVD_GREY] == n->pal[CL_NAVD_WHITE]; g_hud = cl_hud_imgdims(s, &iw0, &ih0) && ih0 < 100; cnt = cl_navd_pic(v, sh, ang, xy, np, col, CL_NAVD_PMAX); }
            for (i = 0; i < cnt; i++) { col[i] = col[i] >= CL_NAVD_RAW ? (uint8_t)(col[i] - CL_NAVD_RAW) : n->pal[col[i] < CL_NAVD_ROLES ? col[i] : 0]; }   /* role -> palette */
            for (i = 0; i < cnt; i++) if ((int)col[i] != last) { fills++; last = col[i]; }
            {   /* (car logs): with the image size known, the drawing itself (its own bounding box) is fitted: as tall as the
                   image allows (width permitting); HUD from x 0, cluster centred and left of x CL_IMG_CL_MAXX */
                int iw, ih; fit = 0;
                if (!n->cal && !n->swatch && !n->hudbox[2] && cnt && cl_hud_imgdims(s, &iw, &ih)) {
                    int bx0 = 100000, by0 = 100000, bx1 = -1, by1 = -1, bw, bh, aw, ah, top, kx, ky; unsigned j;
                    for (j = 0; j < cnt; j++) for (i = 0; i < np[j]; i++) { int X = xy[j][2 * i], Y = xy[j][2 * i + 1];
                        bx0 = X < bx0 ? X : bx0; bx1 = X > bx1 ? X : bx1; by0 = Y < by0 ? Y : by0; by1 = Y > by1 ? Y : by1; }
                    bw = bx1 - bx0 > 0 ? bx1 - bx0 : 1; bh = by1 - by0 > 0 ? by1 - by0 : 1;
                    if (ih < 100) { ah = ih - 1; aw = CL_HUD_RIGHT - CL_HUD_LEFT; top = 0; }
                    else { ah = ih - 9; top = 4; aw = 2 * (CL_IMG_CL_MAXX - iw / 2); if (aw > iw - 8) aw = iw - 8; }
                    kx = (int)udiv((unsigned)(aw * 10000), (unsigned)bw); ky = (int)udiv((unsigned)(ah * 10000), (unsigned)bh); fk = kx < ky ? kx : ky;
                    {   /* arrows fill the height, alerts and signs a calmer ~70 % (BMW's own
                           warning icons sit smaller than its arrows); the talking speaker smaller still */
                        int pct = ih < 100 ? 100 : cl_navd_alert_pct(sh);   /* on the HUD the 60-px-wide
                                         visible part already keeps alerts small - full size there (as big as in the earlier videos) */
                        if (pct < 100) fk = (int)udiv((unsigned)(fk * pct), 100u); }
                    fy = top + (ah - bh * fk / 10000) / 2;
                    fx = ih < 100 ? CL_HUD_LEFT : iw / 2 - bw * fk / 20000;
                    fbx = bx0; fby = by0; fit = 1;
                } }
            need = 4 + fills + cnt; last = -1;
            if (s->sent - sent0 + need <= CL_MAX_CALLS_STEP) {   /* else the picture follows on the next tick (per-step call limit) */
                bad |= cl_hud_remove(s, s->prof.pic_a, now);
                for (k = 0; k < (int)cnt && !bad; k++) {
                    if ((int)col[k] != last) { bad |= cl_hud_fill(s, s->prof.pic_a, col[k], now); last = col[k]; }
                    {   unsigned m = 0;
                    for (i = 0; i < np[k]; i++) {
                        if (fit) { ab[2 * m] = (uint16_t)(fx + ((xy[k][2 * i] - fbx) * fk + 5000) / 10000); ab[2 * m + 1] = (uint16_t)(fy + ((xy[k][2 * i + 1] - fby) * fk + 5000) / 10000); }
                        else { ab[2 * m] = (uint16_t)(ox + (xy[k][2 * i] * sx + 500) / 1000); ab[2 * m + 1] = (uint16_t)(oy + (xy[k][2 * i + 1] * sy + 500) / 1000); }
                        if (m && ab[2 * m] == ab[2 * m - 2] && ab[2 * m + 1] == ab[2 * m - 1]) continue;   /* same pixel as the last point: no zero-length edge */
                        m++; }
                    if (m >= 3) bad |= cl_hud_poly(s, s->prof.pic_a, (uint16_t)k, ab, m, now); }
                }
                bad |= cl_hud_remove(s, s->prof.pic_b, now);
                bad |= cl_hud_vis(s, s->prof.pic_a, 1, now);
                bad |= cl_hud_swap(s, s->prof.pic_b, s->prof.pic_a, now);
                if (!bad) { n->pic_drawn = 1; n->shape = sh; n->angle = ang; n->pic_ms = now; n->blink_on = 1; n->blink_ms = now; n->pic_key = key; }
            }
        }
    }
    if (!bad && have_pics(s) && n->pic_drawn && !n->textonly) {
        if (v->blink && now - n->blink_ms >= CL_BLINK_MS) {
            n->blink_on = !n->blink_on; n->blink_ms = now;
            bad |= n->blink_on ? cl_hud_swap(s, s->prof.pic_b, s->prof.pic_a, now) : cl_hud_swap(s, s->prof.pic_a, s->prof.pic_b, now);
        } else if (!v->blink && !n->blink_on) { n->blink_on = 1; n->blink_ms = now; bad |= cl_hud_swap(s, s->prof.pic_b, s->prof.pic_a, now); }
    }
    if (bad) { forget(n); n->shown = 0; n->shown_changed = 1; s->retry_ms = now + 2000; LOG("nav could not be sent (link down): retry in 2 s"); }
}

int cl_navd_on_cluster(const cl_navd *n) {
    int w, h;
    if (!cl_hud_imgdims(n->s, &w, &h)) return n->s->picsize != CL_PIC_HUD;   /* no size yet: the cluster rule (never BMW's line hidden) */
    return h >= 100;
}
int cl_navd_hidden(const cl_navd *n, const struct cl_nav_view *v) {
    if (!v || v->kind != CLN_LIMIT || n->demo || n->cal || n->swatch || n->lim_cluster == CL_NAVD_LIMCL_ALWAYS) return 0;
    if (!cl_navd_on_cluster(n)) return 0;
    return n->lim_cluster == CL_NAVD_LIMCL_OFF || !v->speeding;
}

int cl_navd_tick(cl_navd *n, const struct cl_nav_view *v, unsigned long long now) {
    cl_hud *s = n->s;
    int want = v && v->kind != CLN_NONE && !cl_navd_hidden(n, v), cam = want && (v->kind == CLN_CAMERA || v->kind == CLN_ZONE);
    int foreign = s->foreign_seen && now - s->foreign_ms < CL_YIELD_MS;
    /* camera episodes: a new camera = it appears, or its distance jumps up (the one after) */
    if (cam) {
        unsigned m = cl_nav_metres(v->dist, v->unit);
        if (!n->cam_ep || m > n->cam_m + CL_NAVD_NEWCAM_M) { n->cam_ep = 1; n->cover_done = 0; }
        n->cam_m = m;
    } else n->cam_ep = 0;
    if (s->st == CL_REFUSED || !s->term_up) return want;
    if (now - s->term_up_ms < CL_YIELD_MS) return want;            /* just came up: watch first */
    if (now < s->retry_ms) return want;
    if (n->covering) {
        int keeps = s->foreign_seen && s->foreign_ms >= n->cover_ms + CL_NAVD_KEEPS_MS;
        if (!cam || keeps || now - n->cover_ms >= CL_NAVD_COVER_MS) {
            n->covering = 0; n->cover_done = 1; n->after_ms = now;
            if (keeps) { n->refusals++; n->shown = 0; n->shown_changed = 1; forget(n); LOG("camera cover: the other client keeps drawing (BMW nav): it wins"); }
            else { clear(n, now); LOG("camera cover ended: the other client's drawing comes back"); }
            return want;
        }
        draw(n, v, now);
        return 1;
    }
    if (foreign) {
        if (n->shown) { n->shown = 0; n->shown_changed = 1; forget(n); }   /* it draws over us: nothing to clear */
        if (cam && !n->cover_done && !(n->after_ms && now - n->after_ms < CL_NAVD_AFTER_MS)) {
            n->covering = 1; n->cover_ms = now; n->covers++;
            LOG("camera warning covers the other client's drawing (max %u s)", CL_NAVD_COVER_MS / 1000);
            draw(n, v, now);
            return 1;
        }
        return want;
    }
    if (n->after_ms && now - n->after_ms < CL_NAVD_AFTER_MS) return want;   /* after a cover: the other client may redraw first */
    if (want) { if (!s->prof.street) return 1; draw(n, v, now); return 1; }
    if (n->shown) clear(n, now);
    return 0;
}

void cl_navd_shutdown(cl_navd *n, unsigned long long now) {
    cl_hud *s = n->s;
    if (n->shown && s->term_up && !(s->foreign_seen && now - s->foreign_ms < CL_YIELD_MS)) clear(n, now);
}

void cl_navd_textonly(cl_navd *n, int on, unsigned long long now) {
    cl_hud *s = n->s;
    if (on == n->textonly) return;
    n->textonly = on;
    if (on && n->pic_drawn && have_pics(s)) { cl_hud_remove(s, s->prof.pic_a, now); cl_hud_remove(s, s->prof.pic_b, now); cl_hud_swap(s, s->prof.pic_a, s->prof.pic_b, now); }
    n->pic_drawn = 0;
}
