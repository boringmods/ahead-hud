/* cl_hud.h - the HUDTerminal call layer (MOST FBlock 0x82, instance 00) used by the Ahead HUD nav layer (cl_navd.c).
 *
 * Transport-free: time comes in as milliseconds, every HUDTerminal call goes out through cl_send_fn, and every 82/00 message that
 * reaches the head unit's MOST client comes back in through cl_hud_report(). On a BMW NBT EVO the send function is a DSI client
 * (src/most/); on a host it is a trace printer (src/render/hud_dump.c) or a test capture (src/test/navd_test.c).
 *
 * What it guarantees:
 *  - only the calls in cl_payload_ok() ever leave (text, visibility, fill colour, polygon, remove-all, buffer swap), shape-checked;
 *  - every call we send is remembered for CL_COPY_MS, so the cluster's answers to our own calls are never mistaken for another client;
 *  - any 82/00 drawing traffic that is NOT ours (BMW navigation, CarPlay instrument-cluster guidance, anything else) = "foreign":
 *    the nav layer steps aside (cl_navd.h has the exact rules), and the first CL_YIELD_MS after the terminal comes up are watch-only;
 *  - the cluster refusing one of our calls (ErrorAck) = quiet: nothing more is drawn this run.
 *
 * HUDTerminal function numbers, byte layouts and per-cluster handle numbers are protocol facts observed on real cars.
 */
#ifndef CL_HUD_H
#define CL_HUD_H

#include <stddef.h>
#include <stdint.h>

#define CL_FB 0x82
#define CL_INST 0x00
/* HUDTerminal functions */
#define CL_CREATE      0x200
#define CL_SET_VIS     0x204
#define CL_SWITCH_VIS  0x20E
#define CL_TEXT        0x210
#define CL_LINE_W      0x219
#define CL_FILL        0x21B
#define CL_POLY        0x21D
#define CL_CIRCLE      0x21E
#define CL_REMOVE_ALL  0x220
#define CL_FRAME_ADD   0x22B
#define CL_CIRCLE_D    0xC09
#define CL_IMG_SIZE    0xC04   /* ImageGetSize (read-only): its answer on the picture handle tells HUD (120 x 72) from cluster (176 x 126) */
/* MOST op types */
#define CL_OP_START_RESULT_ACK 0x6
#define CL_OP_STATUS 0xC
#define CL_OP_RESULT_ACK 0xD
#define CL_OP_ERROR_ACK 0xF

#define CL_YIELD_MS 5000u      /* someone else drew in the last 5 s = we draw nothing */
#define CL_BLINK_MS 800u       /* blink phase: picture buffers swapped at most this often */
#define CL_COPY_MS 1500u       /* an answer to one of our calls can arrive twice: treated as ours for this long */
#define CL_TEXT_MAX 22u        /* windscreen HUD font: 22 characters (the field takes 32) */
#define CL_MAX_CALLS_STEP 24u  /* never more calls than this in one drawing step */

/* one cluster family's handles */
typedef struct {
    const char *name;
    uint16_t frame, street, dist, unit, pic_a, pic_b;
    uint16_t box_x0, box_y0, box_x1, box_y1;   /* the picture box our drawings are fitted into */
    int utf16;                                 /* text bytes: 1 = UTF-16BE (6WA), 0 = one byte (6WB) */
    int proven;                                /* 1 = this profile has drawn on a real car */
} cl_profile;

extern const cl_profile cl_profiles[];
const cl_profile *cl_profile_find(const char *name);   /* "6wa" | "6wb" | "f25"; NULL = unknown */

typedef int (*cl_send_fn)(void *u, uint16_t fkt, const uint8_t *p, size_t n);   /* 0 = sent */
typedef void (*cl_log_fn)(void *u, const char *line);

enum cl_state { CL_IDLE = 0, CL_REFUSED = 2 };

typedef struct {
    cl_send_fn send; cl_log_fn log; void *u;
    cl_profile prof;            /* the handles in use (a copy: handles learnt from another client change it) */
    int prof_learnt;
    int term_up;                /* the 82/00 terminal is there */
    unsigned long long term_up_ms;
    enum cl_state st;
    unsigned long long foreign_ms; int foreign_seen;
    struct { uint16_t fkt, h; unsigned long long t; int used; } recent[64]; unsigned rn;
    unsigned sent, errors, foreign, refused_calls;
    unsigned long long retry_ms; /* a draw that could not be sent: next try not before this */
    /* ImageGetSize on the picture handle answers ResultAck: handle, width, height (16-bit BE). Measured on a real F80 (6WA):
       HUD on = 120 x 72, HUD off (cluster) = 176 x 126; the terminal goes and comes back when the HUD is switched on / off. */
    int picsize;                /* CL_PIC_AUTO (the reported size, default) / CL_PIC_HUD / CL_PIC_CLUSTER (forced) */
    uint16_t img_w, img_h;      /* the picture image's reported size (0 = no answer yet) */
    int img_changed;            /* 1 when img_w / img_h changed: the caller sets cl_navd.pic_drawn = 0 (redraw) and clears this */
    unsigned long long img_ms;  /* last ImageGetSize sent */
    unsigned img_refused;       /* ImageGetSize refusals: logged once, not asked again after 3 */
} cl_hud;

#define CL_PIC_AUTO 0
#define CL_PIC_HUD 1
#define CL_PIC_CLUSTER 2
#define CL_IMG_HUD_W 120
#define CL_IMG_HUD_H 72
#define CL_IMG_CL_W 176
#define CL_IMG_CL_H 126
#define CL_IMG_ASK_MS 3000u     /* ImageGetSize on the picture handle this often while the terminal is up (one 2-byte read) */
#define CL_IMG_CL_MAXX 155       /* the cluster cuts pictures off right of ~x 155: fitted pictures stay left of it */
/* the picture region for the picture image's size (reported, or forced by picsize): top left *x,*y and the side *sz of the square the
   0..100 pictures are drawn in. HUD (height < 100): the full height, hard left (next to the distance, as the car's own navigation);
   cluster: the full height less 4 px, centred. Returns 0 when no size is known (Auto, no answer): the caller keeps the old box. */
int cl_hud_imgbox(const cl_hud *s, int *x, int *y, int *sz);
/* the picture image's size in use (forced by picsize, else reported); 0 = none known */
int cl_hud_imgdims(const cl_hud *s, int *w, int *h);
/* ask the picture handle's size when due (every CL_IMG_ASK_MS from 1 s after the terminal came up); cheap, read-only. Call every loop. */
void cl_hud_ask_size(cl_hud *s, unsigned long long now);
/* ImageGetSize on any handle, read-only (the answer is logged; a refusal never stops the drawing). 0 = sent. */
int cl_hud_imgsize(cl_hud *s, uint16_t h, unsigned long long now);

void cl_hud_init(cl_hud *s, const cl_profile *p, cl_send_fn send, cl_log_fn log, void *u);
void cl_hud_terminal(cl_hud *s, int up, unsigned long long now);
/* every 82/00 message that reaches us (answers to our calls and anyone else's traffic the MOST server passes on) */
void cl_hud_report(cl_hud *s, uint16_t fkt, uint8_t op, const uint8_t *p, size_t n, unsigned long long now);
int cl_hud_yielding(const cl_hud *s, unsigned long long now);

/* single calls for the nav layer; 0 = sent. Points are absolute HUD coordinates. */
int cl_hud_text(cl_hud *s, uint16_t h, const char *t, unsigned long long now);
int cl_hud_vis(cl_hud *s, uint16_t h, int on, unsigned long long now);
int cl_hud_remove(cl_hud *s, uint16_t h, unsigned long long now);
int cl_hud_fill(cl_hud *s, uint16_t h, uint8_t colour, unsigned long long now);
int cl_hud_swap(cl_hud *s, uint16_t hide, uint16_t show, unsigned long long now);
int cl_hud_poly(cl_hud *s, uint16_t pic, uint16_t item, const uint16_t *xy, unsigned np, unsigned long long now);

/* payload shape check: the only calls this layer may send (drawing calls + the read-only ImageGetSize) (the host test checks every captured call with it too) */
int cl_payload_ok(uint16_t fkt, const uint8_t *p, size_t n);

#endif
