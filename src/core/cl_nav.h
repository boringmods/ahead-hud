/* cl_nav - the Ahead HUD line parser and view (part of ahead-hud, MIT licence).
   Input = the phone's `BLA1 HUD ...` lines (PROTOCOL.md; js/hudlink.js makes them). Output = one view: the street text, distance + unit
   texts and which picture to draw (turn type / angle / side, a camera / zone sign, a report, someone talking, the speed limit).
   Transport-free and drawing-free: feed it lines and a millisecond clock, ask for the view.
   Priority: camera (zone, close, or no turn) > report ahead (nearer than the turn, turn not executing) > turn > speeding (LIM s=) > talking > speed limit.
   Talking never covers a turn, camera or report. Anything not refreshed for CL_NAV_STALE_MS is dropped (link lost = never a stale arrow
   or camera on the windscreen). Turn numbers are Apple's CPManeuverType values (0..53), used as plain numbers. */
#ifndef CL_NAV_H
#define CL_NAV_H

#define CL_NAV_STALE_MS 4000u

enum cl_nav_kind { CLN_NONE = 0, CLN_TURN, CLN_CAMERA, CLN_ZONE, CLN_LIMIT, CLN_ALERT, CLN_TALK };
/* (later, HUD2) live reports ahead (BLA1 HUD ALR <kind> <dist> <unit>) and a convoy member talking (BLA1 HUD TLK <name>) */
enum cl_nav_alert { CLA_NONE = 0, CLA_POLICE, CLA_HAZARD, CLA_CRASH, CLA_CLOSURE, CLA_TRAFFIC };
#define CL_NAV_ARMS 4    /* the junction's other roads (j=a,b,..: degrees, 0 = straight on, + right), drawn grey */
#define CL_NAV_LANES 6   /* lane row (l=..: one letter a lane, S/L/R = this lane's arrow, upper case = take it, lower = not) */
#define CL_NAV_NAME 14   /* talker name: "<name> talking" fits the 22-character street text */

struct cl_nav_state {
    int nav_on; unsigned nav_ms; int type, angle, has_angle, left_traffic; char state; char dist[8], unit[4], road[33];
    int narms, arms[CL_NAV_ARMS]; char lanes[CL_NAV_LANES + 1];   /* (optional NAV tokens j= / l=, see cl_nav_line) */
    int cam_on; unsigned cam_ms; char cam_kind[8]; int cam_limit; char cam_dist[8], cam_unit[4];
    int lim_on; unsigned lim_ms; int limit; char lim_unit[4];
    int lim_speed, over_on; unsigned over_ms; int over_speed;   /* (speeding) the LIM line's optional s=<speed>; the last time it was over */
    int alr_on; unsigned alr_ms; int alr_kind; char alr_dist[8], alr_unit[4];
    int tlk_on; unsigned tlk_ms; char tlk_name[CL_NAV_NAME + 1];
    unsigned bad;          /* lines refused (unknown verb / bad field) */
    /* 'BLA1 HUD SET c=<what> h=<what>' (HUD3). what = letters of CL_NAV_SHOW_LETTERS
       or '-' for nothing. Kept until the next SET (no stale timer); never cleared by CLR. No SET yet = nothing filtered (as before). */
    int show_set, show_c, show_h;
    int screen_hud;        /* set by the caller before cl_nav_view: 1 = the windscreen HUD is the screen drawn on, 0 = the cluster */
};
#define CL_NAV_SHOW_LETTERS "tlscrk"   /* t turns, l speed limit (beside turns + on its own), s blink the limit sign while speeding, c cameras, r reports, k convoy talking */
#define CL_NAV_SHOW_T 1
#define CL_NAV_SHOW_L 2
#define CL_NAV_SHOW_S 4
#define CL_NAV_SHOW_C 8
#define CL_NAV_SHOW_R 16
#define CL_NAV_SHOW_K 32
#define CL_NAV_SHOW_ALL 63

struct cl_nav_view {
    enum cl_nav_kind kind;
    int type, angle, has_angle, left_traffic;   /* CLN_TURN: the picture to draw */
    int limit;                                  /* CLN_CAMERA / CLN_LIMIT: the number in the circle (0 = none) */
    int alert;                                  /* CLN_ALERT: enum cl_nav_alert (the picture) */
    int blink;                                  /* close: turn in 'execute', or a camera at <= 200 m / 220 yd */
    char street[23], dist[8], unit[4];          /* the three guidance texts (6WA handles 2, 3, 4), plain ASCII */
    int narms, arms[CL_NAV_ARMS]; char lanes[CL_NAV_LANES + 1];   /* CLN_TURN, optional: grey side roads + lane row */
    int cam;                                    /* CLN_CAMERA: 0 fixed, 1 red light, 2 average speed section (the picture) */
    int speeding, speed;                        /* CLN_LIMIT: over the limit (the sign blinks, the speed in the distance text) */
};

/* LIM may carry ONE optional token after the unit, s=<speed 0..400> (the car's speed in the
   same unit). The phone sends it only while ITS over-limit rule says over (per-country
   tolerance), so the car's rule is simply speed > limit. Old cars ignore the token (the LIM parser never looked past the unit, and
   receivers pass the line as it is), so no new caps word is needed. Speeding stays on CL_NAV_OVER_HOLD_MS after the last over line
   (no flicker at the threshold: the cluster's own bottom line would come and go). */
#define CL_NAV_OVER_HOLD_MS 2000u

void cl_nav_init(struct cl_nav_state *s);
/* one line from the phone, with or without the trailing newline; 0 = taken, -1 = refused (state unchanged).
   NAV may carry two OPTIONAL tokens between the unit and the road name, in this order: j=<deg>[,<deg>..] (<= 4, -180..180: the
   junction's other roads) and l=<lanes> (1..6 of S L R s l r). Old phones never send them; a road name starting 'j=' / 'l=' is not
   possible from hudlink.js. A new phone must send them only to a car whose HELLO caps list HUD3. */
int cl_nav_line(struct cl_nav_state *s, const char *line, unsigned now_ms);
void cl_nav_view(struct cl_nav_state *s, unsigned now_ms, struct cl_nav_view *v);
/* metres for a distance text + unit (m, km, yd, mi), integer only */
unsigned cl_nav_metres(const char *dist, const char *unit);

#endif
