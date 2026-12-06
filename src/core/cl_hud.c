/* cl_hud.c - the HUDTerminal call layer (cl_hud.h). Part of ahead-hud, MIT licence (see LICENSE). */
#include <stdio.h>
#include <string.h>
#include "cl_hud.h"

/* Handles per cluster family. 0 = that item is not known for the family (not drawn).
   6WA = the analogue cluster with the middle display (F20 / F30 / F80 type): frame 1, street 2, distance 3, unit 4, pictures 5/6;
   proven on a real F80 (every call answered with ResultAck and the texts shown). 6WB / F25: texts only until more is known. */
const cl_profile cl_profiles[] = {
    { "6wa", 1, 2, 3, 4, 5, 6, 70, 20, 170, 120, 1, 1 },
    { "6wb", 0x17, 0x1A, 0x1B, 0x1C, 0, 0, 0, 0, 0, 0, 0, 0 },     /* digital cluster: text only until its picture handles are seen */
    { "f25", 0, 0x0C, 0x12, 0x0F, 0, 0, 0, 0, 0, 0, 1, 0 },
    { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }
};

const cl_profile *cl_profile_find(const char *name) {
    unsigned i;
    for (i = 0; name && cl_profiles[i].name; i++) if (!strcmp(cl_profiles[i].name, name)) return &cl_profiles[i];
    return NULL;
}

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

#define LOG(...) do { char l_[200]; if (s->log) { snprintf(l_, sizeof l_, __VA_ARGS__); s->log(s->u, l_); } } while (0)

int cl_payload_ok(uint16_t fkt, const uint8_t *p, size_t n) {
    if (!p || n < 2 || be16(p) == 0) return 0;
    switch (fkt) {
    case CL_SET_VIS: return n == 3 && p[2] <= 1;
    case CL_SWITCH_VIS: return n == 4 && be16(p + 2) != 0;
    case CL_TEXT: return n >= 4 && n <= 3 + 2 * 32 + 2 && p[2] == 0;
    case CL_FILL: return n == 3;
    case CL_POLY: return n >= 6 && p[4] == 3 && p[5] >= 3 && p[5] <= 99 && n == 6 + 4u * p[5];
    case CL_REMOVE_ALL: return n == 2;
    case CL_IMG_SIZE: return n == 2;   /* read-only size query (the picture handle: HUD or cluster) */
    default: return 0;   /* nothing else is ever sent */
    }
}

static int is_draw_fkt(uint16_t f) {
    return f == CL_SET_VIS || f == CL_SWITCH_VIS || f == CL_TEXT || f == CL_FILL || f == CL_POLY || f == CL_CIRCLE ||
           f == CL_REMOVE_ALL || f == CL_CIRCLE_D || f == CL_LINE_W || f == CL_CREATE || f == CL_FRAME_ADD;
}

/* one call; 0 = sent. Refused shapes never leave (counted). */
static int call(cl_hud *s, uint16_t fkt, const uint8_t *p, size_t n, unsigned long long now) {
    if (!cl_payload_ok(fkt, p, n)) { s->refused_calls++; return -1; }
    if (!s->send || s->send(s->u, fkt, p, n) != 0) return -1;
    s->recent[s->rn].fkt = fkt; s->recent[s->rn].h = be16(p); s->recent[s->rn].t = now; s->recent[s->rn].used = 1;
    s->rn = (s->rn + 1) % 64;
    s->sent++;
    return 0;
}
static int c_h(cl_hud *s, uint16_t fkt, uint16_t h, unsigned long long now) {
    uint8_t p[2]; p[0] = (uint8_t)(h >> 8); p[1] = (uint8_t)h; return call(s, fkt, p, 2, now);
}
static int c_hb(cl_hud *s, uint16_t fkt, uint16_t h, uint8_t b, unsigned long long now) {
    uint8_t p[3]; p[0] = (uint8_t)(h >> 8); p[1] = (uint8_t)h; p[2] = b; return call(s, fkt, p, 3, now);
}
static int c_switch(cl_hud *s, uint16_t hide, uint16_t show, unsigned long long now) {
    uint8_t p[4]; p[0] = (uint8_t)(hide >> 8); p[1] = (uint8_t)hide; p[2] = (uint8_t)(show >> 8); p[3] = (uint8_t)show;
    return call(s, CL_SWITCH_VIS, p, 4, now);
}
/* TextareaSetText: handle, 00, the characters (UTF-16BE on 6WA, one byte on 6WB), terminator. Plain printable ASCII only. */
static int c_text(cl_hud *s, uint16_t h, const char *t, unsigned long long now) {
    uint8_t p[3 + 2 * 32 + 2]; size_t n = 0, i;
    if (!h) return 0;
    p[n++] = (uint8_t)(h >> 8); p[n++] = (uint8_t)h; p[n++] = 0;
    for (i = 0; t && t[i] && i < CL_TEXT_MAX; i++) {
        uint8_t c = (uint8_t)t[i]; if (c < 0x20 || c > 0x7E) c = ' ';
        if (s->prof.utf16) p[n++] = 0;
        p[n++] = c;
    }
    p[n++] = 0; if (s->prof.utf16) p[n++] = 0;
    return call(s, CL_TEXT, p, n, now);
}

void cl_hud_init(cl_hud *s, const cl_profile *p, cl_send_fn send, cl_log_fn log, void *u) {
    memset(s, 0, sizeof *s);
    s->prof = p ? *p : cl_profiles[0];
    s->send = send; s->log = log; s->u = u;
}

int cl_hud_yielding(const cl_hud *s, unsigned long long now) {
    if (s->foreign_seen && now - s->foreign_ms < CL_YIELD_MS) return 1;
    if (now - s->term_up_ms < CL_YIELD_MS) return 1;   /* just came up: watch first */
    return 0;
}

void cl_hud_terminal(cl_hud *s, int up, unsigned long long now) {
    if (up && !s->term_up) { s->term_up_ms = now; LOG("terminal 82/00 up (%s handles)", s->prof.name); }
    if (!up && s->term_up) {
        LOG("terminal 82/00 gone");
        if (s->img_w) { s->img_w = s->img_h = 0; s->img_changed = 1; }   /* HUD switched: the size is asked again when it is back */
    }
    s->term_up = up;
}

static void learn(cl_hud *s, uint16_t fkt, const uint8_t *p, size_t n) {
    unsigned i;
    if (fkt == CL_TEXT && n >= 3) {
        uint16_t h = be16(p);
        if (h == s->prof.street || h == s->prof.dist || h == s->prof.unit) return;
        for (i = 0; cl_profiles[i].name; i++)
            if (h == cl_profiles[i].street || h == cl_profiles[i].dist || h == cl_profiles[i].unit) {
                uint16_t a = s->prof.pic_a, b = s->prof.pic_b, x0 = s->prof.box_x0, y0 = s->prof.box_y0, x1 = s->prof.box_x1, y1 = s->prof.box_y1;
                int keep = s->prof_learnt && a && b && !cl_profiles[i].pic_a;   /* pictures learnt earlier stay */
                s->prof = cl_profiles[i]; s->prof_learnt = 1;
                if (keep) { s->prof.pic_a = a; s->prof.pic_b = b; s->prof.box_x0 = x0; s->prof.box_y0 = y0; s->prof.box_x1 = x1; s->prof.box_y1 = y1; }
                LOG("handles learnt from another client's text: %s", s->prof.name);
                return;
            }
    }
    if (fkt == CL_SWITCH_VIS && n == 4) {
        uint16_t a = be16(p), b = be16(p + 2), lo = a < b ? a : b, hi = a < b ? b : a;
        if (!lo || (lo == s->prof.pic_a && hi == s->prof.pic_b)) return;
        if (lo == s->prof.street || lo == s->prof.dist || lo == s->prof.unit || hi == s->prof.street || hi == s->prof.dist || hi == s->prof.unit) return;
        s->prof.pic_a = lo; s->prof.pic_b = hi; s->prof_learnt = 1;
        if (s->prof.box_x1 <= s->prof.box_x0) { s->prof.box_x0 = 10; s->prof.box_y0 = 10; s->prof.box_x1 = 70; s->prof.box_y1 = 70; }   /* small, top left: inside every known plane */
        LOG("picture buffers learnt from another client: %u/%u", (unsigned)lo, (unsigned)hi);
    }
}

void cl_hud_report(cl_hud *s, uint16_t fkt, uint8_t op, const uint8_t *p, size_t n, unsigned long long now) {
    unsigned i; uint16_t h = n >= 2 ? be16(p) : 0;
    for (i = 0; i < 64; i++)
        if (s->recent[i].used && s->recent[i].fkt == fkt && s->recent[i].h == h && now - s->recent[i].t <= CL_COPY_MS) {
            if (fkt == CL_IMG_SIZE) {   /* a refusal never stops the drawing; the picture handle's size is kept (changes logged) */
                if (op == CL_OP_RESULT_ACK && n >= 6 && h == s->prof.pic_a) {
                    uint16_t w = be16(p + 2), hh = be16(p + 4);
                    if (w >= 16 && hh >= 16 && w <= 1000 && hh <= 1000 && (w != s->img_w || hh != s->img_h)) {
                        LOG("picture image %ux%u (%s)", (unsigned)w, (unsigned)hh, hh < 100 ? "HUD" : "cluster");
                        s->img_w = w; s->img_h = hh; s->img_changed = 1;
                    }
                } else if (op != CL_OP_START_RESULT_ACK && op != CL_OP_RESULT_ACK && !s->img_refused++) {
                    char hx[2 * 24 + 1]; size_t k; for (k = 0; k < n && k < 24; k++) snprintf(hx + 2 * k, 3, "%02X", p[k]); hx[2 * k] = 0;
                    LOG("image size h=%u: op %X %s", (unsigned)h, (unsigned)op, hx);
                }
                return;
            }
            if (op == CL_OP_ERROR_ACK) {
                s->errors++;
                if (s->st != CL_REFUSED) LOG("the cluster refused our call 0x%03X: nothing more is drawn this run", (unsigned)fkt);
                s->st = CL_REFUSED;
            }
            return;   /* ours (or the copy of an answer to us) */
        }
    if (!is_draw_fkt(fkt)) return;
    s->foreign++;
    if (!s->foreign_seen || now - s->foreign_ms >= CL_YIELD_MS) LOG("another client draws on 82/00 (fkt 0x%03X op %X): we step aside", (unsigned)fkt, (unsigned)op);
    s->foreign_seen = 1; s->foreign_ms = now;
    learn(s, fkt, p, n);
}

/* the nav layer's calls (cl_hud.h) */
int cl_hud_text(cl_hud *s, uint16_t h, const char *t, unsigned long long now) { return c_text(s, h, t, now); }
int cl_hud_vis(cl_hud *s, uint16_t h, int on, unsigned long long now) { return h ? c_hb(s, CL_SET_VIS, h, on ? 1 : 0, now) : 0; }
int cl_hud_remove(cl_hud *s, uint16_t h, unsigned long long now) { return h ? c_h(s, CL_REMOVE_ALL, h, now) : 0; }
int cl_hud_fill(cl_hud *s, uint16_t h, uint8_t colour, unsigned long long now) { return h ? c_hb(s, CL_FILL, h, colour, now) : 0; }
int cl_hud_swap(cl_hud *s, uint16_t hide, uint16_t show, unsigned long long now) { return hide && show ? c_switch(s, hide, show, now) : 0; }
int cl_hud_poly(cl_hud *s, uint16_t pic, uint16_t item, const uint16_t *xy, unsigned np, unsigned long long now) {
    uint8_t p[6 + 4 * 96]; size_t n = 0; unsigned i;
    if (np < 3 || np > 96) return -1;   /* round signs + cut-out numbers need up to 96 (the terminal takes 99) */
    p[n++] = (uint8_t)(pic >> 8); p[n++] = (uint8_t)pic; p[n++] = (uint8_t)(item >> 8); p[n++] = (uint8_t)item;
    p[n++] = 3; p[n++] = (uint8_t)np;
    for (i = 0; i < 2 * np; i++) { p[n++] = (uint8_t)(xy[i] >> 8); p[n++] = (uint8_t)xy[i]; }
    return call(s, CL_POLY, p, n, now);
}

int cl_hud_imgsize(cl_hud *s, uint16_t h, unsigned long long now) { return h ? c_h(s, CL_IMG_SIZE, h, now) : -1; }

void cl_hud_ask_size(cl_hud *s, unsigned long long now) {
    if (!s->term_up || !s->prof.pic_a || s->st == CL_REFUSED || s->img_refused >= 3 || now - s->term_up_ms < 1000) return;
    if (s->img_ms && now - s->img_ms < CL_IMG_ASK_MS && s->img_ms >= s->term_up_ms) return;
    s->img_ms = now; (void)c_h(s, CL_IMG_SIZE, s->prof.pic_a, now);
}

int cl_hud_imgdims(const cl_hud *s, int *w, int *h) {
    *w = s->picsize == CL_PIC_HUD ? CL_IMG_HUD_W : s->picsize == CL_PIC_CLUSTER ? CL_IMG_CL_W : s->img_w;
    *h = s->picsize == CL_PIC_HUD ? CL_IMG_HUD_H : s->picsize == CL_PIC_CLUSTER ? CL_IMG_CL_H : s->img_h;
    return *w >= 16 && *h >= 16 && s->prof.pic_a;
}
int cl_hud_imgbox(const cl_hud *s, int *x, int *y, int *sz) {
    int w, h, m, q;
    if (!cl_hud_imgdims(s, &w, &h)) return 0;
    if (h < 100) { q = h < w ? h : w; *x = 0; *y = (h - q) / 2; *sz = q; return 1; }   /* HUD: from x 0, the full height */
    m = 4; q = h - 2 * m; if (q > w - 2 * m) q = w - 2 * m;
    *sz = q; *y = (h - q) / 2; *x = (w - q) / 2;
    return 1;
}
