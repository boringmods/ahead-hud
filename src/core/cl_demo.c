/* cl_demo.c - see cl_demo.h. Part of ahead-hud, MIT licence. */
#include <stdio.h>
#include <string.h>
#include "cl_demo.h"

/* every view Ahead can put on the HUD / cluster (turns carry the road's limit, shown as a small sign beside the arrow). j= other roads (grey), l= lanes (upper case = take it). */
static const cl_demo_step k_steps[] = {
    { "straight on, crossroads",        { "BLA1 HUD NAV 3 0 R p 800 m j=-90,90 Main Street", "BLA1 HUD LIM 50 kmh" }, 0, 0, 0, 0, 0 },
    { "slight left",                    { "BLA1 HUD NAV 49 -45 R p 350 m j=0 Park Lane", "BLA1 HUD LIM 50 kmh" }, 0, 0, 0, 0, 0 },
    { "left turn, T-junction",          { "BLA1 HUD NAV 1 -90 R p 250 m j=90 Station Road", "BLA1 HUD LIM 50 kmh" }, 0, 0, 0, 0, 0 },
    { "sharp left",                     { "BLA1 HUD NAV 47 -135 R p 120 m j=0,90 Mill Lane", "BLA1 HUD LIM 50 kmh" }, 0, 0, 0, 0, 0 },
    { "slight right",                   { "BLA1 HUD NAV 50 45 R p 300 m j=0 Church Street", "BLA1 HUD LIM 50 kmh" }, 0, 0, 0, 0, 0 },
    { "right turn + lanes",             { "BLA1 HUD NAV 2 90 R p 200 m j=-90,0 l=lsSR High Street", "BLA1 HUD LIM 50 kmh" }, 0, 0, 0, 0, 0 },
    { "sharp right",                    { "BLA1 HUD NAV 48 135 R p 90 m j=-90,0 Quarry Road", "BLA1 HUD LIM 50 kmh" }, 0, 0, 0, 0, 0 },
    { "keep left (fork)",               { "BLA1 HUD NAV 13 -30 R p 600 m l=LLrr A34 Oxford", "BLA1 HUD LIM 120 kmh" }, 0, 0, 0, 0, 0 },
    { "keep right (fork)",              { "BLA1 HUD NAV 14 30 R p 500 m l=llRR M25 Heathrow", "BLA1 HUD LIM 120 kmh" }, 0, 0, 0, 0, 0 },
    { "U-turn, right-hand traffic",     { "BLA1 HUD NAV 4 - R p 150 m Rue de Paris", "BLA1 HUD LIM 50 kmh" }, 0, 0, 0, 0, 0 },
    { "U-turn, left-hand traffic",      { "BLA1 HUD NAV 4 - L p 150 m London Road", "BLA1 HUD LIM 30 mph" }, 0, 0, 0, 0, 0 },
    { "roundabout UK, 1st exit left",   { "BLA1 HUD NAV 28 -90 L p 300 m j=0,90 A4 Bath", "BLA1 HUD LIM 30 mph" }, 0, 0, 0, 0, 0 },
    { "roundabout UK, straight over",   { "BLA1 HUD NAV 29 0 L p 250 m j=-90,90 B3350", "BLA1 HUD LIM 30 mph" }, 0, 0, 0, 0, 0 },
    { "roundabout UK, 3rd exit right",  { "BLA1 HUD NAV 30 90 L p 200 m j=-90,0 Town Centre", "BLA1 HUD LIM 30 mph" }, 0, 0, 0, 0, 0 },
    { "roundabout UK, sharp right",     { "BLA1 HUD NAV 31 135 L p 150 m j=-90,0,90 Retail Park", "BLA1 HUD LIM 30 mph" }, 0, 0, 0, 0, 0 },
    { "roundabout UK, U-turn",          { "BLA1 HUD NAV 19 - L p 100 m j=-90,0,90 Back the way", "BLA1 HUD LIM 30 mph" }, 0, 0, 0, 0, 0 },
    { "roundabout right-hand, right",   { "BLA1 HUD NAV 28 90 R p 300 m j=-90,0 Rue Nationale", "BLA1 HUD LIM 50 kmh" }, 0, 0, 0, 0, 0 },
    { "roundabout right-hand, left",    { "BLA1 HUD NAV 30 -90 R p 250 m j=0,90 Avenue Foch", "BLA1 HUD LIM 50 kmh" }, 0, 0, 0, 0, 0 },
    { "roundabout right-hand, 2 o'clock", { "BLA1 HUD NAV 29 45 R p 180 m j=-90,-45,90 Hauptstrasse", "BLA1 HUD LIM 50 kmh" }, 0, 0, 0, 0, 0 },
    { "motorway exit left (UK)",        { "BLA1 HUD NAV 22 -45 L p 800 m j=0 l=Lss Exit 18 A46 Bath", "BLA1 HUD LIM 70 mph" }, 0, 0, 0, 0, 0 },
    { "motorway exit right",            { "BLA1 HUD NAV 23 45 R p 1.2 km j=0 l=ssR Exit 25 Munich", "BLA1 HUD LIM 120 kmh" }, 0, 0, 0, 0, 0 },
    { "merge onto motorway",            { "BLA1 HUD NAV 53 45 L p 400 m j=0 M4 West", "BLA1 HUD LIM 70 mph" }, 0, 0, 0, 0, 0 },
    { "turn happening now (blinks)",    { "BLA1 HUD NAV 2 90 L x 30 m j=-90,0 Kings Road", "BLA1 HUD LIM 30 mph" }, 0, 0, 0, 0, 0 },
    { "arrive",                         { "BLA1 HUD NAV 12 - L p 80 m Destination", "BLA1 HUD LIM 30 mph" }, 0, 0, 0, 0, 0 },
    { "distance in km",                 { "BLA1 HUD NAV 3 0 L p 12 km A303 Exeter", "BLA1 HUD LIM 70 mph" }, 0, 0, 0, 0, 0 },
    { "distance in miles",              { "BLA1 HUD NAV 2 90 L p 0.5 mi j=-90,0 Bridge Street", "BLA1 HUD LIM 30 mph" }, 0, 0, 0, 0, 0 },
    { "fixed speed camera 30",          { "BLA1 HUD CAM fixed 30 300 m" }, 0, 0, 0, 0, 0 },
    { "red light camera (close)",       { "BLA1 HUD CAM red 0 150 m" }, 0, 0, 0, 0, 0 },
    { "average speed section 50",       { "BLA1 HUD CAM section 50 800 m" }, 0, 0, 0, 0, 0 },
    { "camera zone",                    { "BLA1 HUD CAM zone 0 1.5 km" }, 0, 0, 0, 0, 0 },
    { "police reported",                { "BLA1 HUD ALR police 400 m" }, 0, 0, 0, 0, 0 },
    { "hazard reported",                { "BLA1 HUD ALR hazard 250 yd" }, 0, 0, 0, 0, 0 },
    { "crash reported",                 { "BLA1 HUD ALR crash 1.2 km" }, 0, 0, 0, 0, 0 },
    { "road closed",                    { "BLA1 HUD ALR closure 600 m" }, 0, 0, 0, 0, 0 },
    { "traffic jam",                    { "BLA1 HUD ALR traffic 2 mi" }, 0, 0, 0, 0, 0 },
    { "convoy: someone talking",        { "BLA1 HUD TLK Sam" }, 0, 0, 0, 0, 0 },
    { "speed limit alone (mph)",        { "BLA1 HUD LIM 30 mph" }, 0, 0, 0, 0, 0 },
    { "speed limit alone (km/h)",       { "BLA1 HUD LIM 50 kmh" }, 0, 0, 0, 0, 0 },
    { "speeding: limit 30, going 38 (blinks)", { "BLA1 HUD LIM 30 mph s=38" }, 0, 0, 0, 0, 0 },   /* the cluster shows the sign only now */
    /* the colour checks went too (the F80 palette is measured, cl_navd.h CL_NAVD_PAL_DEFAULT) */
    /* (car logs) the calibration views (SIZE A-D, ruler) and the texts-only small-cluster views are gone: the picture
       now fills the image size the car reports (HUD 120 x 72, cluster 176 x 126); 39 views, about 2 minutes. + speeding (40 views). */
    { "Amber texts (last: an unproven call)", { "BLA1 HUD NAV 2 90 L p 200 m j=-90,0 Station Road", "BLA1 HUD LIM 30 mph" }, 0, 0, 0, 1, 0 },
};
#define NSTEPS (sizeof k_steps / sizeof k_steps[0])

unsigned cl_demo_steps(void) { return (unsigned)NSTEPS; }
const cl_demo_step *cl_demo_step_at(unsigned i) { return i < NSTEPS ? &k_steps[i] : NULL; }

void cl_demo_start(cl_demo *d, unsigned long long now) { memset(d, 0, sizeof *d); d->on = 1; d->t0 = now; d->why = ""; }

int cl_demo_tick(cl_demo *d, unsigned long long now, int moving, int phone) {
    unsigned el;   /* 32-bit: no 64-bit division on the head unit (libgcc __aeabi_uldivmod) */
    if (!d->on) return -1;
    el = now - d->t0 > CL_DEMO_MAX_MS ? CL_DEMO_MAX_MS : (unsigned)(now - d->t0);
    if (moving) d->why = "the car moved (or Stop): stopped";
    else if (phone) d->why = "the phone sent real HUD lines: stopped";
    else if (el >= CL_DEMO_MAX_MS) d->why = "3 minutes: stopped";
    else if (el / CL_DEMO_STEP_MS >= NSTEPS) d->why = "all views shown";
    else { d->step = (unsigned)(el / CL_DEMO_STEP_MS); return (int)d->step; }
    d->on = 0; d->ended = 1;
    return -1;
}

int cl_demo_label(const cl_demo *d, unsigned long long now, char *out, unsigned cap) {
    unsigned el = now - d->t0 > CL_DEMO_MAX_MS ? CL_DEMO_MAX_MS : (unsigned)(now - d->t0);
    if (!d->on || el % CL_DEMO_STEP_MS >= CL_DEMO_LABEL_MS) return 0;
    snprintf(out, cap, "TEST %u/%u", d->step + 1, (unsigned)NSTEPS);
    return 1;
}
