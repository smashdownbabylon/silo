/* SILO: the screen's own state per instance (silo_screen.c; the overlay thread's): open lists, the MOTION editor, mod maps, the
 * keyboard. In a header so the tests can look at it. Copyright (c) 2026 helmz.stu, MIT License. */
#pragma once
#include "silo.h"

struct silo_uist {
    int br_open;                          /* the group whose sample list is open, -1 none */
    int pl_open, pl_bank, pl_top, pl_seen;   /* the preset list: bank 0 factory 1 user; its first row; the selection it last followed */
    int mo_pick;                          /* the MOTION picker: slot * 2 + (0 source, 1 destination), -1 none */
    int map_bank, map_page, map_saving, map_cur, map_undo_ok, map_scanned;   /* map_cur: factory n, 100 + user slot, -1 */
    float map_undo[NP];
    signed char map_nr[NMAPU + 1];        /* routings in each user map, -1 empty */
    int kb_open, kb_shift, kb_hot, kb_slot;
    char kb_text[32];
    unsigned char uhas[NUSER + 1]; char uname[NUSER + 1][28]; int u_scanned;
    char msg[72]; double msg_t;           /* a short message (MAPS), shown for a few seconds */
    int t_act, t_arg, lane;               /* the finger: what it went down on */
};
