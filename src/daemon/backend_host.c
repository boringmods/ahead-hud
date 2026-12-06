/* backend_host.c - host backend for ahead_hudd: the HUDTerminal is "up" at once and every call is printed as
   "<ms> <fkt hex> <payload hex>" on stdout (the format src/render/hud_png.py reads, with the ms as step). Part of ahead-hud, MIT licence. */
#include <stdio.h>
#include "backend.h"
static unsigned long long g_now;
int backend_open(const char *name) { (void)name; return 0; }
int backend_send(void *u, uint16_t fkt, const uint8_t *p, size_t n) {
    size_t i; (void)u;
    printf("%llu %03X ", g_now, (unsigned)fkt); for (i = 0; i < n; i++) printf("%02X", p[i]); printf("\n"); fflush(stdout);
    return 0;
}
void backend_poll(cl_hud *h, unsigned long long now) { g_now = now; if (!h->term_up) cl_hud_terminal(h, 1, now); }
void backend_close(void) { }
