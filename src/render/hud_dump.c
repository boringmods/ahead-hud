/* hud_dump.c - host only: every 'Test Ahead HUD' step through cl_nav + cl_navd, the HUDTerminal calls printed one per line
   (step, fkt, hex) for hud_png.py to draw as PNGs. Not shipped. */
#include <stdio.h>
#include <string.h>
#include "../core/cl_navd.h"
#include "../core/cl_demo.h"
static unsigned cur;
static int snd(void *u, uint16_t f, const uint8_t *p, size_t n) { size_t i; (void)u; printf("%u %03X ", cur, (unsigned)f); for (i = 0; i < n; i++) printf("%02X", p[i]); printf("\n"); return 0; }
int main(int argc, char **argv) {   /* argv[1] hud | cluster = the picture image the car reports (120 x 72 / 176 x 126) */
    cl_hud S; cl_navd N; struct cl_nav_state NS; struct cl_nav_view V; unsigned i, j; unsigned long long t = 10000;
    cl_hud_init(&S, cl_profile_find("6wa"), snd, NULL, NULL); cl_navd_init(&N, &S); cl_nav_init(&NS);
    if (argc > 1 && !strcmp(argv[1], "hud")) S.picsize = CL_PIC_HUD;
    if (argc > 1 && !strcmp(argv[1], "cluster")) S.picsize = CL_PIC_CLUSTER;
    cl_hud_terminal(&S, 1, 0);
    for (i = 0; i < cl_demo_steps(); i++) {
        const cl_demo_step *d = cl_demo_step_at(i); cur = i;
        cl_nav_line(&NS, "BLA1 HUD CLR all", (unsigned)t);
        cl_navd_textonly(&N, d->textonly, t); if (N.classic != d->classic) { N.classic = d->classic; N.pic_drawn = 0; }
        if (N.swatch != d->swatch) { N.swatch = d->swatch; N.pic_drawn = 0; }
        if (N.cal != d->cal) { N.cal = d->cal; N.pic_drawn = 0; }
        if (d->amber) N.text_amber = 1;
        for (j = 0; j < 3 && d->lines[j]; j++) if (cl_nav_line(&NS, d->lines[j], (unsigned)t)) printf("%u BAD %s\n", i, d->lines[j]);
        printf("%u WHAT %s\n", i, d->what);
        for (j = 0; j < 4; j++) { cl_nav_view(&NS, (unsigned)t, &V); V.blink = 0; cl_navd_tick(&N, &V, t); t += 700; }
        t += 3000;
    }
    return 0;
}
