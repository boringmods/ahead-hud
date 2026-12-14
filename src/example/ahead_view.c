/* ahead_view.c - reference viewer (part of ahead-hud, MIT licence): reads the phone's lines that ahead_hud_recv wrote to
 * <dir>/ahead_hud_<kind>.txt, runs them through cl_nav (parser + view) and prints the ONE view to show whenever it changes.
 * Replace the print with your own drawing (your icons, your screen) - that is the whole port.
 *
 *   ahead_view [--dir /tmp] [--hud | --cluster] [--demo] [--for SECS]
 *     --hud / --cluster  which screen you draw on (the user's per-screen tick boxes, SET, follow it). Default --hud.
 *     --demo             the parked test: every view once, ~3 s each (cl_demo.h). Stops when <CL_DEMO_STOP> appears (your speed
 *                        watcher must create it when the car moves) or real phone lines arrive. Never start it while driving.
 *     --for SECS         exit after SECS seconds (tests)
 */
#define _POSIX_C_SOURCE 200809L
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../core/cl_nav.h"
#include "../core/cl_demo.h"

static volatile sig_atomic_t running = 1;
static void on_sig(int s) { (void)s; running = 0; }
static unsigned long long now_ms(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)(t.tv_nsec / 1000000L);
}
static int there(const char *p) { FILE *f = fopen(p, "r"); if (f) fclose(f); return f != NULL; }

/* a file whose stamp (first word) changed = one new line for cl_nav. The first poll only notes the stamps (old lines are not replayed). */
static const char *const kinds[6] = { "nav", "cam", "lim", "alr", "tlk", "set" };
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
        if (feed || k == 5) cl_nav_line(ns, l + i + 1, now);   /* SET is a setting: always taken */
    }
    return got;
}

/* the view as one text line: draw this on your screen instead */
static void describe(const struct cl_nav_view *v, char *o, size_t n) {
    static const char *const cams[] = { "fixed", "red light", "average speed" };
    switch (v->kind) {
    case CLN_TURN:   snprintf(o, n, "TURN type=%d%s angle=%d  %s %s  %s%s%s", v->type, v->left_traffic ? " (left-hand traffic)" : "",
                              v->has_angle ? v->angle : 0, v->dist, v->unit, v->street, v->lanes[0] ? "  lanes=" : "", v->lanes); break;
    case CLN_CAMERA: snprintf(o, n, "CAMERA %s limit=%d  %s %s", cams[v->cam >= 0 && v->cam < 3 ? v->cam : 0], v->limit, v->dist, v->unit); break;
    case CLN_ZONE:   snprintf(o, n, "DANGER ZONE  %s %s", v->dist, v->unit); break;
    case CLN_ALERT: { static const char *const al[] = { "?", "police", "hazard", "crash", "closed road", "traffic" };
                     snprintf(o, n, "REPORT %s  %s %s", al[v->alert > 0 && v->alert < 6 ? v->alert : 0], v->dist, v->unit); break; }
    case CLN_LIMIT:  snprintf(o, n, "LIMIT %d%s", v->limit, v->speeding ? "  (speeding)" : ""); break;
    case CLN_TALK:   snprintf(o, n, "TALKING %s", v->street); break;
    default:         snprintf(o, n, "(nothing)"); break;
    }
    if (v->blink && strlen(o) + 9 < n) strcat(o, "  [blink]");
}

int main(int argc, char **argv) {
    const char *dir = "/tmp"; int i, hud = 1, demo = 0, first = 1, demo_step = -1; long secs = 0;
    struct cl_nav_state NS; struct cl_nav_view V; cl_demo D; char last[200] = "", now_txt[200];
    unsigned long long t, t0, t_files = 0, t_feed = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--dir") && i + 1 < argc) dir = argv[++i];
        else if (!strcmp(argv[i], "--hud")) hud = 1;
        else if (!strcmp(argv[i], "--cluster")) hud = 0;
        else if (!strcmp(argv[i], "--demo")) demo = 1;
        else if (!strcmp(argv[i], "--for") && i + 1 < argc) secs = atol(argv[++i]);
        else { fprintf(stderr, "usage: ahead_view [--dir D] [--hud | --cluster] [--demo] [--for SECS]\n"); return 2; }
    }
    signal(SIGTERM, on_sig); signal(SIGINT, on_sig);
    cl_nav_init(&NS); memset(&D, 0, sizeof D);
    t0 = now_ms();
    while (running) {
        int phone = 0, st;
        t = now_ms();
        if (secs && t - t0 >= (unsigned long long)secs * 1000ull) break;
        if (first || t - t_files >= 200) {
            phone = poll_files(dir, &NS, (unsigned)t, !first && !D.on);
            if (first && demo && !there(CL_DEMO_STOP)) cl_demo_start(&D, t);
            first = 0; t_files = t;
        }
        st = cl_demo_tick(&D, t, D.on && there(CL_DEMO_STOP), phone);
        if (D.ended) { D.ended = 0; fprintf(stderr, "[ahead_view] parked test: %s\n", D.why); cl_nav_line(&NS, "BLA1 HUD CLR all", (unsigned)t); }
        if (st >= 0) {
            const cl_demo_step *ds = cl_demo_step_at((unsigned)st); unsigned j;
            if (st != demo_step) { cl_nav_line(&NS, "BLA1 HUD CLR all", (unsigned)t); demo_step = st; t_feed = 0; }
            if (!t_feed || t - t_feed >= 1000) { for (j = 0; j < 3 && ds->lines[j]; j++) cl_nav_line(&NS, ds->lines[j], (unsigned)t); t_feed = t; }
        }
        {   int keep = NS.show_set; NS.screen_hud = hud; if (D.on) NS.show_set = 0;   /* the parked test shows everything */
            cl_nav_view(&NS, (unsigned)t, &V); NS.show_set = keep; }
        describe(&V, now_txt, sizeof now_txt);
        if (strcmp(now_txt, last)) { printf("%s\n", now_txt); fflush(stdout); memcpy(last, now_txt, sizeof last); }
        {   struct timespec ts = { 0, 50 * 1000000L }; nanosleep(&ts, NULL); }
    }
    return 0;
}
