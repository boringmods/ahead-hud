/* nav_test.c - host test for cl_nav. Build + run: ./build.sh
   No arguments: unit checks. --lines: reads "<ms> <line>" from stdin and prints the view after each (tools/agree.js
   feeds it lines made by js/hudlink.js, so the phone side and the car side are proven to agree). */
#include "../core/cl_nav.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int fails, checks;
#define OK(c, msg) do { checks++; if (!(c)) { fails++; printf("FAIL %s (line %d)\n", msg, __LINE__); } } while (0)

static void show(struct cl_nav_state *s, unsigned now) {
    struct cl_nav_view v;
    cl_nav_view(s, now, &v);
    printf("%d|%d|%s|%d|%s|%s|%s|%d|%d\n", v.kind, v.type, v.has_angle ? "a" : "-", v.angle, v.street, v.dist, v.unit, v.blink, v.limit);
}

int main(int argc, char **argv) {
    struct cl_nav_state s; struct cl_nav_view v;
    if (argc > 1 && !strcmp(argv[1], "--lines")) {
        char b[256];
        cl_nav_init(&s);
        while (fgets(b, sizeof b, stdin)) {
            char *sp = strchr(b, ' '); unsigned t;
            if (!sp) continue;
            *sp = 0; t = (unsigned)strtoul(b, 0, 10);
            printf("%d ", cl_nav_line(&s, sp + 1, t));
            show(&s, t);
        }
        return 0;
    }
    cl_nav_init(&s);
    cl_nav_view(&s, 0, &v); OK(v.kind == CLN_NONE, "empty = nothing drawn");
    OK(cl_nav_line(&s, "BLA1 HUD NAV 29 90 L p 450 m Station Road\n", 1000) == 0, "NAV taken");
    cl_nav_view(&s, 1500, &v);
    OK(v.kind == CLN_TURN && v.type == 29 && v.angle == 90 && v.has_angle && v.left_traffic, "turn picture fields");
    OK(!strcmp(v.street, "Station Road") && !strcmp(v.dist, "450") && !strcmp(v.unit, "m") && !v.blink, "turn texts");
    OK(cl_nav_line(&s, "BLA1 HUD NAV 1 - R x 20 m A Very Long Road Name That Goes On And On", 1600) == 0, "long road taken");
    cl_nav_view(&s, 1600, &v); OK(strlen(v.street) <= 22 && !strncmp(v.street, "A Very Long Road Name", 21) && v.blink && !v.has_angle, "street cut to 22, execute blinks, no angle");
    /* refusals leave the state alone */
    OK(cl_nav_line(&s, "BLA1 HUD NAV 54 0 R c 1 m x", 1700) == -1, "type 54 refused");
    OK(cl_nav_line(&s, "BLA1 HUD NAV 1 200 R c 1 m x", 1700) == -1, "angle 200 refused");
    OK(cl_nav_line(&s, "BLA1 HUD NAV 1 0 Q c 1 m x", 1700) == -1, "side Q refused");
    OK(cl_nav_line(&s, "BLA1 HUD NAV 1 0 R c 1.2.3 m x", 1700) == -1, "bad distance refused");
    OK(cl_nav_line(&s, "BLA1 HUD NAV 1 0 R c 12 parsecs x", 1700) == -1, "bad unit refused");
    OK(cl_nav_line(&s, "BLA1 HUD CAM laser 50 300 m", 1700) == -1, "unknown camera kind refused");
    OK(cl_nav_line(&s, "BLA1 HUD BOOM", 1700) == -1 && cl_nav_line(&s, "HELLO", 1700) == -1, "unknown verb refused");
    OK(s.bad == 8, "bad counted");
    cl_nav_view(&s, 1700, &v); OK(v.type == 1, "state unchanged by refused lines");
    /* camera priority */
    OK(cl_nav_line(&s, "BLA1 HUD NAV 2 90 R i 1.2 km High St", 2000) == 0, "turn far");
    OK(cl_nav_line(&s, "BLA1 HUD CAM fixed 50 300 m", 2000) == 0, "camera 300 m");
    cl_nav_view(&s, 2100, &v); OK(v.kind == CLN_CAMERA && v.limit == 50 && !strcmp(v.street, "SPEED CAMERA") && !v.blink, "camera beats a far turn");
    cl_nav_line(&s, "BLA1 HUD CAM fixed 50 150 m", 2200);
    cl_nav_view(&s, 2200, &v); OK(v.blink, "camera <= 200 m blinks");
    cl_nav_line(&s, "BLA1 HUD NAV 2 90 R x 15 m High St", 2300);
    cl_nav_view(&s, 2300, &v); OK(v.kind == CLN_TURN, "a turn happening now beats a point camera");
    cl_nav_line(&s, "BLA1 HUD CAM zone 0 2 km", 2400);
    cl_nav_view(&s, 2400, &v); OK(v.kind == CLN_ZONE && !strcmp(v.street, "DANGER ZONE") && v.limit == 0, "zone: no limit, no exact point");
    cl_nav_line(&s, "BLA1 HUD CAM section 80 0.8 mi", 2500);
    cl_nav_line(&s, "BLA1 HUD NAV 2 90 R c 3 mi High St", 2500);
    cl_nav_view(&s, 2500, &v); OK(v.kind == CLN_TURN, "camera 0.8 mi (> 500 m) leaves the turn up");
    cl_nav_line(&s, "BLA1 HUD CAM red 0 300 yd", 2600);
    cl_nav_view(&s, 2600, &v); OK(v.kind == CLN_CAMERA && !strcmp(v.street, "RED LIGHT CAMERA"), "red light camera in yards");
    OK(cl_nav_line(&s, "BLA1 HUD CLR cam", 2700) == 0, "CLR cam");
    cl_nav_view(&s, 2700, &v); OK(v.kind == CLN_TURN, "turn back after the camera");
    /* stale = gone (link lost) */
    cl_nav_view(&s, 2500 + CL_NAV_STALE_MS + 1, &v); OK(v.kind == CLN_NONE, "stale turn dropped");
    /* speed limit is the last thing shown */
    OK(cl_nav_line(&s, "BLA1 HUD LIM 70 mph", 9000) == 0, "LIM taken");
    cl_nav_view(&s, 9000, &v); OK(v.kind == CLN_LIMIT && v.limit == 70 && !v.street[0] && !v.dist[0] && !v.unit[0], "limit view: the sign alone (no texts)");
    cl_nav_line(&s, "BLA1 HUD NAV 3 0 R c 2 km A1", 9100);
    cl_nav_view(&s, 9100, &v); OK(v.kind == CLN_TURN, "turn beats the limit");
    OK(cl_nav_line(&s, "BLA1 HUD CLR all", 9200) == 0, "CLR all");
    cl_nav_view(&s, 9200, &v); OK(v.kind == CLN_NONE, "all cleared");
    OK(cl_nav_line(&s, "BLA1 HUD NAV 3 0 R c 2 km Caf\xc3\xa9", 9300) == 0, "non-ASCII byte in road");
    cl_nav_view(&s, 9300, &v); OK(!strcmp(v.street, "Caf"), "non-ASCII bytes dropped, never sent to the cluster");
    /* (HUD2) reports ahead + convoy talking */
    cl_nav_init(&s);
    OK(cl_nav_line(&s, "BLA1 HUD ALR police 400 m", 20000) == 0, "ALR police taken");
    cl_nav_view(&s, 20000, &v); OK(v.kind == CLN_ALERT && v.alert == CLA_POLICE && !strcmp(v.street, "POLICE AHEAD") && !strcmp(v.dist, "400") && !strcmp(v.unit, "m") && !v.blink, "police ahead view");
    { static const char *const k[5] = { "police", "hazard", "crash", "closure", "traffic" }; static const char *const t[5] = { "POLICE AHEAD", "HAZARD AHEAD", "CRASH AHEAD", "ROAD CLOSED AHEAD", "TRAFFIC AHEAD" }; int i; char l[80];
      for (i = 0; i < 5; i++) { snprintf(l, sizeof l, "BLA1 HUD ALR %s 150 yd", k[i]); OK(cl_nav_line(&s, l, 20100) == 0, "every ALR kind taken");
        cl_nav_view(&s, 20100, &v); OK(v.kind == CLN_ALERT && v.alert == i + 1 && !strcmp(v.street, t[i]) && v.blink && !strcmp(v.unit, "yd"), "ALR kind text + blink <= 200 m"); } }
    OK(cl_nav_line(&s, "BLA1 HUD ALR ufo 400 m", 20200) == -1, "unknown report kind refused");
    OK(cl_nav_line(&s, "BLA1 HUD ALR police 400 furlong", 20200) == -1, "bad unit refused");
    OK(cl_nav_line(&s, "BLA1 HUD ALR police 400 m extra", 20200) == -1, "trailing words refused");
    OK(cl_nav_line(&s, "BLA1 HUD ALR police", 20200) == -1, "no distance refused");
    cl_nav_view(&s, 20200, &v); OK(v.kind == CLN_ALERT && v.alert == CLA_TRAFFIC, "refusals leave the report alone");
    /* priority with turns and cameras */
    cl_nav_line(&s, "BLA1 HUD ALR police 300 m", 20300); cl_nav_line(&s, "BLA1 HUD NAV 2 90 R p 800 m High St", 20300);
    cl_nav_view(&s, 20300, &v); OK(v.kind == CLN_ALERT, "report nearer than the turn: report");
    cl_nav_line(&s, "BLA1 HUD NAV 2 90 R p 200 m High St", 20400);
    cl_nav_view(&s, 20400, &v); OK(v.kind == CLN_TURN, "turn nearer than the report: turn");
    cl_nav_line(&s, "BLA1 HUD NAV 2 90 R x 400 m High St", 20500);
    cl_nav_view(&s, 20500, &v); OK(v.kind == CLN_TURN, "a turn happening now beats any report");
    cl_nav_line(&s, "BLA1 HUD NAV 2 90 R p 800 m High St", 20600); cl_nav_line(&s, "BLA1 HUD CAM fixed 30 450 m", 20600);
    cl_nav_view(&s, 20600, &v); OK(v.kind == CLN_CAMERA, "a close camera beats a report");
    cl_nav_line(&s, "BLA1 HUD CAM zone 0 2 km", 20650);
    cl_nav_view(&s, 20650, &v); OK(v.kind == CLN_ZONE, "a danger zone beats a report");
    OK(cl_nav_line(&s, "BLA1 HUD CLR cam", 20700) == 0 && cl_nav_line(&s, "BLA1 HUD CLR alr", 20700) == 0, "CLR cam / CLR alr");
    cl_nav_view(&s, 20700, &v); OK(v.kind == CLN_TURN, "report cleared: turn back");
    /* talking: lowest, never over a turn / camera / report, over the plain limit sign */
    OK(cl_nav_line(&s, "BLA1 HUD TLK Jonathan Smithers-Long", 20800) == 0, "TLK taken");
    cl_nav_view(&s, 20800, &v); OK(v.kind == CLN_TURN, "talking never covers a turn");
    cl_nav_line(&s, "BLA1 HUD CLR nav", 20900); cl_nav_line(&s, "BLA1 HUD LIM 30 mph", 20900);
    cl_nav_view(&s, 20900, &v); OK(v.kind == CLN_TALK && !strcmp(v.street, "Jonathan Smith talking") && strlen(v.street) <= 22 && !v.dist[0] && !v.unit[0], "talking over the limit sign, name cut to 14");
    cl_nav_line(&s, "BLA1 HUD ALR hazard 900 m", 21000);
    cl_nav_view(&s, 21000, &v); OK(v.kind == CLN_ALERT, "a report beats talking");
    cl_nav_line(&s, "BLA1 HUD CAM fixed 30 900 m", 21050); cl_nav_line(&s, "BLA1 HUD CLR alr", 21050);
    cl_nav_view(&s, 21050, &v); OK(v.kind == CLN_CAMERA, "a camera (no turn) beats talking");
    OK(cl_nav_line(&s, "BLA1 HUD CLR tlk", 21100) == 0 && cl_nav_line(&s, "BLA1 HUD CLR cam", 21100) == 0, "CLR tlk");
    cl_nav_view(&s, 21100, &v); OK(v.kind == CLN_LIMIT, "talking cleared: the limit back");
    OK(cl_nav_line(&s, "BLA1 HUD TLK ", 21200) == -1 && cl_nav_line(&s, "BLA1 HUD TLK \xc3\xa9\xc3\xa9", 21200) == -1, "empty / non-ASCII-only name refused");
    cl_nav_line(&s, "BLA1 HUD TLK Sam", 21300);
    cl_nav_view(&s, 21300 + CL_NAV_STALE_MS + 1, &v); OK(v.kind == CLN_NONE, "talking stale after 4 s (stopped talking / link lost)");
    cl_nav_line(&s, "BLA1 HUD ALR crash 1.2 km", 30000); cl_nav_line(&s, "BLA1 HUD TLK Sam", 30000);
    OK(cl_nav_line(&s, "BLA1 HUD CLR all", 30100) == 0, "CLR all");
    cl_nav_view(&s, 30100, &v); OK(v.kind == CLN_NONE, "CLR all clears reports and talking too");
    /* (speeding) LIM's optional s=<speed>; the sign blinks with the speed in the distance text; old lines unchanged */
    cl_nav_init(&s);
    OK(cl_nav_line(&s, "BLA1 HUD LIM 30 mph", 40000) == 0, "old LIM without s= still taken");
    cl_nav_view(&s, 40000, &v); OK(v.kind == CLN_LIMIT && !v.speeding && !v.blink && !v.dist[0], "old LIM: the plain sign, no blink, no texts");
    OK(cl_nav_line(&s, "BLA1 HUD LIM 30 mph s=38", 40100) == 0, "LIM with s= taken");
    cl_nav_view(&s, 40100, &v); OK(v.kind == CLN_LIMIT && v.speeding && v.blink && v.limit == 30 && v.speed == 38 && !v.dist[0] && !v.unit[0] && !v.street[0], "speeding: the sign blinks, no speed text (the car shows its own speed)");
    OK(cl_nav_line(&s, "BLA1 HUD LIM 100 kmh s=131", 40200) == 0, "km/h");
    cl_nav_view(&s, 40200, &v); OK(v.speeding && v.speed == 131 && !v.dist[0], "3-digit km/h: speeding, still no speed text");
    OK(cl_nav_line(&s, "BLA1 HUD LIM 30 mph s=3x", 40300) == -1 && cl_nav_line(&s, "BLA1 HUD LIM 30 mph s=999", 40300) == -1, "bad s= refused");
    cl_nav_line(&s, "BLA1 HUD LIM 30 mph s=38", 40900);
    OK(cl_nav_line(&s, "BLA1 HUD LIM 30 mph s=30", 41000) == 0, "at the limit (the phone only sends s= when its own rule says over)");
    cl_nav_view(&s, 41000, &v); OK(v.speeding && !v.dist[0], "held 2 s after the last over line (no flicker at the threshold)");
    cl_nav_view(&s, 41100 + CL_NAV_OVER_HOLD_MS, &v); OK(v.kind == CLN_LIMIT && !v.speeding && !v.blink && !v.dist[0], "back under: the plain sign again");
    cl_nav_line(&s, "BLA1 HUD LIM 30 mph s=38", 50000); cl_nav_line(&s, "BLA1 HUD LIM 40 mph", 50100);
    cl_nav_view(&s, 50100, &v); OK(!v.speeding && v.limit == 40, "a new higher limit and under it: no held speeding");
    cl_nav_line(&s, "BLA1 HUD LIM 30 mph s=38", 50200); cl_nav_line(&s, "BLA1 HUD NAV 2 90 L p 200 m Kings Road", 50200);
    cl_nav_view(&s, 50200, &v); OK(v.kind == CLN_TURN, "a turn beats speeding");
    cl_nav_line(&s, "BLA1 HUD CLR nav", 50300); cl_nav_line(&s, "BLA1 HUD TLK Sam", 50300);
    cl_nav_view(&s, 50300, &v); OK(v.kind == CLN_LIMIT && v.speeding, "speeding beats convoy talking");
    cl_nav_line(&s, "BLA1 HUD CLR lim", 50400); cl_nav_view(&s, 50400, &v); OK(v.kind == CLN_TALK, "CLR lim ends speeding");
    OK(cl_nav_line(&s, "BLA1 HUD LIM 30 mph x=1", 50500) == 0, "unknown extra token ignored (as before)");
    /* (HUD3 SET: tick boxes per screen) */
    cl_nav_init(&s);
    OK(cl_nav_line(&s, "BLA1 HUD SET c=tscrk h=tlscrk", 60000) == 0, "SET taken");
    OK(s.show_set && s.show_c == (CL_NAV_SHOW_ALL & ~CL_NAV_SHOW_L) && s.show_h == CL_NAV_SHOW_ALL, "SET masks");
    OK(cl_nav_line(&s, "BLA1 HUD SET c=- h=t", 60000) == 0 && s.show_c == 0 && s.show_h == CL_NAV_SHOW_T, "SET '-' = nothing");
    OK(cl_nav_line(&s, "BLA1 HUD SET c=tx h=t", 60000) == -1, "SET bad letter refused");
    OK(cl_nav_line(&s, "BLA1 HUD SET c=t", 60000) == -1, "SET needs both screens");
    OK(cl_nav_line(&s, "BLA1 HUD SET c=t c=t", 60000) == -1, "SET same screen twice refused");
    OK(cl_nav_line(&s, "BLA1 HUD SET c=t h=t x", 60000) == -1, "SET trailing word refused");
    OK(s.show_c == 0 && s.show_h == CL_NAV_SHOW_T, "a refused SET changes nothing");
    cl_nav_line(&s, "BLA1 HUD SET c=tscrk h=tlscrk", 60000);
    cl_nav_line(&s, "BLA1 HUD NAV 2 90 L p 200 m Kings Road", 60000); cl_nav_line(&s, "BLA1 HUD LIM 30 mph", 60000);
    s.screen_hud = 0; cl_nav_view(&s, 60000, &v); OK(v.kind == CLN_TURN && v.limit == 0, "cluster without l: the turn, no limit beside it");
    s.screen_hud = 1; cl_nav_view(&s, 60000, &v); OK(v.kind == CLN_TURN && v.limit == 30, "HUD with l: the limit beside the turn");
    cl_nav_line(&s, "BLA1 HUD CLR nav", 60100);
    s.screen_hud = 0; cl_nav_view(&s, 60100, &v); OK(v.kind == CLN_NONE, "cluster without l: no plain limit sign");
    s.screen_hud = 1; cl_nav_view(&s, 60100, &v); OK(v.kind == CLN_LIMIT, "HUD with l: the plain limit sign");
    cl_nav_line(&s, "BLA1 HUD LIM 30 mph s=38", 60200);
    s.screen_hud = 0; cl_nav_view(&s, 60200, &v); OK(v.kind == CLN_LIMIT && v.speeding, "cluster with s: speeding shows");
    cl_nav_line(&s, "BLA1 HUD SET c=t h=t", 60300);
    s.screen_hud = 0; cl_nav_view(&s, 60300, &v); OK(v.kind == CLN_NONE, "cluster without s: no speeding sign");
    cl_nav_line(&s, "BLA1 HUD CAM fixed 30 300 m", 60300); cl_nav_line(&s, "BLA1 HUD NAV 2 90 L p 200 m Kings Road", 60300);
    cl_nav_view(&s, 60300, &v); OK(v.kind == CLN_TURN, "without c: the camera gives way to the turn");
    cl_nav_line(&s, "BLA1 HUD SET c=tc h=t", 60400); cl_nav_view(&s, 60400, &v); OK(v.kind == CLN_CAMERA, "with c: the camera");
    cl_nav_line(&s, "BLA1 HUD ALR police 100 m", 60400); cl_nav_line(&s, "BLA1 HUD CLR cam", 60400);
    cl_nav_view(&s, 60400, &v); OK(v.kind == CLN_TURN, "without r: no report");
    cl_nav_line(&s, "BLA1 HUD CLR all", 60450); cl_nav_line(&s, "BLA1 HUD SET c=tlcrk h=tlcrk", 60450); cl_nav_line(&s, "BLA1 HUD LIM 70 mph s=75", 60450);
    s.screen_hud = 1; cl_nav_view(&s, 60450, &v); OK(v.kind == CLN_LIMIT && v.limit == 70 && !v.blink && !v.speeding, "blink unticked: speeding = the steady limit sign");
    cl_nav_line(&s, "BLA1 HUD SET c=tc h=t", 60460);
    cl_nav_line(&s, "BLA1 HUD CLR all", 60500); OK(s.show_set && s.show_c == (CL_NAV_SHOW_T | CL_NAV_SHOW_C), "CLR all keeps the SET");
    printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "OK", checks, fails);
    return fails ? 1 : 0;
}
