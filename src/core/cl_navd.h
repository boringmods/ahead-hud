/* cl_navd - the Ahead HUD nav layer (part of ahead-hud, MIT licence): turns the cl_nav view into HUDTerminal 82/00 calls through
 * cl_hud: street / distance / unit texts on the profile's text handles (2/3/4 on 6WA, proven on a real F80) and our own arrow / camera /
 * report / limit pictures (filled polygons, computed here from angles; integer maths only).
 *
 * Yield rules (the HUD belongs to the car's own navigation first):
 *  - any other client drawing on 82/00 (BMW navigation, CarPlay cluster guidance) = our turn and limit pictures stay off (no clear over them);
 *  - a speed-camera / zone warning may cover another client's drawing for at most CL_NAVD_COVER_MS, once per camera; if the other client
 *    keeps drawing during the cover (BMW nav does not step aside), we stop at once for that camera; after a cover we clear and leave the
 *    turns to the other client for CL_NAVD_AFTER_MS. Never a loop.
 *  - the view empty (route ended, CLR, link lost 4 s) = cleared (only when nobody else is drawing).
 * Blink (turn executing, camera within 200 m) = picture buffers swapped every CL_BLINK_MS. A picture is redrawn only when it changes and
 * at most every CL_NAVD_PIC_MS. Profiles without picture handles get the texts only.
 */
#ifndef CL_NAVD_H
#define CL_NAVD_H
#include "cl_hud.h"
#include "cl_nav.h"

#define CL_NAVD_COVER_MS 5000u   /* a camera may cover another client's drawing this long, once per camera */
#define CL_NAVD_KEEPS_MS 1000u   /* another client still drawing this long into our cover = it does not step aside (BMW nav) */
#define CL_NAVD_AFTER_MS 15000u  /* after a cover: turns / limit stay with the other client this long */
#define CL_NAVD_PIC_MS 600u      /* at most one picture redraw per this */
#define CL_NAVD_NEWCAM_M 300u    /* the camera distance jumping up by more than this = the next camera */

enum cl_navd_shape { CLS_NONE = 0, CLS_ARROW, CLS_UTURN, CLS_ROUNDABOUT, CLS_KEEP, CLS_FLAG, CLS_CAMERA, CLS_ZONE, CLS_LIMIT,
                     /* (HUD2) reports ahead + convoy talking, our own drawings */
                     CLS_POLICE, CLS_HAZARD, CLS_CRASH, CLS_CLOSURE, CLS_TRAFFIC, CLS_SPEAKER,
                     CLS_SWATCH /* the test's colour check (angle = the first palette index of 8, inside x <= 84) */,
                     CLS_CAL /* (first car test) calibration view, a thin frame round the whole 0..100 box + a clean arrow;
                                angle 5 = the ruler (frame + ticks every 10, a long one at 50) */ };

/* the picture for a view: shape + angle (degrees, 0 = straight on, + right). Pure: the host test checks every type 0..53 */
void cl_navd_shape(const struct cl_nav_view *v, enum cl_navd_shape *shape, int *angle);
/* with the image size known, alerts / signs are drawn at this % of the full fitted size (arrows 100) */
#define CL_NAVD_ALERT_PCT 70
#define CL_NAVD_CAMERA_PCT 64
#define CL_NAVD_TALK_PCT 55
int cl_navd_alert_pct(enum cl_navd_shape sh);
/* the polygons of a shape in the 0..100 square (y down): fills up to max polys of up to 8 points; returns the number of polygons.
   np[i] = points of polygon i, xy[i][2k], xy[i][2k+1] = point k */
unsigned cl_navd_polys(enum cl_navd_shape shape, int angle, int left_traffic, uint16_t xy[][16], unsigned *np, unsigned max);

/* BMW-style pictures (our own geometry, nothing copied): a broad road-shaped
   route (stem, smooth bend, wide head) in white, the junction's other roads (view arms) as grey stubs, roundabouts as a grey ring with
   the white route round to the exit, a lane row (view lanes) and a distance bar that empties as the turn gets close (<= 400 m).
   in COLOUR : a round red-ringed speed-limit sign (white disc, the
   number cut out of it), cameras on amber, a police car with a blue + red light bar, red-bordered warning triangles, a red no-entry
   roundel, a queue of cars, a chequered flag. col[i] = a colour ROLE (CL_NAVD_WHITE.. CL_NAVD_BLUE, mapped to palette indices by the
   caller: cl_navd.pal), or CL_NAVD_RAW + a raw palette index (colour check only). Dark parts are never painted: they are holes (one
   polygon: outline + bridged holes), so every picture still reads when the cluster ignores the colours and paints everything white.
   Grey polygons come first, then the rest in drawing order. Max CL_NAVD_PMAX polygons of CL_NAVD_PTS points. */
#define CL_NAVD_WHITE 0
#define CL_NAVD_GREY 1
#define CL_NAVD_AMBER 2
#define CL_NAVD_RED 3
#define CL_NAVD_BLUE 4
#define CL_NAVD_ROLES 5
#define CL_NAVD_RAW 64
#define CL_NAVD_PMAX 16
#define CL_NAVD_PTS 96     /* points per polygon (the terminal takes 99) */
#define CL_NAVD_BAR_M 400u
/* default palette indices per role, MEASURED on a real F80 cluster (6WA, first car test Test Ahead HUD colour check):
   0 none, 1 none, 2 white, 3 dark grey, 4 white, 5 orange-red, 6 white, 8 orange-red, 9 none, 10 orange-red, 12 none, 13 none,
   16-31 nothing. No true red and no blue exist: red = 5 (orange-red: sign rings, warning borders), amber = 8 (the same orange-red),
   blue = 4 (white; the police light bar reads two-tone as a white half and an orange-red half with a gap). The HUD showed the same
   white + orange. Set cl_navd.pal[] after cl_navd_init to override a role (every role = pal[CL_NAVD_WHITE] for one colour). */
#define CL_NAVD_PAL_DEFAULT { 4, 3, 8, 5, 4 }
unsigned cl_navd_pic(const struct cl_nav_view *v, enum cl_navd_shape shape, int angle, uint16_t xy[][2 * CL_NAVD_PTS], unsigned *np, uint8_t *col, unsigned max);
int cl_navd_bar(const struct cl_nav_view *v);   /* -1 = no bar, else 0..10 (filled tenths) */

typedef struct {
    cl_hud *s;
    int classic;                      /* 1 = the simpler 'classic' shapes (cl_navd_polys), a fallback style */
    int textonly;                     /* texts only (small clusters / the test's fallback step) */
    uint8_t pal[CL_NAVD_ROLES];       /* palette index per colour role (CL_NAVD_PAL_DEFAULT; change after init) */
    int swatch;                       /* the test's colour check: 1 + the first palette index (0 = off) */
    int cal;                          /* calibration view 1..5 (CL_NAVD_CAL_*; 0 = off): the test's 'where does the HUD clip' views */
    int picmode;                      /* CL_NAVD_PIC_SAFE (default) / CL_NAVD_PIC_FULL: which region of the profile box pictures go in */
    int hudbox[4];                    /* the SAFE region x0 y0 x1 y1 in profile pixels (0,0,0,0 = the default: CL_NAVD_SAFE_PCT top-left) */
    int text_amber, text_coloured;    /* also set the street / distance / unit texts to the amber index (unproven call: opt-in) */
    int lim_cluster;                  /* the cluster's speed-limit rule (CL_NAVD_LIMCL_*; default SPEEDING) */
    int demo;                         /* 'Test Ahead HUD' running (every view shown, the cluster rule above does not apply) */
    int pic_key;                      /* what else the drawn picture depends on (arms, lanes, bar) */
    int shown;                        /* our nav drawing may be up */
    int had;                          /* the last view was not empty */
    char street[CL_TEXT_MAX + 1], dist[8], unit[4];   /* drawn texts */
    enum cl_navd_shape shape; int angle, pic_drawn; unsigned long long pic_ms;
    int blink_on; unsigned long long blink_ms;
    /* camera cover */
    int cam_ep; unsigned cam_m; int covering, cover_done; unsigned long long cover_ms, after_ms;
    unsigned covers, refusals;        /* counters for the log / tests */
    int shown_changed;
} cl_navd;

/* (first car test) on the 6WA cluster (HUD off) the profile box (70,20)-(170,120) is cut
   off right of x ~85 units; on the windscreen HUD only its top-left ~40 x 45 units show. When the car answers ImageGetSize (cl_hud.h:
   120 x 72 = HUD, 176 x 126 = cluster) the picture fills that image instead; without an answer the default is the region that shows on BOTH: SAFE = the
   top-left CL_NAVD_SAFE_PCT % of the box (40 x 40 px on 6WA; small on the cluster). hudbox[] = x0 y0 x1 y1 (profile
   pixels) moves / sizes it once the calibration views are filmed; picmode CL_NAVD_PIC_FULL = the whole box scaled into its left 85 %
   (cluster-only cars / HUD off). */
#define CL_NAVD_PIC_SAFE 0
#define CL_NAVD_PIC_FULL 1
#define CL_NAVD_SAFE_PCT 40
#define CL_NAVD_SAFE_H_PCT 45   /* (second car test: the HUD ruler showed ~35-40 wide, ~50 tall) the HUD box is 40 % wide x 45 % tall */
#define CL_NAVD_FULL_PCT 85
#define CL_NAVD_CAL_A 1   /* frame + arrow on the whole box (100 %) */
#define CL_NAVD_CAL_B 2   /* 60 %, top left */
#define CL_NAVD_CAL_C 3   /* 40 %, top left */
#define CL_NAVD_CAL_D 4   /* 40 %, left, middle height */
#define CL_NAVD_CAL_RULER 5 /* whole box: frame + ticks every 10 units */
/* the picture region in profile pixels for the current mode / view: top left *x,*y, side *sz (pictures are 0..100 squares) */
void cl_navd_region(const cl_navd *n, int *x, int *y, int *sz);
void cl_navd_region2(const cl_navd *n, int *x, int *y, int *sx, int *sy);   /* the HUD box is not square (40 x 45 %) */

/* on the cluster (picture image 176 x 126, cl_hud.picsize CL_PIC_CLUSTER, or no size answer yet) the plain speed-limit sign is NOT shown on
   its own; only turns, cameras, reports, convoy talking and SPEEDING (the blinking sign + speed) are, and with nothing else our frame
   is cleared (the clear path) so BMW's line comes back. The windscreen HUD (120 x 72) keeps the sign up all the time.
   lim_cluster = CL_NAVD_LIMCL_SPEEDING (default) / ALWAYS (the sign on its own on the cluster too) / OFF (never a limit
   sign on the cluster, not even speeding). */
#define CL_NAVD_LIMCL_SPEEDING 0
#define CL_NAVD_LIMCL_ALWAYS 1
#define CL_NAVD_LIMCL_OFF 2
int cl_navd_on_cluster(const cl_navd *n);   /* 1 = the picture goes to the cluster (or the size is not known yet) */
/* 1 = this view is not shown here (the cluster rule above) */
int cl_navd_hidden(const cl_navd *n, const struct cl_nav_view *v);

void cl_navd_init(cl_navd *n, cl_hud *s);
/* call every tick with the current view (kind CLN_NONE = nothing to show). Returns 1 while the nav layer owns the drawing
   (the show sign must not draw then), 0 when it has nothing to show. */
int cl_navd_tick(cl_navd *n, const struct cl_nav_view *v, unsigned long long now);
/* exit: clear if shown and nobody else draws */
void cl_navd_shutdown(cl_navd *n, unsigned long long now);
/* texts-only on / off (removes our picture when it goes on) */
void cl_navd_textonly(cl_navd *n, int on, unsigned long long now);

#endif
