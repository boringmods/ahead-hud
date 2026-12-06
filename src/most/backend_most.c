/* backend_most.c - BMW NBT EVO backend for ahead_hudd (part of ahead-hud, MIT licence): HUDTerminal (FBlock 0x82, instance 00) over
 * the head unit's MOST server, through the ID6 Apps DSI client (third_party/id6-most, MIT, Copyright (c) 2026 ID6 Apps contributors;
 * its LICENSE and ../../NOTICE must ship with every binary).
 *
 * DSI callbacks run on the client's own thread; they only queue events. backend_poll() (main thread) hands them to cl_hud.
 * The terminal counts as up when the server sends informationConnect for 82/00 (target_up), or when the MOST registry lists an 82/00
 * host and TARGET_WAIT_MS passed without informationConnect (then calls go straight to that host: dsi_send_fn_to).
 */
#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include "../daemon/backend.h"
#include "third_party/id6-most/dsi_abi.h"
#include "third_party/id6-most/dsi_client.h"

#define KEY_8200 0x8200u
#define TARGET_WAIT_MS 3000u

enum { EV_CLIENT = 1, EV_REGISTRY, EV_UP, EV_DOWN, EV_REPORT, EV_GONE };
typedef struct { int kind; uint16_t a, fkt; uint8_t op; uint8_t p[80]; size_t n; } ev_t;
static ev_t q[128]; static unsigned qh, qt; static pthread_mutex_t qmu; static pthread_t thr; static int thr_on;
static struct { int client, registered, target_up; uint16_t reg_host; unsigned long long reg_ms; int reg_new; } L;

static void push(int kind, uint16_t a, uint16_t fkt, uint8_t op, const uint8_t *p, size_t n) {
    pthread_mutex_lock(&qmu);
    if ((qt + 1) % 128 != qh) {
        ev_t *e = &q[qt]; e->kind = kind; e->a = a; e->fkt = fkt; e->op = op; e->n = n > sizeof e->p ? sizeof e->p : n;
        if (p && e->n) memcpy(e->p, p, e->n);
        qt = (qt + 1) % 128;
    }
    pthread_mutex_unlock(&qmu);
}
static int pop(ev_t *o) { int got = 0; pthread_mutex_lock(&qmu); if (qh != qt) { *o = q[qh]; qh = (qh + 1) % 128; got = 1; } pthread_mutex_unlock(&qmu); return got; }

static void h_connected(void *u) { (void)u; }
static void h_disconnected(void *u) { (void)u; push(EV_GONE, 0, 0, 0, 0, 0); }
static void h_client(void *u, uint32_t c, uint16_t dev) { (void)u; (void)c; push(EV_CLIENT, dev, 0, 0, 0, 0); }
static void h_registry(void *u, const uint16_t *pairs, int n) {
    int i; uint16_t host = 0; (void)u;
    for (i = 0; i < n; i++) if (pairs[2 * i + 1] == KEY_8200) { host = pairs[2 * i]; break; }
    push(EV_REGISTRY, host, 0, 0, 0, 0);
}
static void h_up(void *u, uint16_t dev) { (void)u; push(EV_UP, dev, 0, 0, 0, 0); }
static void h_down(void *u) { (void)u; push(EV_DOWN, 0, 0, 0, 0, 0); }
static void h_report(void *u, uint16_t fkt, uint8_t op, const uint8_t *p, size_t n) { (void)u; push(EV_REPORT, 0, fkt, op, p, n); }
static void *run(void *arg) {
    static const dsi_handlers_t h = { h_connected, h_disconnected, h_client, h_registry, h_up, h_down, h_report };
    (void)arg; dsi_client_run("MOSTSubSystem", &h, NULL); push(EV_GONE, 0, 0, 0, 0, 0); return NULL;
}

int backend_open(const char *name) {
    sigset_t set;
    if (most_dsi_bind() != 0) return -1;
    pthread_mutex_init(&qmu, NULL);
    dsi_client_set_name(name);
    dsi_client_set_target(KEY_8200, CL_FB, CL_INST);
    sigemptyset(&set); sigaddset(&set, SIGTERM); sigaddset(&set, SIGINT);
    pthread_sigmask(SIG_BLOCK, &set, NULL);   /* stop signals stay with the main thread */
    if (pthread_create(&thr, NULL, run, NULL) != 0) return -1;
    pthread_sigmask(SIG_UNBLOCK, &set, NULL);
    thr_on = 1;
    return 0;
}
int backend_send(void *u, uint16_t fkt, const uint8_t *p, size_t n) {
    (void)u;
    if (L.target_up) return dsi_send_fn(CL_FB, CL_INST, fkt, CL_OP_START_RESULT_ACK, p, n);
    if (L.reg_host) return dsi_send_fn_to(L.reg_host, CL_FB, CL_INST, fkt, CL_OP_START_RESULT_ACK, p, n);
    return -1;
}
void backend_poll(cl_hud *h, unsigned long long now) {
    ev_t e; int up;
    while (pop(&e)) {
        if (e.kind == EV_CLIENT) { L.client = 1; if (!L.registered) L.registered = dsi_register_target() == 0; }
        else if (e.kind == EV_REGISTRY) { if (e.a && !L.reg_host) L.reg_ms = now; L.reg_host = e.a; }
        else if (e.kind == EV_UP) L.target_up = 1;
        else if (e.kind == EV_DOWN) L.target_up = 0;
        else if (e.kind == EV_GONE) { L.client = L.registered = L.target_up = 0; L.reg_host = 0; }
        else if (e.kind == EV_REPORT) cl_hud_report(h, e.fkt, e.op, e.p, e.n, now);
    }
    up = L.target_up || (L.client && L.registered && L.reg_host && now - L.reg_ms >= TARGET_WAIT_MS);
    if (up != h->term_up) cl_hud_terminal(h, up, now);
}
void backend_close(void) {
    if (!thr_on) return;
    alarm(4);   /* the unregister calls are library sends without a timeout */
    if (L.registered) dsi_unregister_target();
    if (L.client) dsi_unregister_client();
    dsi_client_stop();
    pthread_join(thr, NULL);
    thr_on = 0;
}
