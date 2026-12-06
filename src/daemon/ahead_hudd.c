/* ahead_hudd.c - reference HUD daemon (part of ahead-hud, MIT licence): reads the phone's lines that ahead_hud_recv wrote to
 * <dir>/ahead_hud_<kind>.txt, runs them through cl_nav (parser + view) and cl_navd (drawing + yield rules) and sends the HUDTerminal
 * calls through a backend (backend.h). Loop: every 50 ms; the files are read every 200 ms.
 *
 *   ahead_hudd [--dir /tmp] [--handles 6wa|6wb|f25] [--picsize auto|hud|cluster] [--cluster-limit speeding|always|off]
 *              [--textonly] [--classic] [--demo] [--for SECS]
 *     --picsize   auto (default): ask the car (ImageGetSize: 120 x 72 = windscreen HUD, 176 x 126 = cluster) and fit the pictures
 *                 to it; hud / cluster force one layout
 *     --cluster-limit  the speed-limit sign on the CLUSTER (the HUD always shows it): speeding (default: only while over the limit,
 *                 so the car's own bottom line stays), always, off
 *     --demo      the parked test: every view ~3 s once (cl_demo.h). Stops at once when <CL_DEMO_STOP> appears (your speed watcher
 *                 must create it when the car moves) or when real phone lines arrive. Never start it while driving.
 *     --for SECS  exit after SECS seconds (tests)
 */
#define _POSIX_C_SOURCE 200809L
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "backend.h"
#include "../core/cl_nav.h"
#include "../core/cl_navd.h"
#include "../core/cl_demo.h"

static volatile sig_atomic_t running = 1;
static void on_sig(int s) { (void)s; running = 0; }
static unsigned long long now_ms(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)(t.tv_nsec / 1000000L);   /* 32-bit division only (QNX: no __aeabi_uldivmod) */
}
static void lg(void *u, const char *l) { (void)u; fprintf(stderr, "[ahead_hudd] %s\n", l); }
static int there(const char *p) { FILE *f = fopen(p, "r"); if (f) fclose(f); return f != NULL; }

/* a file whose stamp (first word) changed = one new line for cl_nav. The first poll only notes the stamps (old lines are not replayed). */
static const char *const kinds[6] = { "nav", "cam", "lim", "alr", "tlk", "set" };   /* set: what each screen shows (HUD3) */
static char stamp[6][32];
static int poll_files(const char *dir, struct cl_nav_state *ns, unsigned now, int feed) {
    int k, got = 0;
    for (k = 0; k < 6; k++) {
        char p[560], l[200]; FILE *f; unsigned i = 0;
        snprintf(p, sizeof p, "%s/ahead_hud_%s.txt", dir, kinds[k]);
        if (!(f = fopen(p, "r"))) continue;
        if (!fgets(l, sizeof l, f)) l[0] = 0;
        fclose(f);
        while (l[i] && l[i] != ' ' && i < 31) i++;
        if (!i || l[i] != ' ') continue;
        if (strlen(stamp[k]) == i && !strncmp(stamp[k], l, i)) continue;
        memcpy(stamp[k], l, i); stamp[k][i] = 0;
        got++;
        if (feed || k == 5) cl_nav_line(ns, l + i + 1, now);   /* SET is a setting: taken at start and during the test too */
    }
    return got;
}

int main(int argc, char **argv) {
    const char *dir = "/tmp", *handles = "6wa"; int picsize = CL_PIC_AUTO, limcl = CL_NAVD_LIMCL_SPEEDING; int i, textonly = 0, classic = 0, demo = 0, first = 1, demo_step = -1; long secs = 0;
    cl_hud H; cl_navd N; struct cl_nav_state NS; struct cl_nav_view V; cl_demo D; const cl_profile *prof;
    unsigned long long t, t0, t_files = 0, t_feed = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--dir") && i + 1 < argc) dir = argv[++i];
        else if (!strcmp(argv[i], "--handles") && i + 1 < argc) handles = argv[++i];
        else if (!strcmp(argv[i], "--picsize") && i + 1 < argc) { const char *v = argv[++i];
            picsize = !strcmp(v, "hud") ? CL_PIC_HUD : !strcmp(v, "cluster") ? CL_PIC_CLUSTER : CL_PIC_AUTO; }
        else if (!strcmp(argv[i], "--cluster-limit") && i + 1 < argc) { const char *v = argv[++i];
            limcl = !strcmp(v, "always") ? CL_NAVD_LIMCL_ALWAYS : !strcmp(v, "off") ? CL_NAVD_LIMCL_OFF : CL_NAVD_LIMCL_SPEEDING; }
        else if (!strcmp(argv[i], "--textonly")) textonly = 1;
        else if (!strcmp(argv[i], "--classic")) classic = 1;
        else if (!strcmp(argv[i], "--demo")) demo = 1;
        else if (!strcmp(argv[i], "--for") && i + 1 < argc) secs = atol(argv[++i]);
        else { fprintf(stderr, "usage: ahead_hudd [--dir D] [--handles 6wa|6wb|f25] [--picsize auto|hud|cluster] [--cluster-limit speeding|always|off] [--textonly] [--classic] [--demo] [--for SECS]\n"); return 2; }
    }
    if (!(prof = cl_profile_find(handles))) { fprintf(stderr, "unknown handles %s\n", handles); return 2; }
    signal(SIGTERM, on_sig); signal(SIGINT, on_sig);
    if (backend_open("AheadHUD")) { lg(0, "no display bus: exit"); return 3; }
    cl_hud_init(&H, prof, backend_send, lg, NULL); cl_navd_init(&N, &H); cl_nav_init(&NS);
    H.picsize = picsize; N.lim_cluster = limcl;
    N.classic = classic; if (textonly) cl_navd_textonly(&N, 1, 0);
    memset(&D, 0, sizeof D);
    t0 = now_ms();
    while (running) {
        int phone = 0, st;
        t = now_ms();
        if (secs && t - t0 >= (unsigned long long)secs * 1000ull) break;
        backend_poll(&H, t);
        cl_hud_ask_size(&H, t);   /* read-only ImageGetSize every 3 s: HUD or cluster */
        if (H.img_changed) { H.img_changed = 0; N.pic_drawn = 0; }   /* HUD switched on / off: redraw at the new size */
        if (first || t - t_files >= 200) {
            phone = poll_files(dir, &NS, (unsigned)t, !first && !D.on);
            if (first && demo && !there(CL_DEMO_STOP)) { cl_demo_start(&D, t); lg(0, "parked test: started"); }
            first = 0; t_files = t;
        }
        st = cl_demo_tick(&D, t, D.on && there(CL_DEMO_STOP), phone);
        if (D.ended) { char l[96]; D.ended = 0; snprintf(l, sizeof l, "parked test: %s", D.why); lg(0, l);
            cl_nav_line(&NS, "BLA1 HUD CLR all", (unsigned)t); cl_navd_textonly(&N, textonly, t); N.classic = classic; N.cal = 0; N.pic_drawn = 0; }
        if (st >= 0) {
            const cl_demo_step *ds = cl_demo_step_at((unsigned)st); unsigned j;
            if (st != demo_step) { cl_nav_line(&NS, "BLA1 HUD CLR all", (unsigned)t); cl_navd_textonly(&N, ds->textonly, t);
                if (N.classic != ds->classic) { N.classic = ds->classic; N.pic_drawn = 0; }
                if (N.cal != ds->cal) { N.cal = ds->cal; N.pic_drawn = 0; }
                demo_step = st; t_feed = 0; }
            if (!t_feed || t - t_feed >= 1000) { for (j = 0; j < 3 && ds->lines[j]; j++) cl_nav_line(&NS, ds->lines[j], (unsigned)t); t_feed = t; }
        }
        {   /* SET (HUD3): the screen being drawn on picks its own list; the parked test shows everything */
            int keep = NS.show_set; NS.screen_hud = !cl_navd_on_cluster(&N); if (D.on) NS.show_set = 0;
            cl_nav_view(&NS, (unsigned)t, &V); NS.show_set = keep; }
        if (D.on && V.kind != CLN_NONE) { char lb[CL_TEXT_MAX + 1]; if (cl_demo_label(&D, t, lb, sizeof lb)) memcpy(V.street, lb, sizeof lb); }
        N.demo = D.on;   /* the parked test shows every view (the cluster's limit rule too) */
        {   int lc = N.lim_cluster; if (NS.show_set && !D.on) N.lim_cluster = CL_NAVD_LIMCL_ALWAYS;   /* the ticks already chose (cl_nav_view) */
            cl_navd_tick(&N, &V, t); N.lim_cluster = lc; }
        {   struct timespec ts = { 0, 50 * 1000000L }; nanosleep(&ts, NULL); }
    }
    cl_navd_shutdown(&N, now_ms());
    backend_close();
    {   char l[120]; snprintf(l, sizeof l, "stopped (calls sent %u, refused by the cluster %u, other client's draws seen %u)", H.sent, H.errors, H.foreign); lg(0, l); }
    return 0;
}
