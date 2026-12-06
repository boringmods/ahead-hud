/* cl_demo - the parked-only HUD test (part of ahead-hud, MIT licence): steps through every Ahead HUD view ~3 s each, so a developer can
 * check every picture on a real HUD / cluster in one parked session. Pure (no I/O): the caller feeds the step's lines into cl_nav exactly as
 * if the phone had sent them, and may show 'TEST n/N' in the street text for the first second of each step.
 * The caller must stop it at once when the car moves (cl_demo_tick moving=1), when real phone lines arrive (phone=1), and it stops itself
 * after the last step or CL_DEMO_MAX_MS. Never a loop. Start it from a parked-only menu item or a trigger file (CL_DEMO_GO). */
#ifndef CL_DEMO_H
#define CL_DEMO_H
#define CL_DEMO_STEP_MS 3000u
#define CL_DEMO_LABEL_MS 1000u
#define CL_DEMO_MAX_MS 180000u            /* 3 minutes, hard */
#define CL_DEMO_GO "/tmp/ahead_hudtest.go"   /* trigger file: start */
#define CL_DEMO_STOP "/tmp/ahead_hudtest.stop" /* car moving / stop pressed -> stop at once */

/* swatch = 1 + the first palette index of the colour check (0 = a normal view); amber = also try amber texts (last step) */
/* cal = a calibration view 1..5 (cl_navd.h CL_NAVD_CAL_*: frame + arrow at a size, or the ruler; 0 = a normal view) */
typedef struct { const char *what; const char *lines[3]; int textonly, classic, swatch, amber, cal; } cl_demo_step;
unsigned cl_demo_steps(void);                         /* N */
const cl_demo_step *cl_demo_step_at(unsigned i);      /* 0..N-1, NULL past the end */

typedef struct { int on; unsigned long long t0; unsigned step; int ended; const char *why; } cl_demo;
void cl_demo_start(cl_demo *d, unsigned long long now);
/* every tick: moving = the stop file is there (car speed > 0 / Stop), phone = real phone HUD lines arrived.
   Returns the step index to show, or -1 = not running (just stopped: d->ended = 1 once, d->why = the reason). */
int cl_demo_tick(cl_demo *d, unsigned long long now, int moving, int phone);
/* the street text for this moment: 'TEST n/N' during the first second of a step, else the view's own */
int cl_demo_label(const cl_demo *d, unsigned long long now, char *out, unsigned cap);
#endif
