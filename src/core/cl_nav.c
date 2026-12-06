/* cl_nav.c - see cl_nav.h. Part of ahead-hud, MIT licence. */
#include "cl_nav.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

static void cpy(char *d, unsigned cap, const char *s, unsigned n) {
    unsigned i, k = 0;
    for (i = 0; i < n && s[i] && k + 1 < cap; i++)
        if ((unsigned char)s[i] >= 0x20 && (unsigned char)s[i] < 0x7f) d[k++] = s[i];   /* plain ASCII only: the cluster font */
    while (k && d[k - 1] == ' ') k--;
    d[k] = 0;
}
/* next space-separated word: start in *w, length returned, *p moved past it */
static unsigned word(const char **p, const char **w) {
    const char *q = *p; unsigned n = 0;
    while (*q == ' ') q++;
    *w = q;
    while (q[n] && q[n] != ' ' && q[n] != '\r' && q[n] != '\n') n++;
    *p = q + n;
    return n;
}
static int is(const char *w, unsigned n, const char *lit) { return strlen(lit) == n && !memcmp(w, lit, n); }
static int num(const char *w, unsigned n, int lo, int hi, int *out) {
    char b[8]; unsigned i = 0; long v; char *e;
    if (!n || n >= sizeof b) return -1;
    memcpy(b, w, n); b[n] = 0;
    if (b[0] == '-' || b[0] == '+') i = 1;
    if (!b[i]) return -1;
    for (; b[i]; i++) if (b[i] < '0' || b[i] > '9') return -1;
    v = strtol(b, &e, 10);
    if (v < lo || v > hi) return -1;
    *out = (int)v;
    return 0;
}
static int distw(const char *w, unsigned n) {   /* "450" / "1.2": digits with at most one dot, <= 6 chars */
    unsigned i, dots = 0;
    if (!n || n > 6) return -1;
    for (i = 0; i < n; i++) { if (w[i] == '.') { if (++dots > 1 || !i) return -1; } else if (w[i] < '0' || w[i] > '9') return -1; }
    return 0;
}
static int unitw(const char *w, unsigned n) { return is(w, n, "m") || is(w, n, "km") || is(w, n, "yd") || is(w, n, "mi") ? 0 : -1; }
/* metres from "450" / "1.2" + unit; integer only (no atof / soft-float on the head unit; */
unsigned cl_nav_metres(const char *d, const char *u) {
    unsigned long w = 0, f = 0; int frac = 0;
    for (; *d; d++) {
        if (*d == '.') { if (frac) break; frac = 1; continue; }
        if (*d < '0' || *d > '9') break;
        if (!frac) { if (w < 100000ul) w = w * 10 + (unsigned long)(*d - '0'); } else if (frac == 1) { f = (unsigned long)(*d - '0'); frac = 2; }
    }
    w = w * 10 + f;   /* tenths of the unit */
    if (!strcmp(u, "km")) return (unsigned)(w * 100);
    if (!strcmp(u, "mi")) return (unsigned)((w * 1609 + 5) / 10);
    if (!strcmp(u, "yd")) return (unsigned)((w * 914 + 5000) / 10000);
    return (unsigned)((w + 5) / 10);
}

void cl_nav_init(struct cl_nav_state *s) { memset(s, 0, sizeof *s); }

int cl_nav_line(struct cl_nav_state *s, const char *line, unsigned now) {
    const char *p = line, *w; unsigned n;
    if (!line) return -1;
    n = word(&p, &w); if (!is(w, n, "BLA1")) goto bad;
    n = word(&p, &w); if (!is(w, n, "HUD")) goto bad;
    n = word(&p, &w);
    if (is(w, n, "NAV")) {
        int type, ang = 0, has = 0; const char *ws, *wd, *wu; unsigned ns, nd, nu; char side, st;
        n = word(&p, &w); if (num(w, n, 0, 53, &type)) goto bad;
        n = word(&p, &w); if (is(w, n, "-")) has = 0; else if (!num(w, n, -180, 180, &ang)) has = 1; else goto bad;
        n = word(&p, &w); if (n != 1 || (w[0] != 'L' && w[0] != 'R')) goto bad; side = w[0];
        ns = word(&p, &ws); if (ns != 1 || !strchr("cipx", ws[0])) goto bad; st = ws[0];
        nd = word(&p, &wd); if (distw(wd, nd)) goto bad;
        nu = word(&p, &wu); if (unitw(wu, nu)) goto bad;
        {   const char *q = p, *wo; unsigned no = word(&q, &wo); int na = 0, ar[CL_NAV_ARMS]; char ln[CL_NAV_LANES + 1]; ln[0] = 0; ar[0] = ar[1] = ar[2] = ar[3] = 0;
            if (no > 2 && wo[0] == 'j' && wo[1] == '=') {   /* j=-90,90 */
                unsigned i = 2, st0;
                while (i < no) { st0 = i; while (i < no && wo[i] != ',') i++;
                    if (na >= CL_NAV_ARMS || num(wo + st0, i - st0, -180, 180, &ar[na])) goto bad;
                    na++;
                    if (i < no) { i++; if (i == no) goto bad; } }
                p = q; no = word(&q, &wo); }
            if (no > 2 && wo[0] == 'l' && wo[1] == '=') {   /* l=ssSR */
                unsigned i; if (no - 2 > CL_NAV_LANES) goto bad;
                for (i = 2; i < no; i++) { if (!strchr("SLRslr", wo[i])) goto bad; ln[i - 2] = wo[i]; }
                ln[no - 2] = 0; p = q; }
            s->narms = na; memcpy(s->arms, ar, sizeof ar); memcpy(s->lanes, ln, sizeof ln); }
        while (*p == ' ') p++;
        s->type = type; s->angle = ang; s->has_angle = has; s->left_traffic = side == 'L'; s->state = st;
        cpy(s->dist, sizeof s->dist, wd, nd); cpy(s->unit, sizeof s->unit, wu, nu);
        n = 0; while (p[n] && p[n] != '\r' && p[n] != '\n') n++;
        cpy(s->road, sizeof s->road, p, n);
        s->nav_on = 1; s->nav_ms = now;
        return 0;
    }
    if (is(w, n, "SET")) {   /* (HUD3): what each screen shows: SET c=tscrk h=tlscrk ('-' = nothing) */
        int m[2] = { -1, -1 }, k;
        for (k = 0; k < 2; k++) { unsigned i; n = word(&p, &w);
            if (n < 3 || w[1] != '=' || (w[0] != 'c' && w[0] != 'h')) goto bad;
            { int v = 0, idx = w[0] == 'h';
              if (n == 3 && w[2] == '-') v = 0;
              else for (i = 2; i < n; i++) { const char *q = strchr(CL_NAV_SHOW_LETTERS, w[i]); if (!q || !w[i]) goto bad; v |= 1 << (q - CL_NAV_SHOW_LETTERS); }
              if (m[idx] >= 0) goto bad;
              m[idx] = v; } }
        n = word(&p, &w); if (n) goto bad;
        s->show_c = m[0]; s->show_h = m[1]; s->show_set = 1;
        return 0;
    }
    if (is(w, n, "CAM")) {
        int lim; const char *wk; unsigned nk, nd, nu; const char *wd, *wu;
        nk = word(&p, &wk);
        if (!is(wk, nk, "fixed") && !is(wk, nk, "section") && !is(wk, nk, "red") && !is(wk, nk, "zone")) goto bad;
        n = word(&p, &w); if (num(w, n, 0, 250, &lim)) goto bad;
        nd = word(&p, &wd); if (distw(wd, nd)) goto bad;
        nu = word(&p, &wu); if (unitw(wu, nu)) goto bad;
        cpy(s->cam_kind, sizeof s->cam_kind, wk, nk); s->cam_limit = lim;
        cpy(s->cam_dist, sizeof s->cam_dist, wd, nd); cpy(s->cam_unit, sizeof s->cam_unit, wu, nu);
        s->cam_on = 1; s->cam_ms = now;
        return 0;
    }
    if (is(w, n, "LIM")) {
        int lim;
        n = word(&p, &w); if (num(w, n, 0, 250, &lim)) goto bad;
        n = word(&p, &w); if (!is(w, n, "kmh") && !is(w, n, "mph")) goto bad;
        {   const char *wu = w; unsigned nu = n; int sp = 0;   /* optional s=<speed> (speeding) */
            n = word(&p, &w);
            if (n > 2 && w[0] == 's' && w[1] == '=') { if (num(w + 2, n - 2, 0, 400, &sp)) goto bad; }
            /* any other token: ignored (forward compatible, as before) */
            if (lim != s->limit && sp <= lim) s->over_on = 0;   /* a new limit and under it: no held speeding against the wrong sign */
            s->limit = lim; cpy(s->lim_unit, sizeof s->lim_unit, wu, nu); s->lim_on = lim > 0; s->lim_ms = now; s->lim_speed = sp;
            if (lim > 0 && sp > lim) { s->over_on = 1; s->over_ms = now; s->over_speed = sp; } }
        return 0;
    }
    if (is(w, n, "ALR")) {   /* (HUD2) a live report ahead */
        static const char *const ak[5] = { "police", "hazard", "crash", "closure", "traffic" };
        const char *wk, *wd, *wu; unsigned nk, nd, nu; int k, kind = 0;
        nk = word(&p, &wk);
        for (k = 0; k < 5; k++) if (is(wk, nk, ak[k])) kind = k + 1;
        if (!kind) goto bad;
        nd = word(&p, &wd); if (distw(wd, nd)) goto bad;
        nu = word(&p, &wu); if (unitw(wu, nu)) goto bad;
        while (*p == ' ') p++;
        if (*p && *p != '\r' && *p != '\n') goto bad;
        s->alr_kind = kind; cpy(s->alr_dist, sizeof s->alr_dist, wd, nd); cpy(s->alr_unit, sizeof s->alr_unit, wu, nu);
        s->alr_on = 1; s->alr_ms = now;
        return 0;
    }
    if (is(w, n, "TLK")) {   /* (HUD2) a convoy member talking; the name = the rest of the line (ASCII, cut to CL_NAV_NAME) */
        char nm[CL_NAV_NAME + 1];
        while (*p == ' ') p++;
        n = 0; while (p[n] && p[n] != '\r' && p[n] != '\n') n++;
        if (!n || n > 40) goto bad;
        cpy(nm, sizeof nm, p, n);
        if (!nm[0]) goto bad;
        memcpy(s->tlk_name, nm, sizeof nm); s->tlk_on = 1; s->tlk_ms = now;
        return 0;
    }
    if (is(w, n, "CLR")) {
        n = word(&p, &w);
        if (is(w, n, "nav")) s->nav_on = 0; else if (is(w, n, "cam")) s->cam_on = 0; else if (is(w, n, "lim")) s->lim_on = 0, s->over_on = 0;
        else if (is(w, n, "alr")) s->alr_on = 0; else if (is(w, n, "tlk")) s->tlk_on = 0;
        else if (is(w, n, "all")) s->nav_on = s->cam_on = s->lim_on = s->alr_on = s->tlk_on = 0, s->over_on = 0; else goto bad;
        return 0;
    }
bad:
    s->bad++;
    return -1;
}

void cl_nav_view(struct cl_nav_state *s, unsigned now, struct cl_nav_view *v) {
    int turn, camera, zone, alr, tlk, lim, over; unsigned cm = 0;
    memset(v, 0, sizeof *v);
    if (s->nav_on && now - s->nav_ms > CL_NAV_STALE_MS) s->nav_on = 0;
    if (s->cam_on && now - s->cam_ms > CL_NAV_STALE_MS) s->cam_on = 0;
    if (s->lim_on && now - s->lim_ms > CL_NAV_STALE_MS) s->lim_on = 0;
    if (!s->lim_on) s->over_on = 0;
    if (s->alr_on && now - s->alr_ms > CL_NAV_STALE_MS) s->alr_on = 0;
    if (s->tlk_on && now - s->tlk_ms > CL_NAV_STALE_MS) s->tlk_on = 0;
    {   /* (SET: the per-screen tick boxes): what this screen may show */
        int m = !s->show_set ? CL_NAV_SHOW_ALL : s->screen_hud ? s->show_h : s->show_c;
        turn = s->nav_on && (m & CL_NAV_SHOW_T); camera = s->cam_on && (m & CL_NAV_SHOW_C);
        alr = s->alr_on && (m & CL_NAV_SHOW_R); tlk = s->tlk_on && (m & CL_NAV_SHOW_K);
        lim = s->lim_on && (m & CL_NAV_SHOW_L); over = s->lim_on && s->over_on && (m & CL_NAV_SHOW_S); }
    zone = camera && !strcmp(s->cam_kind, "zone");
    if (camera) cm = cl_nav_metres(s->cam_dist, s->cam_unit);
    /* the camera wins when it is a zone, when there is no turn, or when it is close - unless the turn is happening right now */
    if (camera && (zone || !turn || (cm <= 500 && s->state != 'x'))) {
        v->kind = zone ? CLN_ZONE : CLN_CAMERA;
        v->limit = zone ? 0 : s->cam_limit;
        v->blink = cm <= 200;
        if (zone) strcpy(v->street, "DANGER ZONE");
        else if (!strcmp(s->cam_kind, "red")) { strcpy(v->street, "RED LIGHT CAMERA"); v->cam = 1; }
        else if (!strcmp(s->cam_kind, "section")) { strcpy(v->street, "AVERAGE SPEED CHECK"); v->cam = 2; }
        else strcpy(v->street, "SPEED CAMERA");
        strcpy(v->dist, s->cam_dist); strcpy(v->unit, s->cam_unit);
        return;
    }
    /* (HUD2) a report ahead beats the turn when it comes first (nearer) and the turn is not happening right now */
    if (alr && (!turn || (s->state != 'x' && cl_nav_metres(s->alr_dist, s->alr_unit) <= cl_nav_metres(s->dist, s->unit)))) {
        static const char *const at[6] = { "", "POLICE AHEAD", "HAZARD AHEAD", "CRASH AHEAD", "ROAD CLOSED AHEAD", "TRAFFIC AHEAD" };
        v->kind = CLN_ALERT; v->alert = s->alr_kind;
        v->blink = cl_nav_metres(s->alr_dist, s->alr_unit) <= 200;
        strcpy(v->street, at[s->alr_kind >= 1 && s->alr_kind <= 5 ? s->alr_kind : 2]);
        strcpy(v->dist, s->alr_dist); strcpy(v->unit, s->alr_unit);
        return;
    }
    if (turn) {
        v->kind = CLN_TURN; v->type = s->type; v->angle = s->angle; v->has_angle = s->has_angle; v->left_traffic = s->left_traffic;
        v->blink = s->state == 'x';
        v->narms = s->narms; memcpy(v->arms, s->arms, sizeof v->arms); memcpy(v->lanes, s->lanes, sizeof v->lanes);
        cpy(v->street, sizeof v->street, s->road, sizeof s->road);   /* 22 chars: the windscreen HUD's font */
        strcpy(v->dist, s->dist); strcpy(v->unit, s->unit);
        v->limit = lim ? s->limit : 0;   /* a small limit sign beside the turn (cl_navd_pic) */
        return;
    }
    if (over && now - s->over_ms <= CL_NAV_OVER_HOLD_MS) {
        /* (speeding) the limit sign, blinking, with the car's speed big in the distance text ('38 mph'); above talking and the
           plain sign, below cameras / reports / turns (those carry their own warning). Held CL_NAV_OVER_HOLD_MS after the last over line. */
        int sp = s->lim_speed > s->limit ? s->lim_speed : s->over_speed;
        const char *u = !strcmp(s->lim_unit, "mph") ? "mph" : "km/h";
        v->kind = CLN_LIMIT; v->limit = s->limit; v->speeding = 1; v->speed = sp; v->blink = 1;
        if (snprintf(v->dist, sizeof v->dist, "%d %s", sp, u) >= (int)sizeof v->dist) snprintf(v->dist, sizeof v->dist, "%d%s", sp, u);
        return;
    }
    if (tlk) {   /* lowest of the live things: only where the plain limit sign (or nothing) would be */
        v->kind = CLN_TALK;
        snprintf(v->street, sizeof v->street, "%s talking", s->tlk_name);
        return;
    }
    if (lim) {
        /* the red-ring sign alone; the street
           texts stay empty (the number is on the sign; the NAV road is the NEXT road, not the one the limit is for, so it is not used) */
        v->kind = CLN_LIMIT; v->limit = s->limit;
    }
}
