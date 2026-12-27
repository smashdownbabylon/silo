/* SILO screen glue: the instances the overlay can show, their snapshots (silo_ui.h's view), the BOTTOM PANEL's timing,
 * and a finger on a lane (a position the audio thread takes at its next block). The overlay is silo_overlay.c, the
 * drawing silo_ui.c. Copyright (c) 2026 helmz.stu, MIT License. */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include "silo.h"
#include "silo_ui.h"
#include "silo_overlay.h"
#include "silo_display.h"
#include "silo_mod.h"
#include "silo_uist.h"
#include <sys/stat.h>

_Static_assert(UI_COLS == WAVE_COLS && UI_SHOW == SHOW_N && NGROUP == 4, "the view's sizes are the engine's");

int silo_host_screen;

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec * 1e-9; }

static float bits_f(int b) { float f; memcpy(&f, &b, sizeof f); return f; }
static int f_bits(float f) { int b; memcpy(&b, &f, sizeof b); return b; }

/* ---------------------------------------------------------------- the screen's own state (S5; the overlay thread's) */
static void say(struct silo_uist *u, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void say(struct silo_uist *u, const char *fmt, ...) {
    va_list a; va_start(a, fmt); vsnprintf(u->msg, sizeof u->msg, fmt, a); va_end(a);
    u->msg_t = now_s();
    silo_log("screen: %s", u->msg);
}
static void users_scan(silo_t *e, struct silo_uist *u) { if (!u->u_scanned) { user_names(e, u->uhas, u->uname); u->u_scanned = 1; } }

/* mod maps: the MOTION settings (routings, LFOs, envelopes) as a set, 8 factory and NMAPU user ones (<user>/Maps/mNNN.silomap).
 * From SILO v0.15, changed to go through ui_set and the screen's state. */
static int is_map(int i) { return (i >= P_MSRC1 && i <= P_E2R) || i == P_L1RND || i == P_L2RND; }
_Static_assert(P_E2R > P_MSRC1 && P_MVIEW > P_E2R, "the map parameters run from msrc1 to e2r");
static void map_path(const silo_t *e, int slot, char *p, size_t n) { snprintf(p, n, "%s/Maps/m%03d.silomap", e->user_dir, slot); }
static int map_routings(const float *val) {
    int n = 0;
    for (int s = 0; s < NMOD; s++) if (val[P_MSRC1 + s] >= 0.5f && val[P_MDST1 + s] >= 0.5f && val[P_MAMT1 + s] != 0.0f) n++;
    return n;
}
static void map_apply(silo_t *e, struct silo_uist *u, const float *nv, int keep_undo) {
    if (keep_undo) { for (int i = 0; i < NP; i++) if (is_map(i)) u->map_undo[i] = e->val[i]; u->map_undo_ok = 1; }
    for (int i = 0; i < NP; i++) if (is_map(i) && nv[i] != e->val[i]) ui_set(e, i, nv[i]);
}
static void map_defaults(float *nv) { for (int i = 0; i < NP; i++) if (is_map(i)) nv[i] = param_default(i); }
static void map_load_factory(silo_t *e, struct silo_uist *u, int n) {
    if (n < 0 || n >= MAP_NFACTORY) return;
    float nv[NP]; map_defaults(nv);
    for (const map_set_t *m = MAP_FACT_SET[n]; m->p >= 0; m++) nv[m->p] = clampf(m->v, PARAMS[m->p].min, PARAMS[m->p].max);
    map_apply(e, u, nv, 1);
    u->map_cur = n;
    say(u, "MAP F%d  %s", n + 1, MAP_FACT_NAME[n]);
}
static int map_read(const silo_t *e, int slot, float *nv) {
    char p[PATH_N + 32], line[160];
    map_path(e, slot, p, sizeof p);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    map_defaults(nv);
    while (fgets(line, sizeof line, f)) {
        char key[32]; float v;
        if (sscanf(line, "%31s %f", key, &v) != 2 || !isfinite(v)) continue;
        for (int i = 0; i < NP; i++) if (is_map(i) && !strcmp(key, PARAMS[i].key)) { nv[i] = clampf(v, PARAMS[i].min, PARAMS[i].max); break; }
    }
    fclose(f);
    return 1;
}
static void map_scan(silo_t *e, struct silo_uist *u) {
    float nv[NP];
    for (int s = 1; s <= NMAPU; s++) u->map_nr[s] = map_read(e, s, nv) ? (signed char)map_routings(nv) : -1;
    u->map_scanned = 1;
}
static void map_load_user(silo_t *e, struct silo_uist *u, int slot) {
    float nv[NP];
    if (!map_read(e, slot, nv)) { say(u, "U%02d IS EMPTY", slot); return; }
    map_apply(e, u, nv, 1);
    u->map_cur = 100 + slot;
    say(u, "MAP U%02d LOADED", slot);
}
static void map_save_user(silo_t *e, struct silo_uist *u, int slot) {
    char p[PATH_N + 32];
    mkdir(e->user_dir, 0755);
    snprintf(p, sizeof p, "%s/Maps", e->user_dir); mkdir(p, 0755);
    map_path(e, slot, p, sizeof p);
    FILE *f = fopen(p, "w");
    if (!f) { say(u, "MAP SAVE FAILED (U%02d)", slot); return; }
    fprintf(f, "# SILO mod map %d\n", slot);
    for (int i = 0; i < NP; i++) if (is_map(i)) fprintf(f, "%s %.6f\n", PARAMS[i].key, e->val[i]);
    int ok = !ferror(f);
    if (fclose(f) || !ok) { say(u, "MAP SAVE FAILED (U%02d)", slot); return; }
    u->map_nr[slot] = (signed char)map_routings(e->val);
    u->map_cur = 100 + slot;
    say(u, "MAP SAVED AS U%02d", slot);
}
static void map_undo(silo_t *e, struct silo_uist *u) {
    if (!u->map_undo_ok) { say(u, "NO MAP TO UNDO"); return; }
    float nv[NP]; memcpy(nv, u->map_undo, sizeof nv);
    map_apply(e, u, nv, 1);   /* the undone set becomes the next undo: UNDO again redoes */
    u->map_cur = -1;
    say(u, "MAP UNDONE (UNDO AGAIN TO REDO)");
}

/* the keyboard opens on the user slot the sound came from (replacing it), else the first free one, with the sound's name */
static void kb_open(silo_t *e, struct silo_uist *u) {
    users_scan(e, u);
    int sl = 0;
    if (e->user_active) sl = stepped(e->val[P_USER], 1, NUSER);
    for (int k = 1; k <= NUSER && !sl; k++) if (!u->uhas[k]) sl = k;
    if (!sl) sl = NUSER;
    const char *nm = strstr(e->preset_status, "  ");
    snprintf(u->kb_text, sizeof u->kb_text, "%.24s", nm && e->user_active ? nm + 2 : nm && strncmp(nm + 2, "INIT PAD", 8) ? nm + 2 : "");
    u->kb_slot = sl; u->kb_shift = 0; u->kb_hot = -1; u->kb_open = 1;
    silo_log("screen: keyboard, save user preset, slot %d", sl);
}
static void kb_key(silo_t *e, struct silo_uist *u, int k) {
    int x, y, w, h, c;
    if (!ui_kb_key(k, &x, &y, &w, &h, &c)) return;
    size_t n = strlen(u->kb_text);
    if (c >= 32) {
        char ch = (char)c;
        if (u->kb_shift && ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        if (n < 24) { u->kb_text[n] = ch; u->kb_text[n + 1] = 0; }
    } else if (c == UI_KB_SHIFT) u->kb_shift = !u->kb_shift;
    else if (c == UI_KB_DEL) { if (n) u->kb_text[n - 1] = 0; }
    else if (c == UI_KB_SPACE) { if (n && n < 24 && u->kb_text[n - 1] != ' ') { u->kb_text[n] = ' '; u->kb_text[n + 1] = 0; } }
    else if (c == UI_KB_PREV) u->kb_slot = u->kb_slot <= 1 ? NUSER : u->kb_slot - 1;
    else if (c == UI_KB_NEXT) u->kb_slot = u->kb_slot >= NUSER ? 1 : u->kb_slot + 1;
    else if (c == UI_KB_CANCEL) { u->kb_open = 0; silo_log("screen: keyboard cancelled"); }
    else if (c == UI_KB_SAVE) {
        char nm[28];
        snprintf(nm, sizeof nm, "%s", u->kb_text);
        size_t l = strlen(nm);
        while (l && nm[l - 1] == ' ') nm[--l] = 0;
        if (!l) snprintf(nm, sizeof nm, "USER %d", u->kb_slot);
        u->kb_open = 0;
        preset_save(e, u->kb_slot, nm);
        u->u_scanned = 0;   /* the list reads the slots again */
    }
}

/* the function pages' parts of the view */
static float norm_of_(int i, float v) { float s = PARAMS[i].max - PARAMS[i].min; return s > 0 ? clampf((v - PARAMS[i].min) / s, 0, 1) : 0; }
static void fill_fn(silo_t *e, silo_view_t *v) {
    ui_fn_t *f = &v->fn;
    struct silo_uist *u = e->uist;
    memset(f, 0, sizeof *f);
    f->br_open = -1; f->mo_pick = -1; f->kb_hot = -1;
    if (!u) return;
    int kind = ui_page_kind(v->page);
    if (u->kb_open) {
        users_scan(e, u);
        f->kb_open = 1; f->kb_shift = u->kb_shift; f->kb_hot = u->kb_hot;
        snprintf(f->kb_text, sizeof f->kb_text, "%s", u->kb_text);
        snprintf(f->kb_title, sizeof f->kb_title, "SAVE USER PRESET");
        if (u->uhas[u->kb_slot]) snprintf(f->kb_info, sizeof f->kb_info, "U%03d REPLACES %s", u->kb_slot, u->uname[u->kb_slot]);
        else snprintf(f->kb_info, sizeof f->kb_info, "U%03d (EMPTY SLOT)", u->kb_slot);
        return;
    }
    if (kind == UK_SAMPLES && u->br_open >= 0) {
        browse_rows_t r;
        browse_rows(e, u->br_open, -1, &r);
        f->br_open = u->br_open; f->br_sel = r.sel >= 0 && r.sel < 4 ? r.sel : -1;
        snprintf(f->br_title, sizeof f->br_title, "%s", r.title);
        memcpy(f->br_row, r.row, sizeof f->br_row); memcpy(f->br_kind, r.kind, sizeof f->br_kind);
        v->sel = P_WAV1 + u->br_open;
    }
    if (kind == UK_PRESETS && u->pl_open) {
        int n = u->pl_bank ? NUSER : factory_count(e), sel = u->pl_bank ? stepped(e->val[P_USER], 1, NUSER) - 1 : stepped(e->val[P_PRESET], 0, n - 1);
        if (u->pl_bank) users_scan(e, u);
        if (sel != u->pl_seen) { u->pl_top = sel - 1; u->pl_seen = sel; }   /* the list follows the knob */
        if (u->pl_top > n - 4) u->pl_top = n - 4;
        if (u->pl_top < 0) u->pl_top = 0;
        f->pl_open = 1; f->pl_bank = u->pl_bank; f->pl_sel = sel - u->pl_top >= 0 && sel - u->pl_top < 4 ? sel - u->pl_top : -1;
        if (u->pl_bank) { int used = 0; for (int k = 1; k <= NUSER; k++) used += u->uhas[k]; snprintf(f->pl_title, sizeof f->pl_title, "USER PRESETS  %d of %d slots used", used, NUSER); }
        else snprintf(f->pl_title, sizeof f->pl_title, "FACTORY PRESETS  %d", n);
        for (int r = 0; r < 4 && u->pl_top + r < n; r++) {
            int k = u->pl_top + r;
            if (u->pl_bank) {
                f->pl_empty[r] = !u->uhas[k + 1];
                snprintf(f->pl_row[r], sizeof f->pl_row[r], "U%03d  %s", k + 1, u->uhas[k + 1] ? u->uname[k + 1] : "(empty)");
            } else { char nm[48]; factory_name(e, k, nm, sizeof nm); snprintf(f->pl_row[r], sizeof f->pl_row[r], "F%03d  %s", k + 1, nm); }
        }
    }
    if (kind == UK_SETTINGS) {
        static const char *const ph[3] = {"BOTTOM PANEL OFF: the lanes fill the page; MPC shows the Q-Link turned.",
                                          "BOTTOM PANEL AUTO: a Q-Link turn opens the page's 16 cards for a few seconds.",
                                          "BOTTOM PANEL ALWAYS: the 16 cards stay in the bottom half."};
        snprintf(f->set_line[0], sizeof f->set_line[0], "%s", ph[stepped(e->val[P_PANEL], 0, 2)]);
        if (e->val[P_DIAG] < 0.5f) snprintf(f->set_line[1], sizeof f->set_line[1], "DIAGNOSTIC LOG OFF: nothing is written. ON: these numbers go to silo.log once a second.");
        else snprintf(f->set_line[1], sizeof f->set_line[1], "AUDIO %.0f%% avg  %.0f%% peak   GRAINS %d   VOICES %d   THINNING %s", e->diag_load * 100.0f,
                      e->diag_peak * 100.0f, e->diag_grains, e->diag_voices, e->gov < 0.999f ? "ON" : "off");
        snprintf(f->set_line[2], sizeof f->set_line[2], "SAMPLES %s", e->samples_dir);
    }
    if (kind != UK_MOTION) return;
    int view = stepped(e->val[P_MVIEW], 0, 3);
    f->mo_view = view; f->mo_pick = u->mo_pick;
    if (view == 3 && !u->map_scanned) map_scan(e, u);
    if (u->mo_pick >= 0) {
        int slot = u->mo_pick >> 1, isd = u->mo_pick & 1;
        int cur = isd ? stepped(e->val[P_MDST1 + slot], 0, MOD_NDST - 1) : stepped(e->val[P_MSRC1 + slot], 0, MOD_NSRC - 1);
        snprintf(f->mo_title, sizeof f->mo_title, "SLOT %d %s", slot + 1, isd ? "DESTINATION" : "SOURCE");
        for (int i = 0; i < UI_PICK_N; i++) {
            int id = (isd ? MOD_DST_GRID : MOD_SRC_GRID)[i];
            if (id == -1) continue;
            snprintf(f->mo_opt[i], sizeof f->mo_opt[i], "%s", id < 0 ? "CANCEL" : isd ? MOD_DST_SHORT[id] : MOD_SRC_SHORT[id]);
            f->mo_opt_st[i] = id == cur ? 2 : 1;
        }
        return;
    }
    if (view == 1) {
        static const char *const rs[3] = {"SAME", "LAYERS", "NOTES"};
        for (int l = 0; l < 2; l++) {
            int rst = e->val[l ? P_L2RST : P_L1RST] >= 0.5f, rnd = stepped(e->val[l ? P_L2RND : P_L1RND], 0, 2);
            snprintf(f->mo_tog[l * 2], sizeof f->mo_tog[0], "%d RESTART %s", l + 1, rst ? "ON" : "OFF"); f->mo_tog_on[l * 2] = (unsigned char)rst;
            snprintf(f->mo_tog[l * 2 + 1], sizeof f->mo_tog[0], "%d RANDOM %s", l + 1, rs[rnd]); f->mo_tog_on[l * 2 + 1] = rnd > 0;
            f->mo_lph[l] = mod_lfo_picture(e, l, f->mo_lw[l], 64);
            f->mo_lval[l] = e->lval[l];
        }
        f->mo_ntog = 4;
    } else if (view == 3) {
        snprintf(f->mo_tog[0], sizeof f->mo_tog[0], "FACTORY"); f->mo_tog_on[0] = u->map_bank == 0 && !u->map_saving;
        snprintf(f->mo_tog[1], sizeof f->mo_tog[1], "USER %d-%d", u->map_page * 8 + 1, u->map_page * 8 + 8); f->mo_tog_on[1] = u->map_bank == 1 && !u->map_saving;
        snprintf(f->mo_tog[2], sizeof f->mo_tog[2], "SAVE"); f->mo_tog_on[2] = (unsigned char)u->map_saving;
        snprintf(f->mo_tog[3], sizeof f->mo_tog[3], "UNDO");
        f->mo_ntog = 4;
    }
    if (view == 2) {   /* the envelopes, and the newest note's place on them */
        const voice_t *nv = NULL;
        for (int i = 0; i < NVOICE; i++) if (e->v[i].on && (!nv || e->v[i].order > nv->order)) nv = &e->v[i];
        for (int m = 0; m < 2; m++) {
            int b = m ? P_E2A : P_E1A;
            for (int j = 0; j < 4; j++) f->mo_adsr[m][j] = norm_of_(b + j, e->val[b + j]);
            f->mo_est[m] = nv ? nv->mst[m] : -1; f->mo_elev[m] = nv ? nv->menv[m] : 0;
        }
    }
    if (view == 0) snprintf(f->mo_band, sizeof f->mo_band, "TAP A SLOT'S LEFT HALF: SOURCE.  RIGHT HALF: DESTINATION.  Q-LINKS 9-16: AMOUNTS");
    else if (view == 3) {
        if (u->map_saving) snprintf(f->mo_band, sizeof f->mo_band, "SAVE: TAP A USER SLOT  (USER: NEXT 8)");
        else if (now_s() - u->msg_t < 4.0) snprintf(f->mo_band, sizeof f->mo_band, "%s", u->msg);
        else if (u->map_cur >= 100) snprintf(f->mo_band, sizeof f->mo_band, "MAP U%02d", u->map_cur - 100);
        else if (u->map_cur >= 0) snprintf(f->mo_band, sizeof f->mo_band, "MAP F%d  %s", u->map_cur + 1, MAP_FACT_NAME[u->map_cur]);
        else snprintf(f->mo_band, sizeof f->mo_band, "A MAP SETS ALL ROUTINGS, LFOS AND ENVELOPES AT ONCE");
    }
    for (int k = 0; k < 8; k++) {
        if (view == 3) {
            if (u->map_bank == 0) {
                snprintf(f->mo_top[k], sizeof f->mo_top[k], "F%d", k + 1);
                snprintf(f->mo_val[k], sizeof f->mo_val[k], "%s", MAP_FACT_NAME[k]);
                f->mo_lit[k] = u->map_cur == k && !u->map_saving ? 2 : 1;
            } else {
                int s = u->map_page * 8 + k + 1, nr = u->map_nr[s];
                snprintf(f->mo_top[k], sizeof f->mo_top[k], u->map_saving ? "SAVE TO U%02d" : "U%02d", s);
                if (nr < 0) snprintf(f->mo_val[k], sizeof f->mo_val[k], "EMPTY");
                else snprintf(f->mo_val[k], sizeof f->mo_val[k], "%d ROUTING%s", nr, nr == 1 ? "" : "S");
                f->mo_lit[k] = u->map_cur == 100 + s && !u->map_saving ? 2 : nr >= 0 || u->map_saving;
            }
            continue;
        }
        int t = mk_target(e, k);
        if (t < 0) continue;
        f->mo_bar[k] = 1; f->mo_lit[k] = 1;
        if (!display_text(e, t, e->val[t], f->mo_val[k], sizeof f->mo_val[k]))
            snprintf(f->mo_val[k], sizeof f->mo_val[k], PARAMS[t].int_display ? "%.0f" : "%.2f", e->val[t]);
        f->mo_norm[k] = norm_of_(t, e->val[t]);
        f->mo_bip[k] = PARAMS[t].min < 0 && PARAMS[t].max > 0;
        if (view == 0) {
            int src = stepped(e->val[P_MSRC1 + k], 0, MOD_NSRC - 1), dst = stepped(e->val[P_MDST1 + k], 0, MOD_NDST - 1);
            snprintf(f->mo_top[k], sizeof f->mo_top[k], "%d %s", k + 1, MOD_SRC_SHORT[src]);
            snprintf(f->mo_right[k], sizeof f->mo_right[k], "%s", MOD_DST_SHORT[dst]);
            f->mo_lit[k] = e->slot_on[k];
            f->mo_live_on[k] = e->slot_on[k]; f->mo_live[k] = e->slot_live[k];
        } else snprintf(f->mo_top[k], sizeof f->mo_top[k], "%s", PARAMS[t].name);
    }
}

/* ---------------------------------------------------------------- the view */

static const char *base_name(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }

/* everything but page, covered and panel (the overlay's), from instance e at time now */
void screen_view(silo_t *e, silo_view_t *v, int page) {
    memcpy(v->val, e->val, sizeof v->val);
    for (int k = 0; k < 16; k++) {
        int p = page >= 0 && page < SILO_NPAGES ? SILO_PAGE_KEYS[page][k] : -1;
        v->text[k][0] = 0; v->norm[k] = 0; v->bip[k] = 0;
        if (p < 0) continue;
        if (!display_text(e, p, e->val[p], v->text[k], sizeof v->text[k]))   /* no text of its own: the number, as MPC shows it */
            snprintf(v->text[k], sizeof v->text[k], PARAMS[p].int_display ? "%.0f" : "%.2f", e->val[p]);
        float lo = PARAMS[p].min, hi = PARAMS[p].max;
        v->norm[k] = hi > lo ? (e->val[p] - lo) / (hi - lo) : 0;
        v->bip[k] = (lo < 0 && hi > 0) || DISP[p].fmt == F_PAN;
    }
    v->sel = e->ui_param;
    snprintf(v->status, sizeof v->status, "%s", e->preset_status);
    for (int L = 0; L < NGROUP; L++) {
        ui_wave_t *w = &v->w[L];
        const sample_t *s = __atomic_load_n(&e->smp[L], __ATOMIC_ACQUIRE);
        if (s) {
            w->state = 2; w->secs = (float)s->n / SR;
            memcpy(w->mx, s->pk_mx, sizeof w->mx); memcpy(w->mn, s->pk_mn, sizeof w->mn); memcpy(w->hf, s->pk_hf, sizeof w->hf);
            snprintf(w->name, sizeof w->name, "%s", base_name(e->smp_path[L]));
        } else {
            w->secs = 0;
            if (__atomic_load_n(&e->req[L], __ATOMIC_ACQUIRE)) { w->state = 1; snprintf(w->name, sizeof w->name, "LOADING"); }
            else if (e->smp_missing[L]) { w->state = 1; snprintf(w->name, sizeof w->name, "MISSING SAMPLE"); }
            else { w->state = 0; w->name[0] = 0; }
        }
        int n = e->show_n[L]; if (n < 0) n = 0; if (n > SHOW_N) n = SHOW_N;
        v->show_n[L] = n;
        memcpy(v->show_pos[L], e->show_pos[L], sizeof v->show_pos[L]); memcpy(v->show_start[L], e->show_start[L], sizeof v->show_start[L]);
        memcpy(v->show_end[L], e->show_end[L], sizeof v->show_end[L]); memcpy(v->show_prog[L], e->show_prog[L], sizeof v->show_prog[L]);
        /* the grains' envelope: GRAIN ENV MODE's table (WINDOW, the group's ENV, or the SHAPE picked) */
        const float *tab = e->win;
        int mode = stepped(e->val[P_GEMODE1 + L], 0, 2);
        if (mode == 1) tab = e->gwin[L];
        else if (mode == 2) tab = g_shape[stepped(e->val[P_GSEL1 + L], 0, NSHAPE - 1)];
        float pk = 1e-6f;
        for (int j = 0; j < UI_WIN; j++) { v->env[L][j] = tab[j * WIN_N / (UI_WIN - 1)]; if (v->env[L][j] > pk) pk = v->env[L][j]; }
        for (int j = 0; j < UI_WIN; j++) v->env[L][j] = clampf(v->env[L][j] / pk, 0, 1);
        /* where grains play: they start within SPREAD / 4 of the position and run one grain length (at its pitch) forward,
         * back, or either way (GRAIN DIRECTION); none drawn in SCAN */
        float ms = size_ms(e->val[P_SIZE1 + L]), st = e->val[P_PITCH1 + L];
        v->lane_ms[L] = ms; v->lane_st[L] = st;
        float pos = e->val[P_POS1 + L], sp = e->val[P_SPRD1 + L] * 0.25f;
        float len = s && s->n > 0 ? ms * 0.001f * SR * exp2f(st / 12.0f) / (float)s->n : 0.0f;
        int dir = stepped(e->val[P_GDIR1 + L], 0, 2);
        float lo = pos - sp - (dir != 0 ? len : 0), hi = pos + sp + (dir != 1 ? len : 0);
        if (stepped(e->val[P_GMODE1 + L], 0, 2) == 1) { lo = 1; hi = 0; }
        else { lo = clampf(lo, 0, 1); hi = clampf(hi, 0, 1); }
        v->area_lo[L] = lo; v->area_hi[L] = hi;
    }
    fill_fn(e, v);
    if (e->uist && now_s() - e->uist->msg_t < 3.0 && e->uist->msg[0]) snprintf(v->status, sizeof v->status, "%s", e->uist->msg);
}

/* ---------------------------------------------------------------- lanes (audio thread) */

void screen_take(silo_t *e) {
    for (int L = 0; L < NGROUP; L++) {
        int b = __atomic_exchange_n(&e->lane_req[L], -1, __ATOMIC_ACQ_REL);
        if (b == -1) continue;
        int i = P_POS1 + L;
        e->val[i] = clampf(bits_f(b), 0, 1);
        e->dirty[i] = 1; e->changed = 1;   /* the host's knob follows (mpc_engine_changed) */
    }
    /* values set from the screen (ui_set), in order */
    int h = __atomic_load_n(&e->uq_head, __ATOMIC_ACQUIRE), tl = e->uq_tail;
    for (; tl != h; tl = (tl + 1) % UQ_N) {
        int i = e->uq_p[tl];
        if (i < 0 || i >= NP) continue;
        e->val[i] = clampf(e->uq_v[tl], PARAMS[i].min, PARAMS[i].max);
        core_settings_changed(e, i);
        e->dirty[i] = 1; e->changed = 1;
    }
    __atomic_store_n(&e->uq_tail, tl, __ATOMIC_RELEASE);
    mk_sync(e, 0);
}
/* any thread but the audio thread; a full queue drops the value (128 waiting: the audio has stopped) */
void ui_set(silo_t *e, int p, float v) {
    if (p < 0 || p >= NP || !isfinite(v)) return;
    pthread_mutex_lock(&e->uq_lk);
    int h = e->uq_head, n = (h + 1) % UQ_N;
    if (n != __atomic_load_n(&e->uq_tail, __ATOMIC_ACQUIRE)) {
        e->uq_p[h] = (short)p; e->uq_v[h] = v;
        __atomic_store_n(&e->uq_head, n, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&e->uq_lk);
}

/* ---------------------------------------------------------------- the instances (Linux: the overlay) */

static pthread_mutex_t g_reg = PTHREAD_MUTEX_INITIALIZER;
static silo_t *g_list, *g_cur, *g_want;
static char g_dir[PATH_N];

static const silo_view_t *g_lastv;   /* the overlay's view, last filled (touch reads it: same thread) */
static int hook_snapshot(void *pv) {
    silo_view_t *v = pv;
    static double last_t; static float panel; static silo_t *last;
    double t = now_s();
    pthread_mutex_lock(&g_reg);
    silo_t *w = __atomic_exchange_n(&g_want, NULL, __ATOMIC_ACQ_REL);
    if (w && w != g_cur) for (silo_t *i = g_list; i; i = i->ui_next) if (i == w) { silo_log("screen: shows instance %p (edited)", (void *)w); g_cur = w; }
    silo_t *e = g_cur;
    float want = 0;
    int fnp = 0;
    if (e) {
        if (e->uist && e->uist->kb_open && ui_page_kind(v->page) != UK_PRESETS) e->uist->kb_open = 0;   /* another tab: the keyboard goes */
        screen_view(e, v, v->page);
        int mode = stepped(e->val[P_PANEL], 0, 2), on_page = 0;
        for (int k = 0; k < 16; k++) on_page |= v->page >= 0 && SILO_PAGE_KEYS[v->page][k] == e->ui_param && e->ui_param >= 0;
        want = mode == 2 ? 1.0f : mode == 1 ? (float)(on_page && t - e->ui_t < UI_HOLD) : 0.0f;
        fnp = ui_page_kind(v->page) != UK_NONE;   /* MOTION, SAMPLES, PRESETS, SETTINGS: always open */
        if (fnp) want = 1.0f;
        if (e != last) { panel = want; last = e; }
    }
    pthread_mutex_unlock(&g_reg);
    if (!e) return 0;
    float step = (float)((t - last_t) / UI_SLIDE); last_t = t;
    if (step > 1 || step < 0) step = 1;
    if (fnp) panel = 1.0f;
    panel = want > panel ? (panel + step > want ? want : panel + step) : (panel - step < want ? want : panel - step);
    v->panel = panel * panel * (3.0f - 2.0f * panel);   /* eased */
    g_lastv = v;
    return 1;
}

/* ---------------------------------------------------------------- touch (the overlay thread, g_reg held) */
static void select_param(silo_t *e, int p) { if (p >= 0 && p < NP) { e->ui_param = p; e->ui_t = now_s(); } }
static void act(silo_t *e, struct silo_uist *u, const silo_view_t *v, int a, int arg) {
    int kind = ui_page_kind(v->page);
    switch (a) {
    case UA_CARD:
        if (kind == UK_SAMPLES && arg >= P_WAV1 && arg <= P_WAV4) { u->br_open = arg - P_WAV1; browse_open(e, u->br_open); }
        else if (kind == UK_PRESETS && (arg == P_PRESET || arg == P_USER)) { u->pl_open = 1; u->pl_bank = arg == P_USER; u->pl_seen = -999; }
        break;
    case UA_SET:
        if (arg == P_DIAG) ui_set(e, P_DIAG, e->val[P_DIAG] >= 0.5f ? 0.0f : 1.0f);
        else if (arg == P_PANEL) ui_set(e, P_PANEL, (float)((stepped(e->val[P_PANEL], 0, 2) + 1) % 3));   /* OFF, AUTO, ALWAYS */
        break;
    case UA_BR_ROW: case UA_BR_BTN: {
        int L = u->br_open, n, sel = browse_sel(e, L, &n);
        if (L < 0) break;
        browse_rows_t r; browse_rows(e, L, -1, &r);
        int top = sel - r.sel, kd = r.sel >= 0 && r.sel < 4 ? r.kind[r.sel] : 0;
        if (a == UA_BR_ROW) {
            int k = top + arg;
            if (k >= n) break;
            if (k == sel) browse_enter(e, L);   /* a second tap: into the folder, or the file loads now */
            else browse_select(e, L, k);        /* a file loads once it has been chosen for a moment */
        } else if (arg == 0) browse_up(e, L);
        else if (arg == 1) { if (kd >= 2) browse_enter(e, L); }
        else if (arg == 2) { if (kd == 1) { browse_enter(e, L); u->br_open = -1; } }
        else u->br_open = -1;
        break;
    }
    case UA_PL_ROW: {
        int k = u->pl_top + arg;
        if (u->pl_bank == 0) { if (k < factory_count(e)) { ui_set(e, P_PRESET, (float)k); preset_request(e, 1, k); } }
        else if (k < NUSER) { ui_set(e, P_USER, (float)(k + 1)); if (u->uhas[k + 1]) preset_request(e, 2, k + 1); }
        u->pl_seen = k;   /* the list stays where it is */
        break;
    }
    case UA_PL_BTN:
        if (arg < 2) { u->pl_bank = arg; u->pl_seen = -999; }
        else if (arg == 2) u->pl_top -= 4;
        else if (arg == 3) u->pl_top += 4;
        else u->pl_open = 0;
        break;
    case UA_SAVE: kb_open(e, u); break;
    case UA_KB: kb_key(e, u, arg); break;
    case UA_MO_VIEW:
        ui_set(e, P_MVIEW, (float)arg);
        u->mo_pick = -1; u->map_saving = 0;
        if (arg == 3) u->map_scanned = 0;
        break;
    case UA_MO_TOG:
        if (v->fn.mo_view == 1) {
            int l = arg >> 1, p = (arg & 1) ? (l ? P_L2RND : P_L1RND) : (l ? P_L2RST : P_L1RST);
            ui_set(e, p, (arg & 1) ? (float)((stepped(e->val[p], 0, 2) + 1) % 3) : e->val[p] >= 0.5f ? 0.0f : 1.0f);
        } else if (v->fn.mo_view == 3) {
            if (arg == 0) { u->map_bank = 0; u->map_saving = 0; }
            else if (arg == 1) { if (u->map_bank == 1 || u->map_saving) u->map_page = (u->map_page + 1) % (NMAPU / 8); u->map_bank = 1; u->map_saving = 0; }
            else if (arg == 2) { u->map_saving = !u->map_saving; if (u->map_saving) u->map_bank = 1; }
            else { u->map_saving = 0; map_undo(e, u); }
        }
        break;
    case UA_MO_CELL: {
        int k = arg >> 1, view = v->fn.mo_view;
        if (view == 0) { u->mo_pick = arg; select_param(e, P_MK1 + k); }
        else if (view == 3) {
            int slot = u->map_page * 8 + k + 1;
            if (u->map_saving) { map_save_user(e, u, slot); u->map_saving = 0; }
            else if (u->map_bank == 0) map_load_factory(e, u, k);
            else map_load_user(e, u, slot);
        } else {
            int tg = mk_target(e, k);
            select_param(e, P_MK1 + k);
            if (tg == P_L1SHAPE || tg == P_L2SHAPE) ui_set(e, tg, (float)((stepped(e->val[tg], 0, LFO_NSHAPE - 1) + 1) % LFO_NSHAPE));   /* a tap: the next shape */
            else if (tg == P_L1SYNC || tg == P_L2SYNC) ui_set(e, tg, (float)((stepped(e->val[tg], 0, 2) + 1) % 3));   /* FREE, TEMPO, LOCK */
        }
        break;
    }
    case UA_MO_PICK: {
        int slot = u->mo_pick >> 1, isd = u->mo_pick & 1, id = (isd ? MOD_DST_GRID : MOD_SRC_GRID)[arg];
        if (id == -1) break;
        if (id >= 0) { ui_set(e, (isd ? P_MDST1 : P_MSRC1) + slot, (float)id); silo_log("screen: slot %d %s %s", slot + 1, isd ? "destination" : "source", isd ? MOD_DST_NAME[id] : MOD_SRC_NAME[id]); }
        u->mo_pick = -1;
        break;
    }
    }
}
/* a finger: on a lane it moves that group's position until it lifts; anything else acts when the finger lifts on what it went down on
 * (a card is selected at once, as MPC focuses its control). The keyboard takes every touch. */
static void touch_on(silo_t *e, const silo_view_t *v, int kind, int x, int y, int in) {
    struct silo_uist *u = e->uist;
    int arg;
    if (kind == OV_T_DOWN) {
        u->lane = -1; u->t_act = UA_NONE;
        float pos;
        int L = in && !v->fn.kb_open ? ui_lane_hit(x, y, v->panel, &pos) : -1;
        if (L >= 0) { u->lane = L; __atomic_store_n(&e->lane_req[L], f_bits(pos), __ATOMIC_RELEASE); }
        else if (in) {
            u->t_act = ui_hit(v, x, y, &arg); u->t_arg = arg;
            if (u->t_act == UA_CARD || u->t_act == UA_SET) select_param(e, arg);
            if (u->t_act == UA_KB) u->kb_hot = arg;
        }
    } else if (kind == OV_T_MOVE) {
        if (u->lane >= 0) {
            int lx, ly, lw, lh; ui_lane_rect(u->lane, v->panel, &lx, &ly, &lw, &lh);
            float pos = (float)(x - lx) / (float)(lw - 1);
            __atomic_store_n(&e->lane_req[u->lane], f_bits(pos < 0 ? 0 : pos > 1 ? 1 : pos), __ATOMIC_RELEASE);
        } else if (u->t_act == UA_KB) u->kb_hot = ui_hit(v, x, y, &arg) == UA_KB ? arg : -1;
    } else {
        int a = u->t_act;
        if (u->lane < 0 && a != UA_NONE && in && ui_hit(v, x, y, &arg) == a && arg == u->t_arg) act(e, u, v, a, arg);
        u->lane = -1; u->t_act = UA_NONE; u->kb_hot = -1;
    }
}
static void hook_touch(int kind, int x, int y, int in) {
    pthread_mutex_lock(&g_reg);
    if (g_cur && g_cur->uist && g_lastv) touch_on(g_cur, g_lastv, kind, x, y, in);
    pthread_mutex_unlock(&g_reg);
}
/* tests and offline tools: a tap at page pixel x, y on instance e, as view v (screen_view's) shows it */
void screen_tap(silo_t *e, const silo_view_t *v, int x, int y) {
    if (!e->uist) return;
    touch_on(e, v, OV_T_DOWN, x, y, 1);
    touch_on(e, v, OV_T_UP, x, y, 1);
}
static void hook_log(const char *msg) { silo_log("%s", msg); silo_log_flush(); }   /* the overlay thread: written at once */
static const char *hook_dir(void) { return g_dir; }   /* set once, before the overlay starts */
static const ov_hooks_t HOOKS = { hook_snapshot, hook_touch, hook_log, hook_dir };

void screen_add(silo_t *e) {
    for (int L = 0; L < NGROUP; L++) e->lane_req[L] = -1;
    e->ui_param = -1;
    e->uist = calloc(1, sizeof *e->uist);   /* the screen's own state (offline tools draw from it too) */
    if (e->uist) { e->uist->br_open = -1; e->uist->mo_pick = -1; e->uist->map_cur = -1; e->uist->kb_hot = -1; e->uist->lane = -1; }
    if (silo_host_screen || getenv("SILO_NO_SCREEN")) return;   /* the MPC Sample's page; tests and offline tools */
    e->ui_quiet = now_s() + 2.0;   /* MPC sets a new instance up (and makes short-lived ones): that doesn't select it */
    pthread_mutex_lock(&g_reg);
    e->ui_next = g_list; g_list = e;
    if (!g_cur) g_cur = e;   /* a new instance is shown only when there is none: the one being edited stays (screen_touched) */
    if (!*g_dir) snprintf(g_dir, sizeof g_dir, "%s", e->plugin_dir);
    pthread_mutex_unlock(&g_reg);
    ov_start(&HOOKS);
}
void screen_remove(silo_t *e) {
    pthread_mutex_lock(&g_reg);
    int mine = 0;
    for (silo_t **pp = &g_list; *pp; pp = (silo_t **)&(*pp)->ui_next) if (*pp == e) { *pp = e->ui_next; mine = 1; break; }
    if (g_cur == e) { g_cur = g_list; if (g_cur) silo_log("screen: shows instance %p (the shown one went)", (void *)g_cur); }
    silo_t *x = e; __atomic_compare_exchange_n(&g_want, &x, NULL, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    int empty = !g_list;
    if (g_lastv && !g_cur) g_lastv = NULL;
    free(e->uist); e->uist = NULL;   /* the overlay thread reads it only under g_reg, through g_cur */
    pthread_mutex_unlock(&g_reg);
    if (mine && empty) ov_stop();   /* outside g_reg: the thread may be waiting for it */
}
void screen_touched(silo_t *e, int param) {
    double t = now_s();
    if (t < e->ui_quiet) return;
    e->ui_param = param; e->ui_t = t;
    __atomic_store_n(&g_want, e, __ATOMIC_RELEASE);
}
void screen_quiet(silo_t *e) { e->ui_quiet = now_s() + 1.5; }
