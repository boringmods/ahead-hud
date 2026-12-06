/* navd_test.c - host test of the nav layer (cl_navd.c) with simulated time and a captured 82/00 peer.
 * Run by test/clustertest.py (make cluster / make test). Prints "nav layer: OK (<n> checks)" or the failures (exit 1). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/cl_hud.h"
#include "../core/cl_nav.h"
#include "../core/cl_navd.h"
#include "../core/cl_demo.h"

static struct { uint16_t fkt; uint8_t p[408]; size_t n; } C[8192]; static unsigned nc;
static int bad_shape, verbose;
static int cap_send(void *u, uint16_t fkt, const uint8_t *p, size_t n) {
    (void)u;
    if (!cl_payload_ok(fkt, p, n)) bad_shape++;
    if (nc < 8192) { C[nc].fkt = fkt; C[nc].n = n > sizeof C[0].p ? sizeof C[0].p : n; memcpy(C[nc].p, p, C[nc].n); nc++; }
    return 0;
}
static void cap_log(void *u, const char *l) { (void)u; if (verbose) printf("  log: %s\n", l); }
static int fails, checks;
#define OK(c, m) do { checks++; if (!(c)) { printf("FAIL: %s (line %d)\n", m, __LINE__); fails++; } else if (verbose) printf("ok: %s\n", m); } while (0)
static uint16_t h0(unsigned i) { return (uint16_t)(C[i].p[0] << 8 | C[i].p[1]); }
static unsigned count(uint16_t fkt, unsigned from) { unsigned i, k = 0; for (i = from; i < nc; i++) k += C[i].fkt == fkt; return k; }
static int has_text(unsigned from, uint16_t h, const char *t) {
    unsigned i; size_t k, n = strlen(t);
    for (i = from; i < nc; i++) {
        if (C[i].fkt != CL_TEXT || h0(i) != h || C[i].n != 3 + 2 * n + 2) continue;
        for (k = 0; k < n; k++) if (C[i].p[3 + 2 * k] || C[i].p[4 + 2 * k] != (uint8_t)t[k]) break;
        if (k == n) return 1;
    }
    return 0;
}
static void answer(cl_hud *s, unsigned from, unsigned long long t) {   /* the cluster answers our calls (ours, never 'foreign') */
    unsigned i; for (i = from; i < nc; i++) cl_hud_report(s, C[i].fkt, CL_OP_RESULT_ACK, C[i].p, C[i].n, t);
}
static void foreign(cl_hud *s, unsigned long long t) {   /* another client (BMW nav / CarPlay Advanced) draws: a circle on picture 6 (a call we never send) */
    static const uint8_t p[] = { 0, 6, 0, 1, 0, 50, 0, 50, 0, 10 };
    cl_hud_report(s, CL_CIRCLE, CL_OP_START_RESULT_ACK, p, sizeof p, t);
}
static void view_turn(struct cl_nav_view *v, int type, int angle, int has, int lt, const char *road, const char *d, const char *u, int blink) {
    memset(v, 0, sizeof *v); v->kind = CLN_TURN; v->type = type; v->angle = angle; v->has_angle = has; v->left_traffic = lt; v->blink = blink;
    snprintf(v->street, sizeof v->street, "%s", road); snprintf(v->dist, sizeof v->dist, "%s", d); snprintf(v->unit, sizeof v->unit, "%s", u);
}
static void view_cam(struct cl_nav_view *v, enum cl_nav_kind k, int lim, const char *d, int blink) {
    memset(v, 0, sizeof *v); v->kind = k; v->limit = lim; v->blink = blink;
    strcpy(v->street, k == CLN_ZONE ? "DANGER ZONE" : "SPEED CAMERA"); snprintf(v->dist, sizeof v->dist, "%s", d); strcpy(v->unit, "m");
}

int main(int argc, char **argv) {
    cl_hud S; cl_navd N; struct cl_nav_view v, none; unsigned t0, i, k; int r; unsigned long long t;
    verbose = argc > 1 && !strcmp(argv[1], "-v");
    memset(&none, 0, sizeof none);

    /* 1. every maneuver type, both traffic sides, with and without an angle: a picture whose polygons fit the whitelist */
    {   int ty, lt, ha, allok = 1, anyflag = 0;
        for (ty = 0; ty <= 53; ty++) for (lt = 0; lt < 2; lt++) for (ha = 0; ha < 2; ha++) {
            enum cl_navd_shape sh; int a; uint16_t xy[12][16]; unsigned np[12], cnt;
            view_turn(&v, ty, ha ? 90 : 0, ha, lt, "X", "1", "m", 0);
            cl_navd_shape(&v, &sh, &a);
            cnt = cl_navd_polys(sh, a, lt, xy, np, 12);
            if (sh == CLS_NONE || cnt < 1 || cnt > 11) allok = 0;
            for (k = 0; k < cnt; k++) { if (np[k] < 3 || np[k] > 16) allok = 0; for (i = 0; i < 2 * np[k]; i++) if (xy[k][i] > 100) allok = 0; }
            if (sh == CLS_FLAG) anyflag = 1;
        }
        OK(allok, "types 0..53 x traffic side x angle: a picture of 1..11 polygons, 3..16 points, inside the box");
        OK(anyflag, "arrive types draw the flag");
    }
    {   enum cl_navd_shape sh; int a; uint16_t xy[12][16]; unsigned np[12], cnt; int minx = 100, maxx = 0, miny = 100;
#define SHAPE(ty, ang, has, lt) (view_turn(&v, ty, ang, has, lt, "X", "1", "m", 0), cl_navd_shape(&v, &sh, &a))
#define EXT() do { minx = 100; maxx = 0; miny = 100; cnt = cl_navd_polys(sh, a, v.left_traffic, xy, np, 12); \
        for (k = 0; k < cnt; k++) for (i = 0; i < np[k]; i++) { int x = xy[k][2 * i], y = xy[k][2 * i + 1]; if (x < minx) minx = x; if (x > maxx) maxx = x; if (y < miny) miny = y; } } while (0)
        SHAPE(1, 0, 0, 0); OK(sh == CLS_ARROW && a == -90, "type 1 = left arrow"); EXT(); OK(minx <= 12 && maxx <= 60, "left arrow points left");
        SHAPE(2, 0, 0, 0); OK(sh == CLS_ARROW && a == 90, "type 2 = right arrow"); EXT(); OK(maxx >= 88 && minx >= 40, "right arrow points right");
        SHAPE(3, 0, 0, 0); OK(sh == CLS_ARROW && a == 0, "type 3 = straight"); EXT(); OK(miny <= 22 && minx >= 30 && maxx <= 70, "straight arrow points up");
        SHAPE(47, 0, 0, 0); OK(sh == CLS_ARROW && a == -135, "sharp left");
        SHAPE(50, 0, 0, 0); OK(sh == CLS_ARROW && a == 45, "slight right");
        SHAPE(4, 0, 0, 1); OK(sh == CLS_UTURN && a == 180, "U-turn, left-hand traffic: turns right");
        SHAPE(4, 0, 0, 0); OK(sh == CLS_UTURN && a == -180, "U-turn, right-hand traffic: turns left"); EXT(); OK(minx < 40 && maxx > 55, "U-turn has both legs");
        SHAPE(13, 0, 0, 0); OK(sh == CLS_KEEP && a == -30, "keep left");
        SHAPE(14, 0, 0, 0); OK(sh == CLS_KEEP && a == 30, "keep right");
        SHAPE(29, 0, 0, 1); OK(sh == CLS_ROUNDABOUT && a == 0, "roundabout exit 2, no angle: straight across");
        SHAPE(28, 0, 0, 1); OK(sh == CLS_ROUNDABOUT && a == -90, "roundabout exit 1, UK: left");
        SHAPE(30, 0, 0, 0); OK(sh == CLS_ROUNDABOUT && a == -90, "roundabout exit 3, right-hand traffic: left");
        SHAPE(31, 135, 1, 1); OK(sh == CLS_ROUNDABOUT && a == 135, "roundabout with the phone's exit angle uses it"); EXT(); OK(cnt == 11, "roundabout = 8 ring parts + way in + exit + head");
        SHAPE(19, 0, 0, 1); OK(sh == CLS_ROUNDABOUT && a == 160, "U-turn at a roundabout never on top of the way in");
        SHAPE(12, 0, 0, 0); OK(sh == CLS_FLAG, "arrive = flag");
        view_cam(&v, CLN_CAMERA, 30, "300", 0); cl_navd_shape(&v, &sh, &a); OK(sh == CLS_CAMERA, "camera picture");
        view_cam(&v, CLN_ZONE, 0, "300", 0); cl_navd_shape(&v, &sh, &a); OK(sh == CLS_ZONE, "zone picture");
    }

    OK(cl_nav_metres("450", "m") == 450 && cl_nav_metres("1.2", "km") == 1200 && cl_nav_metres("0.3", "mi") == 483 && cl_nav_metres("500", "yd") == 457
       && cl_nav_metres("12", "km") == 12000, "distances to metres, integer only (no atof on the head unit)");

    /* 2. drawing on a 6WA cluster */
    cl_hud_init(&S, cl_profile_find("6wa"), cap_send, cap_log, NULL); cl_navd_init(&N, &S);
    cl_hud_terminal(&S, 1, 1000);
    view_turn(&v, 2, 90, 1, 1, "Station Road", "450", "m", 0);
    r = cl_navd_tick(&N, &v, 2000);
    OK(r == 1 && nc == 0, "first 5 s after the terminal comes up: watch only (but the layer owns it: no show sign)");
    t0 = nc; r = cl_navd_tick(&N, &v, 6500); answer(&S, t0, 6500);
    OK(r == 1 && has_text(t0, 2, "Station Road") && has_text(t0, 3, "450") && has_text(t0, 4, "m"), "texts on handles 2/3/4");
    {   unsigned t1 = nc; OK(nc - t0 <= CL_MAX_CALLS_STEP, "first step within the per-step call limit");
        cl_navd_tick(&N, &v, 6550); answer(&S, t1, 6550);   /* a big BMW-style picture may follow on the next tick */
        OK(nc - t1 <= CL_MAX_CALLS_STEP, "picture step within the per-step call limit"); }
    if (verbose) printf("polys %u switch %u\n", count(CL_POLY, t0), count(CL_SWITCH_VIS, t0));
    OK(count(CL_POLY, t0) >= 1 && count(CL_SWITCH_VIS, t0) == 1, "arrow polygons + picture shown");
    {   int inbox = 1; for (i = t0; i < nc; i++) if (C[i].fkt == CL_POLY) { OK(h0(i) == 5, "polygons on picture 5"); for (k = 0; k < C[i].p[5]; k++) {
            int x = C[i].p[6 + 4 * k] << 8 | C[i].p[7 + 4 * k], y = C[i].p[8 + 4 * k] << 8 | C[i].p[9 + 4 * k]; if (x < 70 || x > 170 || y < 20 || y > 120) inbox = 0; } }
        OK(inbox, "every point inside the 6WA picture box (70,20)-(170,120)"); }
    t0 = nc; cl_navd_tick(&N, &v, 6700); OK(nc == t0, "same view: nothing sent");
    strcpy(v.dist, "400"); t0 = nc; cl_navd_tick(&N, &v, 6900); answer(&S, t0, 6900);
    OK(nc - t0 == 1 && has_text(t0, 3, "400"), "distance change: one text call");
    view_turn(&v, 1, -90, 1, 1, "High Street", "300", "m", 0); t0 = nc; cl_navd_tick(&N, &v, 7000);
    OK(has_text(t0, 2, "High Street") && count(CL_POLY, t0) == 0, "new turn within 600 ms: texts now, picture waits");
    t0 = nc; cl_navd_tick(&N, &v, 7600); answer(&S, t0, 7600); OK(count(CL_POLY, t0) >= 3, "picture redrawn after 600 ms");
    v.blink = 1; t0 = nc;
    for (t = 7700; t <= 10000; t += 100) { unsigned a = nc; cl_navd_tick(&N, &v, t); answer(&S, a, t); }
    OK(count(CL_SWITCH_VIS, t0) == 2 || count(CL_SWITCH_VIS, t0) == 3, "execute: blink by buffer swap every 800 ms");
    OK(count(CL_TEXT, t0) == 0 && count(CL_POLY, t0) == 0, "blink sends swaps only");
    v.blink = 0; t0 = nc; cl_navd_tick(&N, &v, 10100); answer(&S, t0, 10100);

    /* 3. view empty (CLR / link lost) = cleared */
    t0 = nc; r = cl_navd_tick(&N, &none, 10200); answer(&S, t0, 10200);
    OK(r == 0 && count(CL_REMOVE_ALL, t0) == 2 && has_text(t0, 2, "") && !N.shown, "nothing to show: cleared, the sign may draw again");
    t0 = nc; cl_navd_tick(&N, &none, 10400); OK(nc == t0, "cleared once only");

    /* 4. another client draws (BMW nav / CarPlay Advanced): our turns stay off, never cleared over it */
    view_turn(&v, 2, 90, 1, 1, "Station Road", "450", "m", 0);
    t0 = nc; cl_navd_tick(&N, &v, 11000); answer(&S, t0, 11000); OK(N.shown, "turn drawn again");
    foreign(&S, 11500);
    t0 = nc; for (t = 11600; t < 16400; t += 200) { r = cl_navd_tick(&N, &v, t); } OK(nc == t0 && r == 1 && !N.shown, "another client drew: our turn layer silent for 5 s");
    t0 = nc; cl_navd_tick(&N, &none, 14000); OK(nc == t0, "route ends while the other client draws: no clear over it");
    t0 = nc; cl_navd_tick(&N, &v, 16600); answer(&S, t0, 16600); OK(has_text(t0, 2, "Station Road"), "5 s after its last call: ours again");

    /* 5. camera warning over CarPlay Advanced (steps aside while we draw): covers max 5 s once, then clears and leaves the turns to it */
    foreign(&S, 20000); cl_navd_tick(&N, &v, 20100);
    view_cam(&v, CLN_CAMERA, 30, "380", 0);
    t0 = nc; r = cl_navd_tick(&N, &v, 20300); answer(&S, t0, 20300);
    OK(r == 1 && N.covering && has_text(t0, 2, "SPEED CAMERA 30") && has_text(t0, 3, "380") && count(CL_POLY, t0) == 3 && count(CL_FILL, t0) == 1, "camera covers the other client's arrow (the white roadside camera alone - housing, lens glass, post; the limit in the text)");
    view_cam(&v, CLN_CAMERA, 30, "150", 1);
    for (t = 20400; t <= 25300; t += 100) { unsigned a = nc; cl_navd_tick(&N, &v, t); answer(&S, a, t); }
    OK(count(CL_SWITCH_VIS, t0) >= 4, "within 200 m the camera blinks");
    OK(!N.covering && N.covers == 1, "cover ended after 5 s");
    {   unsigned last = nc; int cleared = 0; for (i = t0; i < nc; i++) if (C[i].fkt == CL_REMOVE_ALL && h0(i) == 6) cleared = 1;
        OK(cleared && !N.shown, "after the cover: cleared (the other client redraws after 4 s quiet)");
        foreign(&S, 29400);   /* CarPlay Advanced comes back */
        for (t = 25400; t < 40000; t += 200) { cl_navd_tick(&N, &v, t); if (t == 29400) foreign(&S, t); if (t == 33000) foreign(&S, t); }
        OK(nc == last, "the same camera never covers again (no loop), nothing of ours while the other client draws"); }

    /* 6. BMW nav does not step aside: our cover stops at once */
    view_turn(&v, 2, 90, 1, 1, "A", "1", "km", 0);
    for (t = 40000; t < 60000; t += 200) { cl_navd_tick(&N, &v, t); }   /* 15 s after-cover window passes, camera episode ends */
    foreign(&S, 60000);
    view_cam(&v, CLN_CAMERA, 50, "450", 0);
    t0 = nc; cl_navd_tick(&N, &v, 60100); answer(&S, t0, 60100);
    OK(N.covering && nc > t0, "next camera: covers again");
    for (t = 60200; t <= 61600; t += 100) { unsigned a = nc; if (t % 300 == 0) foreign(&S, t); cl_navd_tick(&N, &v, t); answer(&S, a, t); }
    OK(!N.covering && N.refusals == 1 && !N.shown, "the other client kept drawing: it wins at once");
    {   unsigned a = nc, cl = 0; for (i = a; i < nc; i++) cl++; (void)cl;
        for (t = 61700; t < 64000; t += 100) { if (t % 300 == 0) foreign(&S, t); cl_navd_tick(&N, &v, t); }
        OK(nc == a, "nothing more of ours over BMW nav"); }

    /* 7. the next camera: a jump up in distance = a new episode */
    view_cam(&v, CLN_CAMERA, 50, "200", 0); cl_navd_tick(&N, &v, 64100);
    view_cam(&v, CLN_CAMERA, 50, "900", 0); cl_navd_tick(&N, &v, 64200);
    OK(N.cover_done == 0, "distance jumps up 700 m: the next camera may cover once");

    /* 8. (HUD2) reports ahead + convoy talking: our own pictures, the texts, never over another client */
    {   static const int al[5] = { CLA_POLICE, CLA_HAZARD, CLA_CRASH, CLA_CLOSURE, CLA_TRAFFIC };
        static const enum cl_navd_shape want[5] = { CLS_POLICE, CLS_HAZARD, CLS_CRASH, CLS_CLOSURE, CLS_TRAFFIC };
        enum cl_navd_shape sh; int a, allok = 1, distinct = 1; uint16_t xy[12][16]; unsigned np[12], cnt, j;
        for (j = 0; j < 6; j++) {
            memset(&v, 0, sizeof v);
            if (j < 5) { v.kind = CLN_ALERT; v.alert = al[j]; } else v.kind = CLN_TALK;
            cl_navd_shape(&v, &sh, &a);
            if (sh != (j < 5 ? want[j] : CLS_SPEAKER) || a) distinct = 0;
            cnt = cl_navd_polys(sh, a, 0, xy, np, 12);
            if (cnt < 1 || cnt > 11) allok = 0;
            for (k = 0; k < cnt; k++) { if (np[k] < 3 || np[k] > 8) allok = 0; for (i = 0; i < 2 * np[k]; i++) if (xy[k][i] > 100) allok = 0; }
        }
        OK(distinct, "police / hazard / crash / closure / traffic / talking: each its own picture");
        OK(allok, "report + speaker pictures: 1..11 polygons of 3..8 points inside the box");
        memset(&v, 0, sizeof v); v.kind = CLN_ALERT; v.alert = 99; cl_navd_shape(&v, &sh, &a); OK(sh == CLS_HAZARD, "unknown report kind = the hazard picture");
    }
    cl_hud_init(&S, cl_profile_find("6wa"), cap_send, cap_log, NULL); cl_navd_init(&N, &S);
    cl_hud_terminal(&S, 1, 100000);
    memset(&v, 0, sizeof v); v.kind = CLN_ALERT; v.alert = CLA_POLICE; strcpy(v.street, "POLICE AHEAD"); strcpy(v.dist, "400"); strcpy(v.unit, "m");
    t0 = nc; r = cl_navd_tick(&N, &v, 106000); answer(&S, t0, 106000);
    OK(r == 1 && has_text(t0, 2, "POLICE AHEAD") && has_text(t0, 3, "400") && has_text(t0, 4, "m") && count(CL_POLY, t0) == 3 && count(CL_FILL, t0) == 3 && nc - t0 <= CL_MAX_CALLS_STEP,
       "police ahead: texts on 2/3/4 + the police car picture (white car + blue and red light bar), within the call limit");
    strcpy(v.unit, "yd"); strcpy(v.dist, "150"); v.blink = 1; t0 = nc;
    for (t = 106100; t <= 108000; t += 100) { unsigned b0 = nc; cl_navd_tick(&N, &v, t); answer(&S, b0, t); }
    OK(has_text(t0, 3, "150") && has_text(t0, 4, "yd") && count(CL_SWITCH_VIS, t0) >= 2, "report in yards, blinks within 200 m");
    memset(&v, 0, sizeof v); v.kind = CLN_TALK; strcpy(v.street, "Sam talking");
    t0 = nc; for (t = 108100; t <= 109000; t += 100) { unsigned b0 = nc; cl_navd_tick(&N, &v, t); answer(&S, b0, t); }
    OK(has_text(t0, 2, "Sam talking") && has_text(t0, 3, "") && count(CL_POLY, t0) == 3 && count(CL_SWITCH_VIS, t0) == 1, "talking: '<name> talking', no distance, the speaker picture, no blink");
    foreign(&S, 109500);
    t0 = nc; for (t = 109600; t < 112000; t += 200) cl_navd_tick(&N, &v, t);
    OK(nc == t0 && !N.shown && !N.covering, "another client draws: talking stays off, never covers it");
    memset(&v, 0, sizeof v); v.kind = CLN_ALERT; v.alert = CLA_CRASH; strcpy(v.street, "CRASH AHEAD"); strcpy(v.dist, "1.2"); strcpy(v.unit, "km");
    t0 = nc; for (t = 112000; t < 114000; t += 200) cl_navd_tick(&N, &v, t);
    OK(nc == t0 && !N.covering, "a report never covers another client (only cameras may, once)");

    OK(bad_shape == 0, "every call matched the payload whitelist");

    /* 9. colour pictures: every Test Ahead HUD view, every speed limit 5..250 + camera kinds: polygons of 3..96 points inside
       the 0..100 square, <= CL_NAVD_PMAX, every call within the per-step limit; 'colour off' = one palette index only */
    {   static uint16_t xy[CL_NAVD_PMAX][2 * CL_NAVD_PTS]; unsigned np[CL_NAVD_PMAX], cnt, j, q, ok = 1, maxp = 0, steps_ok = 1, white_ok = 1;
        uint8_t col[CL_NAVD_PMAX]; enum cl_navd_shape sh; int a, lim;
        for (lim = 5; lim <= 250; lim += 5) for (q = 0; q < 4; q++) {
            memset(&v, 0, sizeof v); v.kind = q == 3 ? CLN_LIMIT : CLN_CAMERA; v.cam = q < 3 ? (int)q : 0; v.limit = lim;
            cl_navd_shape(&v, &sh, &a); cnt = cl_navd_pic(&v, sh, a, xy, np, col, CL_NAVD_PMAX);
            if (cnt < 1 || cnt > CL_NAVD_PMAX) ok = 0;
            for (k = 0; k < cnt; k++) { if (np[k] < 3 || np[k] > 96) ok = 0; if (np[k] > maxp) maxp = np[k]; for (i = 0; i < 2 * np[k]; i++) if (xy[k][i] > 1000) ok = 0; }
        }
        OK(ok, "limit signs 5..250 (alone, fixed / red-light / average camera): 3..96 points, inside the box");
        if (verbose) printf("  most points in one polygon: %u\n", maxp);
        for (q = 0; q < 2; q++) {
            cl_demo_step const *d; struct cl_nav_state ns; struct cl_nav_view w; unsigned long long tt = 300000 + q * 400000;
            cl_hud_init(&S, cl_profile_find("6wa"), cap_send, cap_log, NULL); cl_navd_init(&N, &S); cl_nav_init(&ns);
            if (q) { for (j = 0; j < CL_NAVD_ROLES; j++) N.pal[j] = N.pal[CL_NAVD_WHITE]; }
            cl_hud_terminal(&S, 1, tt - 10000); N.demo = 1;   /* as the daemon while the test runs (every view shown) */
            for (j = 0; (d = cl_demo_step_at(j)); j++) {
                unsigned b0, z;
                cl_nav_line(&ns, "BLA1 HUD CLR all", (unsigned)tt); cl_navd_textonly(&N, d->textonly, tt);
                if (N.classic != d->classic) { N.classic = d->classic; N.pic_drawn = 0; }
                if (N.swatch != d->swatch) { N.swatch = d->swatch; N.pic_drawn = 0; }
        if (N.cal != d->cal) { N.cal = d->cal; N.pic_drawn = 0; }
                if (d->amber) N.text_amber = 1;
                for (z = 0; z < 3 && d->lines[z]; z++) if (cl_nav_line(&ns, d->lines[z], (unsigned)tt)) steps_ok = 0;
                for (z = 0; z < 4; z++) { cl_nav_view(&ns, (unsigned)tt, &w); b0 = nc; cl_navd_tick(&N, &w, tt); answer(&S, b0, tt);
                    if (nc - b0 > CL_MAX_CALLS_STEP) steps_ok = 0;
                    if (q && !d->swatch) for (i = b0; i < nc; i++) if (C[i].fkt == CL_FILL && C[i].p[2] != 4) white_ok = 0;
                    tt += 700; }
                if (!d->textonly && !N.pic_drawn) steps_ok = 0;
                tt += 3000;
            }
        }
        OK(steps_ok && !bad_shape, "every Test Ahead HUD view: lines taken, picture drawn, <= 24 calls a step, every call whitelisted");
        OK(white_ok, "colour off: every fill is palette 4 (white)");
    }
    /* 10. where the pictures go. q 0: no ImageGetSize answer = the old SAFE region (70,20)-(110,65), shows on both; q 1: 'picbox
       Cluster' without an answer = the old big box (x <= 155); q 2: the car answers 120 x 72 (HUD on, real car logs = the
       whole image, left-aligned (3,3)-(69,69); q 3: 176 x 126 (HUD off) = centred (29,4)-(147,122); q 4: forced HUD without an
       answer = q 2. Every normal view inside, and the pictures use the height. The measured F80 palette is the default. */
    {   static const uint8_t want_pal[CL_NAVD_ROLES] = { 4, 3, 8, 5, 4 }; unsigned q, j; int sw_ok = 1;
        static const int bx0[5] = { 70, 70, 0, 21, 0 }, by0[5] = { 20, 20, 0, 4, 0 }, bx1[5] = { 110, 155, 119, 155, 119 }, by1[5] = { 65, 105, 71, 122, 71 };
        int left_ok = 1, tall_ok = 1;
        for (q = 0; q < 5; q++) {
            cl_demo_step const *d; struct cl_nav_state ns; struct cl_nav_view w; unsigned long long tt = 1200000 + q * 400000; int in_ok = 1;
            unsigned hx = 0, hy = 0;
            cl_hud_init(&S, cl_profile_find("6wa"), cap_send, cap_log, NULL); cl_navd_init(&N, &S); cl_nav_init(&ns);
            if (!q) OK(!memcmp(N.pal, want_pal, sizeof want_pal), "default palette = the F80 measured one (white 4, grey 3, amber 8, red 5, blue 4)");
            if (q == 1) N.picmode = CL_NAVD_PIC_FULL;
            if (q == 4) S.picsize = CL_PIC_HUD;
            cl_hud_terminal(&S, 1, tt - 10000);
            if (q == 2 || q == 3) {   /* the fake cluster answers our ImageGetSize on picture 5 */
                uint8_t a[6] = { 0, 5, 0, 0, 0, 0 }; unsigned b0 = nc; int W = q == 2 ? 120 : 176, H = q == 2 ? 72 : 126;
                cl_hud_ask_size(&S, tt - 8000);
                OK(nc == b0 + 1 && C[b0].fkt == CL_IMG_SIZE && h0(b0) == 5 && C[b0].n == 2, "ImageGetSize on picture 5 when the terminal is up");
                a[2] = (uint8_t)(W >> 8); a[3] = (uint8_t)W; a[4] = 0; a[5] = (uint8_t)H;
                cl_hud_report(&S, CL_IMG_SIZE, CL_OP_START_RESULT_ACK, a, 2, tt - 8000);
                cl_hud_report(&S, CL_IMG_SIZE, CL_OP_RESULT_ACK, a, 6, tt - 8000);
                OK(S.img_w == W && S.img_h == H && S.img_changed && !S.foreign_seen, "the size answer is kept (never taken for another client's drawing)");
                b0 = nc; cl_hud_ask_size(&S, tt - 8000 + 1000); OK(nc == b0, "asked at most every 3 s");
                cl_hud_ask_size(&S, tt - 8000 + CL_IMG_ASK_MS); OK(nc == b0 + 1, "asked again after 3 s");
            }
            for (j = 0; (d = cl_demo_step_at(j)); j++) {
                unsigned b0, z, mnx = 999, mny = 999, mxx = 0, mxy = 0;
                cl_nav_line(&ns, "BLA1 HUD CLR all", (unsigned)tt); cl_navd_textonly(&N, d->textonly, tt);
                if (N.classic != d->classic) { N.classic = d->classic; N.pic_drawn = 0; }
                if (N.swatch != d->swatch) { N.swatch = d->swatch; N.pic_drawn = 0; }
                if (N.cal != d->cal) { N.cal = d->cal; N.pic_drawn = 0; }
                for (z = 0; z < 3 && d->lines[z]; z++) cl_nav_line(&ns, d->lines[z], (unsigned)tt);
                b0 = nc;
                for (z = 0; z < 4; z++) { unsigned b1; cl_nav_view(&ns, (unsigned)tt, &w); b1 = nc; cl_navd_tick(&N, &w, tt); answer(&S, b1, tt); tt += 700; }
                for (i = b0; i < nc; i++) if (C[i].fkt == CL_POLY) for (k = 0; k < C[i].p[5]; k++) {
                    unsigned x = (unsigned)(C[i].p[6 + 4 * k] << 8 | C[i].p[7 + 4 * k]), y = (unsigned)(C[i].p[8 + 4 * k] << 8 | C[i].p[9 + 4 * k]);
                    mnx = x < mnx ? x : mnx; mxx = x > mxx ? x : mxx; mny = y < mny ? y : mny; mxy = y > mxy ? y : mxy; }
                if (mxx == 0) { tt += 3000; continue; }
                if (d->swatch) { if (!q && mxx > 70 + 84) sw_ok = 0; tt += 3000; continue; }
                hx = mxx > hx ? mxx : hx; hy = mxy > hy ? mxy : hy;
                if ((q == 2 || q == 4) && mnx != 42 && mnx != 0) left_ok = 0;   /* on the HUD every picture starts at the left (x 42, CL_HUD_LEFT: clear of the HUD's text field) */
                {   /* arrows fill the height (or the width); alerts / signs a calmer cl_navd_alert_pct of that */
                    enum cl_navd_shape wsh; int wa, pct, hh = (int)(mxy - mny), ww = (int)(mxx - mnx), th = q == 3 ? 100 : 60, tw = q == 3 ? 125 : 57, full = q == 3 ? 117 : 71;   /* HUD visible width 102 - 42 = 60 */
                    cl_navd_shape(&w, &wsh, &wa); pct = d->classic || q != 3 ? 100 : cl_navd_alert_pct(wsh);   /* HUD alerts full size */
                    if (q >= 2 && pct < 100) { int fw = q == 3 ? 134 : 60; th = full * pct / 100 - 3; tw = fw * pct / 100 - 3;
                        if (hh > full * pct / 100 + 2 || ww > fw * pct / 100 + 2) { tall_ok = 0; if (verbose) printf("  too big q%u %s: %d tall\n", q, d->what, hh); } }
                    if (q >= 2 && hh < th && ww < tw) { tall_ok = 0; if (verbose) printf("  small q%u %s: %u,%u-%u,%u\n", q, d->what, mnx, mny, mxx, mxy); } }
                if ((int)mnx < bx0[q] || (int)mny < by0[q] || (int)mxx > bx1[q] || (int)mxy > by1[q]) { in_ok = 0; if (verbose) printf("  q%u %s: %u,%u-%u,%u\n", q, d->what, mnx, mny, mxx, mxy); }
                tt += 3000;
            }
            {   static const char *const what[5] = { "no size answer: the old SAFE region (70,20)-(110,65)", "picbox Cluster, no answer: x <= 155",
                    "HUD 120 x 72 reported: inside the image (0,0)-(119,71)", "cluster 176 x 126 reported: inside (21,4)-(155,122)", "picbox HUD (forced): inside (0,0)-(119,71)" };
                OK(in_ok, what[q]);
                if (q != 1 && q < 2) OK((int)hx >= bx1[q] - 4 && (int)hy >= by1[q] - 2, "the pictures use the whole region (reach its right and bottom edges)");
                if (verbose) printf("  q%u reach %u,%u\n", q, hx, hy); }
        }
        OK(sw_ok, "colour check squares inside x <= 84 units");
        OK(left_ok, "HUD: every picture starts at the left (x 42, clear of the text field)");
        OK(tall_ok, "size known: arrows fill the height (or the width): HUD 60+ tall or 110+ wide, cluster 100+ tall or 125+ wide; alerts / signs at their calmer % ()");
    }
    /* 11. the size changing (HUD toggled): the terminal goes = the size is forgotten; the new answer = img_changed */
    {   uint8_t a[6] = { 0, 5, 0, 120, 0, 72 }; unsigned long long tt = 4000000;
        cl_hud_init(&S, cl_profile_find("6wa"), cap_send, cap_log, NULL); cl_navd_init(&N, &S);
        cl_hud_terminal(&S, 1, tt); cl_hud_ask_size(&S, tt + 1000); cl_hud_report(&S, CL_IMG_SIZE, CL_OP_RESULT_ACK, a, 6, tt + 1000);
        S.img_changed = 0; cl_hud_terminal(&S, 0, tt + 2000);
        OK(!S.img_w && S.img_changed, "terminal gone (HUD toggled): the size is forgotten");
        S.img_changed = 0; cl_hud_terminal(&S, 1, tt + 3000); cl_hud_ask_size(&S, tt + 3500); OK(!S.img_w, "not asked in the first second");
        { unsigned b0 = nc; cl_hud_ask_size(&S, tt + 4000); OK(nc == b0 + 1, "asked 1 s after it is back"); }
        a[3] = 176; a[5] = 126; cl_hud_report(&S, CL_IMG_SIZE, CL_OP_RESULT_ACK, a, 6, tt + 4000);
        OK(S.img_w == 176 && S.img_h == 126 && S.img_changed, "the new size (cluster) taken");
    }
    /* 12. () cluster idle + speeding: on the cluster the plain limit sign is cleared (BMW's bottom line back), on the HUD it stays;
       speeding blinks with the speed on both */
    {   int pass; for (pass = 0; pass < 2; pass++) {   /* 0 = cluster (176 x 126), 1 = HUD (120 x 72) */
        uint8_t a[6] = { 0, 5, 0, 176, 0, 126 }; unsigned long long tt = 5000000; struct cl_nav_state ns; struct cl_nav_view lv; unsigned b0, sw;
        if (pass) { a[3] = 120; a[5] = 72; }
        cl_hud_init(&S, cl_profile_find("6wa"), cap_send, cap_log, NULL); cl_navd_init(&N, &S);
        cl_hud_terminal(&S, 1, tt); cl_hud_ask_size(&S, tt + 1000); cl_hud_report(&S, CL_IMG_SIZE, CL_OP_RESULT_ACK, a, 6, tt + 1000);
        OK(cl_navd_on_cluster(&N) == !pass, "picture size tells cluster from HUD");
        cl_nav_init(&ns); cl_nav_line(&ns, "BLA1 HUD LIM 30 mph", (unsigned)(tt + 6000)); cl_nav_view(&ns, (unsigned)(tt + 6000), &lv);
        b0 = nc; r = cl_navd_tick(&N, &lv, tt + 6000); answer(&S, b0, tt + 6000);
        if (!pass) { OK(r == 0 && !N.shown && nc == b0, "cluster idle: no limit sign on its own (BMW's line stays)"); }
        else { OK(r == 1 && N.shown, "HUD idle: the limit sign stays up"); }
        cl_nav_line(&ns, "BLA1 HUD LIM 30 mph s=38", (unsigned)(tt + 7000)); cl_nav_view(&ns, (unsigned)(tt + 7000), &lv);
        b0 = nc; r = cl_navd_tick(&N, &lv, tt + 7000); answer(&S, b0, tt + 7000);
        OK(r == 1 && N.shown && has_text(b0, 3, "38 mph"), pass ? "HUD speeding: '38 mph' in the distance text" : "cluster speeding: the sign + '38 mph' come up");
        sw = nc; for (k = 0; k < 4; k++) { unsigned long long q = tt + 7000 + 900 * (k + 1); b0 = nc; cl_nav_line(&ns, "BLA1 HUD LIM 30 mph s=38", (unsigned)q); cl_nav_view(&ns, (unsigned)q, &lv); cl_navd_tick(&N, &lv, q); answer(&S, b0, q); }
        OK(count(CL_SWITCH_VIS, sw) >= 3, "speeding blinks (picture buffers swapped every CL_BLINK_MS)");
        {   unsigned long long q = tt + 7000 + 900 * 4 + CL_NAV_OVER_HOLD_MS + 100; b0 = nc;
            cl_nav_line(&ns, "BLA1 HUD LIM 30 mph", (unsigned)q); cl_nav_view(&ns, (unsigned)q, &lv); r = cl_navd_tick(&N, &lv, q); answer(&S, b0, q);
            if (!pass) OK(r == 0 && !N.shown && has_text(b0, 3, ""), "cluster back under: our frame cleared (BMW's line back)");
            else OK(r == 1 && N.shown && has_text(b0, 3, "") && N.blink_on, "HUD back under: the plain sign, not blinking"); }
        if (!pass) {
            N.lim_cluster = CL_NAVD_LIMCL_ALWAYS; memset(&lv, 0, sizeof lv); lv.kind = CLN_LIMIT; lv.limit = 30;
            OK(!cl_navd_hidden(&N, &lv), "'speedlimit cluster always': the sign on its own on the cluster too");
            N.lim_cluster = CL_NAVD_LIMCL_OFF; lv.speeding = 1; OK(cl_navd_hidden(&N, &lv), "'speedlimit cluster off': not even speeding");
            N.lim_cluster = CL_NAVD_LIMCL_SPEEDING; lv.speeding = 0; N.demo = 1; OK(!cl_navd_hidden(&N, &lv), "Test Ahead HUD shows every view");
            N.demo = 0; view_turn(&lv, 2, 90, 1, 1, "Kings Road", "200", "m", 0); OK(!cl_navd_hidden(&N, &lv), "turns always shown on the cluster");
            S.img_w = S.img_h = 0; lv.kind = CLN_LIMIT; OK(cl_navd_on_cluster(&N) && cl_navd_hidden(&N, &lv), "no size answer yet: the cluster rule (never BMW's line hidden)");
            S.picsize = CL_PIC_HUD; OK(!cl_navd_hidden(&N, &lv), "'picbox HUD': the sign stays");
        }
    } }
    printf("nav layer: %s (%d checks, %u calls)\n", fails ? "FAILED" : "OK", checks, nc);
    return fails ? 1 : 0;
}
