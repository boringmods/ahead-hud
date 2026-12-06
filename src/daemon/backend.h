/* backend.h - what ahead_hudd needs from the display bus (part of ahead-hud, MIT licence).
   backend_host.c: prints every HUDTerminal call (host tests, porting to a non-BMW display).
   ../most/backend_most.c: BMW NBT EVO, HUDTerminal 82/00 over the head unit's MOST server (DSI). */
#ifndef AHEAD_BACKEND_H
#define AHEAD_BACKEND_H
#include "../core/cl_hud.h"
int backend_open(const char *name);                       /* 0 = ready to try; name = the client name the bus sees */
int backend_send(void *u, uint16_t fkt, const uint8_t *p, size_t n);   /* a cl_send_fn: one HUDTerminal call, 0 = sent */
/* called every loop: deliver everything that came in since the last call (cl_hud_report) and the terminal's up/down (cl_hud_terminal) */
void backend_poll(cl_hud *h, unsigned long long now);
void backend_close(void);
#endif
