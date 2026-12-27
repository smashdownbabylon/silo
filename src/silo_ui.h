/* SILO screen: draws a page (1280 x 628) from a view, a snapshot of one instance taken by the overlay thread.
 * Every page: the four groups' lanes (waveform, grain area, position, the grains playing) and the page's 16 Q-Link
 * cards below them. BOTTOM PANEL: OFF = the lanes fill the page; AUTO = the cards show while a parameter of this page
 * changes (a few seconds); ALWAYS = the cards always show. Copyright (c) 2026 helmz.stu, MIT License. */
#pragma once
#include <stdint.h>
#include "silo_gfx.h"
#include "params.h"
#include "silo_params.h"

#define UI_W 1280
#define UI_H 628
#define UI_COLS 1280            /* waveform columns per lane (silo.h WAVE_COLS) */
#define UI_SHOW 24              /* grains shown per lane (silo.h SHOW_N) */
#define UI_WIN 64               /* points of a lane's grain envelope */
#define UI_HOLD 3.0             /* AUTO: seconds the cards stay after the last change */
#define UI_SLIDE 0.25           /* seconds the panel takes to open or close */

typedef struct {
    int state;                  /* 0 no sample, 1 loading or missing, 2 ready */
    float secs;                 /* the sample's length */
    uint8_t mx[UI_COLS], mn[UI_COLS], hf[UI_COLS];   /* peaks per column: 0..255 of full scale; hf: 0 low .. 255 bright */
    char name[64];              /* the file name, or why there is none */
} ui_wave_t;

/* S5: the function pages' own parts (MOTION, SAMPLES, PRESETS, SETTINGS keep their bottom half open) and the keyboard */
#define UI_PICK_C 10            /* the MOTION source / destination picker: 10 x 7 */
#define UI_PICK_N 70
typedef struct {
    /* SAMPLES: the list of group br_open (-1 closed) */
    int br_open, br_sel;        /* br_sel: the selection's row, -1 off the 4 shown */
    char br_title[96], br_row[4][96];
    unsigned char br_kind[4];   /* 0 none 1 file 2 folder 3 up 4 drive */
    /* PRESETS: the list (pl_open), bank 0 factory 1 user */
    int pl_open, pl_bank, pl_sel;
    char pl_title[48], pl_row[4][64];
    unsigned char pl_empty[4];
    /* SETTINGS */
    char set_line[3][96];
    /* MOTION: view 0 ROUTING 1 LFO 2 ENV 3 MAPS; pick -1, or slot * 2 + (0 source, 1 destination) */
    int mo_view, mo_pick;
    char mo_title[48], mo_band[96];
    char mo_opt[UI_PICK_N][16];
    unsigned char mo_opt_st[UI_PICK_N];   /* 0 empty 1 choice 2 the current one */
    char mo_tog[4][28];
    unsigned char mo_tog_on[4], mo_ntog;
    char mo_top[8][40], mo_right[8][24], mo_val[8][28];
    float mo_norm[8], mo_live[8];
    unsigned char mo_bip[8], mo_lit[8], mo_live_on[8], mo_bar[8];
    float mo_lw[2][64], mo_lph[2], mo_lval[2];          /* the LFOs over two cycles, where each is now */
    float mo_adsr[2][4], mo_elev[2]; int mo_est[2];     /* the envelopes: A D S R (0..1 of the picture), the newest note's level and stage */
    /* the keyboard (naming a user preset) */
    int kb_open, kb_shift, kb_hot;
    char kb_text[32], kb_title[48], kb_info[72];
} ui_fn_t;

typedef struct {
    float val[NP];              /* plain values */
    char text[16][40];          /* the page's 16 cards: value texts (the parameters' display) */
    float norm[16];             /* 0..1 */
    int bip[16];                /* bipolar (the bar grows from the middle) */
    int page, sel;              /* the tab shown; the selected parameter (-1 none) */
    ui_wave_t w[4];
    int show_n[4];
    float show_pos[4][UI_SHOW], show_start[4][UI_SHOW], show_end[4][UI_SHOW], show_prog[4][UI_SHOW];
    float env[4][UI_WIN];       /* each group's grain envelope (0..1) */
    float lane_ms[4], lane_st[4]; /* grain size (ms) and pitch (st) now, for the lane's label */
    float area_lo[4], area_hi[4]; /* where grains play, 0..1 of the sample; lo > hi: none (SCAN) */
    char status[72];            /* the preset in use */
    float panel;                /* 0 lanes fill the page .. 1 the cards show (the slide, eased) */
    int covered;                /* MPC draws over the page: no touch */
    ui_fn_t fn;
} silo_view_t;

typedef struct { int param, x, y, w, h; } ui_card_t;

/* the cards' rectangles at the panel's place (also the skin's touch areas: tools/gen_layout.c) */
int ui_cards(int page, ui_card_t *out);
int ui_card_hit(int page, int x, int y, float panel);     /* the parameter whose card holds page pixel x, y; -1 none */
/* the lane under page pixel x, y (-1 none) and its position 0..1 from x */
int ui_lane_hit(int x, int y, float panel, float *pos);
void ui_lane_rect(int L, float panel, int *x, int *y, int *w, int *h);
void ui_draw(g_canvas_t *c, const silo_view_t *v);

/* S5 */
enum { UK_NONE, UK_MOTION, UK_SAMPLES, UK_PRESETS, UK_SETTINGS };
int ui_page_kind(int page);     /* a function page keeps its bottom half open */
/* the keyboard's keys: k = 0.. ; 0 past the last. code: the character, or one of UI_KB_* */
enum { UI_KB_SHIFT = 1, UI_KB_DEL, UI_KB_SPACE, UI_KB_CANCEL, UI_KB_SAVE, UI_KB_PREV, UI_KB_NEXT };
int ui_kb_key(int k, int *x, int *y, int *w, int *h, int *code);
/* what a touch at page pixel x, y hits (lanes aside: ui_lane_hit); arg: which one */
enum { UA_NONE, UA_CARD, UA_KB, UA_BR_ROW, UA_BR_BTN, UA_PL_ROW, UA_PL_BTN, UA_SAVE, UA_SET, UA_MO_VIEW, UA_MO_TOG, UA_MO_CELL, UA_MO_PICK };
int ui_hit(const silo_view_t *v, int x, int y, int *arg);
#define UI_BR_BTNS 4            /* BACK OPEN LOAD DONE */
#define UI_PL_BTNS 5            /* FACTORY USER UP DOWN DONE */
