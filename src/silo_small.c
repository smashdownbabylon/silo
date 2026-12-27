/* SILO: the page on the MPC Sample. See silo_small.h. Copyright (c) 2026 helmz.stu, MIT License. */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "silo_small.h"
#include "silo_ui.h"
#include "silo_display.h"

void screen_view(silo_t *e, silo_view_t *v, int page);   /* silo_screen.c */

/* the look of the XL's screen (silo_ui.c) */
#define C_BG     G_RGB(0x1A2329)
#define C_LANE   G_RGB(0x27323A)
#define C_AXIS   G_RGB(0x3A4752)
#define C_INK    G_RGB(0xF0F0F0)
#define C_DIM    G_RGB(0x8C9BA8)
#define C_ACCENT G_RGB(0x2B8CFF)
#define C_CARD   G_RGB(0x1F2930)
#define C_CARD_HI G_RGB(0x26394C)
#define C_EDGE   G_RGB(0x33414C)
#define C_TRACK  G_RGB(0x121A20)
#define C_WARN   G_RGB(0xFFB454)
static const uint32_t GCOL[4] = { 0x2B8CFF, 0x3FC7F0, 0x93A6C2, 0xD2DAE2 };

/* ---------------------------------------------------------------- the groups of three */
enum { SEC_GROUP, SEC_PLAIN, SEC_LFO, SEC_ENV, SEC_PRESETS };
typedef struct { const char *title; short k[3]; } trio_t;
typedef struct { const char *name, *strip; int kind, arg; const trio_t *t; int n; } sec_t;
#define NO (-1)
#define G(L) static const trio_t T_G##L[] = { \
    { "GRAIN", { P_POS##L, P_SIZE##L, P_DENS##L } },     { "SOUND", { P_PITCH##L, P_LEVEL##L, P_PAN##L } }, \
    { "MOVE", { P_GMODE##L, P_SSPD##L, P_SPRD##L } },    { "PLAY", { P_GDIR##L, P_TONE##L, P_MUTE##L } }, \
    { "ENVELOPE", { P_ATK##L, P_DEC##L, P_SUS##L } },    { "RELEASE", { P_REL##L, NO, NO } }, \
    { "FILTER", { P_GFM##L, P_GFC##L, P_GFR##L } },      { "FILTER 2", { P_GFT##L, P_GFD##L, P_GFK##L } }, \
    { "SHAPE", { P_GEMODE##L, P_GSEL##L, P_GMORPH##L } },{ "GRAIN ENV", { P_GEA##L, P_GED##L, P_GES##L } }, \
    { "GRAIN ENV 2", { P_GER##L, P_GECRV##L, NO } },     { "ALGO", { P_GALG##L, P_GRATE##L, P_GASPD##L } }, \
    { "ALGO 2", { P_GALEN##L, NO, NO } } };
G(1) G(2) G(3) G(4)
static const trio_t T_MAIN[] = { { "MAIN", { P_VOL, P_WIDTH, P_BEND } }, { "GRAINS", { P_JITT, P_REV, P_SHAPE } }, { "FADES", { P_GXF, P_SXF, P_GASTEPS } } };
static const trio_t T_FILT[] = { { "FILTER", { P_CUT, P_RES, P_DRIVE } }, { "FILTER 2", { P_FMODEL, P_FTYPE, P_FKEY } } };
static const trio_t T_DLY[] = { { "DELAY", { P_DTIME, P_DFB, P_DMIX } }, { "DELAY 2", { P_DSYNC, P_DMODE, P_DTONE } }, { "DELAY 3", { P_DMOD, P_DLOW, NO } } };
static const trio_t T_VERB[] = { { "REVERB", { P_VSIZE, P_VDAMP, P_VMIX } }, { "REVERB 2", { P_VTYPE, P_VPRE, P_VFRZ } }, { "REVERB 3", { P_VLOW, P_VMOD, NO } } };
#define R(n) { "ROUTE " #n, { P_MSRC##n, P_MDST##n, P_MAMT##n } }
static const trio_t T_ROUTE[] = { R(1), R(2), R(3), R(4), R(5), R(6), R(7), R(8) };
#define LF(n) static const trio_t T_L##n[] = { { "LFO " #n, { P_L##n##RATE, P_L##n##SHAPE, P_L##n##OFF } }, { "LFO " #n " MODE", { P_L##n##SYNC, P_L##n##RST, P_L##n##RND } } };
LF(1) LF(2)
#define EV(n) static const trio_t T_E##n[] = { { "ENV " #n, { P_E##n##A, P_E##n##D, P_E##n##S } }, { "ENV " #n " REL", { P_E##n##R, NO, NO } } };
EV(1) EV(2)
static const trio_t T_PRE[] = { { "PRESETS", { NO, NO, NO } } };
#define S(nm, st, kd, a, t) { nm, st, kd, a, t, (int)(sizeof t / sizeof t[0]) }
static const sec_t SEC[] = {   /* the wheel's order: what works on everything, then the groups one by one */
    S("", "", SEC_PLAIN, 0, T_MAIN), S("", "FILTER ", SEC_PLAIN, 0, T_FILT), S("", "DELAY ", SEC_PLAIN, 0, T_DLY), S("", "REVERB ", SEC_PLAIN, 0, T_VERB),
    S("", "", SEC_PLAIN, 0, T_ROUTE), S("", "LFO 1 ", SEC_LFO, 0, T_L1), S("", "LFO 2 ", SEC_LFO, 1, T_L2), S("", "ENV 1 ", SEC_ENV, 0, T_E1), S("", "ENV 2 ", SEC_ENV, 1, T_E2),
    S("G1", "GROUP ", SEC_GROUP, 0, T_G1), S("G2", "GROUP ", SEC_GROUP, 1, T_G2), S("G3", "GROUP ", SEC_GROUP, 2, T_G3), S("G4", "GROUP ", SEC_GROUP, 3, T_G4),
    S("", "", SEC_PRESETS, 0, T_PRE),
};
#undef S
#undef R
#undef G
#define NSEC ((int)(sizeof SEC / sizeof SEC[0]))

#define ROW_H 18
#define TOP_H 18
#define BOT_H 18
enum { V_PAGE, V_SAMPLES, V_PRESETS };
struct small {
    silo_t *e;
    void (*set)(void *, int, float); void *ctx;
    int sec, trio, sel;
    int view, top;
    /* presets: the factory ones, then the user slots in use */
    int psel, pn; short pslot[NFAC + 1 + NUSER];      /* 0 = factory n (its place in the list), else the user slot */
    unsigned char has[NUSER + 1]; char uname[NUSER + 1][28];
    int menu, msel, over, saving; char line[3][48], newname[28], msg[32];
    /* what the picture showed */
    int dirty, shown_busy; float shown[NP]; const sample_t *shown_smp[NGROUP]; char shown_status[72]; int shown_req;
    int16_t shown_pots[3]; uint8_t shown_live[3]; int shown_bsel, shown_bn;
    silo_view_t v;
};

static void go(small_t *s, int sec, int t);
small_t *small_new(silo_t *e, void (*set)(void *, int, float), void *ctx) {
    small_t *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->e = e; s->set = set; s->ctx = ctx; go(s, 0, 0);
    return s;
}
void small_free(small_t *s) { free(s); }

static const trio_t *trio(const small_t *s) { return &SEC[s->sec].t[s->trio]; }
int small_param(const small_t *s, int k) { return s->view != V_PAGE || k < 0 || k > 2 ? -1 : trio(s)->k[k]; }
void small_touched(small_t *s, int p) {
    for (int k = 0; k < 3; k++) if (p >= 0 && small_param(s, k) == p && s->sel != p) { s->sel = p; s->dirty = 1; }
}
static int busy(const silo_t *e) {   /* notes or grains on: the lanes move */
    int n = e->diag_voices;
    for (int L = 0; L < NGROUP; L++) n += e->show_n[L];
    return n > 0;
}
int small_moving(const small_t *s) { return s->view == V_PAGE && (busy(s->e) || SEC[s->sec].kind == SEC_LFO); }

static void go(small_t *s, int sec, int t) { s->sec = sec; s->trio = t; s->sel = SEC[sec].t[t].k[0]; s->dirty = 1; }
static void go_trio(small_t *s, int by) {   /* the groups of three in a row; it stays at either end */
    int sec = s->sec, t = s->trio;
    for (; by > 0; by--) if (t + 1 < SEC[sec].n) t++; else if (sec + 1 < NSEC) { sec++; t = 0; } else break;
    for (; by < 0; by++) if (t > 0) t--; else if (sec > 0) { sec--; t = SEC[sec].n - 1; } else break;
    if (sec != s->sec || t != s->trio) go(s, sec, t);
}
/* one step: an option or whole number, else a hundredth */
static void nudge(small_t *s, int by) {
    int i = s->sel;
    if (i < 0) return;
    const param_t *q = &PARAMS[i];
    float st = q->nopts || q->int_display || DISP[i].nlab || DISP[i].fmt == F_MUTE ? 1.0f : (q->max - q->min) / 100.0f;
    s->set(s->ctx, i, clampf(s->e->val[i] + (float)by * st, q->min, q->max));
}

/* ---------------------------------------------------------------- presets */
static void pre_scan(small_t *s) {
    user_names(s->e, s->has, s->uname);
    s->pn = 0;
    for (int i = 0; i < factory_count(s->e) && i <= NFAC; i++) s->pslot[s->pn++] = 0;
    for (int k = 1; k <= NUSER; k++) if (s->has[k]) s->pslot[s->pn++] = (short)k;
}
static int pre_current(const small_t *s) {   /* the one loaded */
    if (!s->e->user_active) return stepped(s->e->val[P_PRESET], 0, factory_count(s->e) - 1);
    int u = stepped(s->e->val[P_USER], 1, NUSER);
    for (int i = 0; i < s->pn; i++) if (s->pslot[i] == u) return i;
    return 0;
}
static void pre_open(small_t *s) { pre_scan(s); s->view = V_PRESETS; s->menu = 0; s->msg[0] = 0; s->top = 0; s->psel = pre_current(s); }
/* a new preset's name: the loaded one's without its number, and the first number not taken */
static void new_name(small_t *s) {
    const char *nm = strstr(s->e->preset_status, "  ");
    char base[28]; snprintf(base, sizeof base, "%.20s", nm ? nm + 2 : "SILO");
    size_t l = strlen(base);
    size_t d = l; while (d && base[d - 1] >= '0' && base[d - 1] <= '9') d--;
    if (d < l && d > 1 && base[d - 1] == ' ') base[d - 1] = 0;
    for (int n = 2; n <= NUSER + 1; n++) {
        snprintf(s->newname, sizeof s->newname, "%.20s %d", base, n);
        int taken = 0;
        for (int k = 1; k <= NUSER; k++) taken |= s->has[k] && !strcmp(s->uname[k], s->newname);
        if (!taken) return;
    }
}
static void menu_open(small_t *s) {
    int u = stepped(s->e->val[P_USER], 1, NUSER);
    s->menu = 0; s->msel = 0; s->over = s->e->user_active && s->has[u] ? u : 0;
    if (s->over) snprintf(s->line[s->menu++], sizeof s->line[0], "OVER %s", s->uname[u]);
    new_name(s);
    snprintf(s->line[s->menu++], sizeof s->line[0], "NEW: %s", s->newname);
    snprintf(s->line[s->menu++], sizeof s->line[0], "CANCEL");
}
static void save(small_t *s, int slot, const char *name) {
    char nm[28]; snprintf(nm, sizeof nm, "%s", name);
    s->e->save_result = 0; s->saving = 1; snprintf(s->msg, sizeof s->msg, "SAVING");
    preset_save(s->e, slot, nm);
}
static int in_presets(small_t *s, int kind, int v, int shift) {
    if (s->menu) {
        if (kind == SMALL_WHEEL) { s->msel += v; if (s->msel < 0) s->msel = 0; if (s->msel >= s->menu) s->msel = s->menu - 1; }
        else if (kind == SMALL_PUSH) {
            int what = s->msel + !s->over;   /* 0 over, 1 new, 2 cancel */
            s->menu = 0;
            if (what == 0) save(s, s->over, s->uname[s->over]); else if (what == 1) save(s, -1, s->newname);
        } else s->menu = 0;
        return 1;
    }
    if (kind == SMALL_WHEEL) { long k = (long)s->psel + (long)v * (shift ? 10 : 1); s->psel = k < 0 ? 0 : k >= s->pn ? s->pn - 1 : (int)k; if (!s->saving) s->msg[0] = 0; }
    else if (kind == SMALL_PUSH) { int u = s->pslot[s->psel]; preset_request(s->e, u ? 2 : 1, u ? u : s->psel); }   /* the list stays, to try the next one */
    else if (v < 0) { if (!s->saving) menu_open(s); }
    else s->view = V_PAGE;
    return 1;
}

/* ---------------------------------------------------------------- samples: SILO's own lists (silo_browse.c) */
static int in_samples(small_t *s, int kind, int v, int shift) {
    int L = SEC[s->sec].arg, n, sel = browse_sel(s->e, L, &n);
    if (kind == SMALL_WHEEL) { long k = (long)sel + (long)v * (shift ? 10 : 1); browse_select(s->e, L, k < 0 ? 0 : k >= n ? n - 1 : (int)k); }   /* rested on, a file loads */
    else if (kind == SMALL_PUSH) browse_enter(s->e, L);
    else if (v < 0) browse_up(s->e, L);
    else s->view = V_PAGE;
    return 1;
}

int small_input(small_t *s, int kind, int v, int shift) {
    s->dirty = 1;
    if (s->view == V_PRESETS) return in_presets(s, kind, v, shift);
    if (s->view == V_SAMPLES) return in_samples(s, kind, v, shift);
    if (kind == SMALL_WHEEL) { if (shift) nudge(s, v); else go_trio(s, v); }
    else if (kind == SMALL_STEP) { int to = s->sec + (v > 0 ? 1 : -1); if (to >= 0 && to < NSEC) go(s, to, 0); else if (to < 0 && s->trio) go(s, 0, 0); }
    else if (SEC[s->sec].kind == SEC_GROUP) { s->view = V_SAMPLES; s->top = 0; browse_open(s->e, SEC[s->sec].arg); }
    else pre_open(s);
    return 1;
}

/* ---------------------------------------------------------------- drawing */
static void value_text(silo_t *e, int p, char *b, int n) {
    if (!display_text(e, p, e->val[p], b, n)) snprintf(b, (size_t)n, PARAMS[p].int_display ? "%.0f" : "%.2f", e->val[p]);
}
static void label_text(const small_t *s, int p, char *b, int n) {
    const sec_t *q = &SEC[s->sec];
    const char *nm = PARAMS[p].name; size_t l = strlen(q->strip);
    if (l && !strncmp(nm, q->strip, l) && nm[l]) nm += l;
    if (q->kind == SEC_GROUP && !strncmp(nm, "GRAIN ", 6)) nm += 6;
    if (p >= P_SPRD1 && p <= P_SPRD4) nm += 9;   /* POSITION SPREAD */
    if (p == P_WIDTH) nm = "WIDTH"; else if (p == P_BEND) nm = "BEND RANGE"; else if (p == P_REV) nm = "REVERSE";
    snprintf(b, (size_t)n, "%s", nm);
    l = strlen(b);
    if ((q->kind == SEC_GROUP || q->t == T_ROUTE) && l > 2 && b[l - 2] == ' ') b[l - 2] = 0;   /* its number is in the title */
}
static void card(small_t *s, g_canvas_t *c, int k, int x, int y, int w, int h, const int16_t *pots, const uint8_t *live) {
    int p = trio(s)->k[k];
    if (p < 0) { g_rrect_stroke(c, x + 0.5f, y + 0.5f, w - 1, h - 1, 3, 1, C_EDGE); return; }
    int sel = p == s->sel;
    g_rrect(c, x, y, w, h, 3, sel ? C_CARD_HI : C_CARD);
    g_rrect_stroke(c, x + 0.5f, y + 0.5f, w - 1, h - 1, 3, 1, sel ? C_ACCENT : C_EDGE);
    char b[48];
    label_text(s, p, b, sizeof b);
    g_text(c, &F_TINY, x + 5, y + 14, b, sel ? C_ACCENT : C_DIM, G_LEFT, w - 8);
    value_text(s->e, p, b, sizeof b);
    const silo_font_t *f = g_text_w(&F_VAL, b) <= w - 8 ? &F_VAL : &F_TINY;
    g_text(c, f, x + 5, y + 34, b, C_INK, G_LEFT, w - 8);
    float lo = PARAMS[p].min, hi = PARAMS[p].max, n = hi > lo ? clampf((s->e->val[p] - lo) / (hi - lo), 0, 1) : 0;
    int bx = x + 5, bw = w - 10, by = y + h - 7;
    g_fill(c, bx, by, bw, 3, C_TRACK);
    if ((lo < 0 && hi > 0) || DISP[p].fmt == F_PAN) {
        int m = bx + bw / 2, a = bx + (int)lrintf(n * (float)bw);
        g_fill(c, m < a ? m : a, by, abs(a - m) + 1, 3, C_ACCENT);
    } else g_fill(c, bx, by, (int)lrintf(n * (float)bw), 3, C_ACCENT);
    if (pots[k] >= 0 && !live[k]) g_fill(c, bx + (int)((float)(bw - 2) * pots[k] / 127.0f), by - 2, 2, 7, C_WARN);   /* the pot has yet to reach the value */
}
static uint32_t wave_col(int hf, float br) {
    float t = (float)hf / 255.0f, r = clampf((0x1F + (255 - 0x1F) * t) * br, 0, 255), g = clampf((0x6E + (255 - 0x6E) * t) * br, 0, 255), b = clampf(255 * br, 0, 255);
    return 0xFF000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
}
/* a grain: its envelope standing on base, as on the XL; the line has only as many pieces as its width can show */
static void grain(g_canvas_t *c, const float *env, float x0, float x1, float base, float hh, uint32_t fill, uint32_t edge) {
    float w = x1 - x0; int yb = (int)lrintf(base);
    for (int x = (int)ceilf(x0); x <= (int)floorf(x1); x++) {
        float f = (w > 0 ? clampf(((float)x + 0.5f - x0) / w, 0, 1) : 0) * (UI_WIN - 1);
        int j = (int)f; if (j > UI_WIN - 2) j = UI_WIN - 2;
        int yi = (int)lrintf(base - (env[j] + (env[j + 1] - env[j]) * (f - (float)j)) * hh);
        if (yb > yi) g_fill(c, x, yi, 1, yb - yi, fill);
    }
    int n = (int)(w * 0.5f); n = n < 6 ? 6 : n > UI_WIN - 1 ? UI_WIN - 1 : n;
    float lx = x0, ly = base;
    for (int i = 1; i <= n; i++) {
        float nx = x0 + w * (float)i / (float)n, ny = base - env[i * (UI_WIN - 1) / n] * hh;
        g_line(c, lx, ly, nx, ny, 1.2f, edge);
        lx = nx; ly = ny;
    }
}
static void lane(g_canvas_t *c, const silo_view_t *v, int L, int y, int h, int hot) {
    const int W = c->w, x = 2, w = W - 4;
    const ui_wave_t *wv = &v->w[L];
    uint32_t gc = G_RGB(GCOL[L]);
    int mid = y + h / 2, half = h / 2 - 1, muted = v->val[P_MUTE1 + L] >= 0.5f;
    float dim = muted ? 0.35f : 1.0f;
    g_fill(c, x, y, w, h, C_LANE);
    if (wv->state == 2) {
        for (int i = 0; i < w; i++) {
            int a0 = i * UI_COLS / w, a1 = (i + 1) * UI_COLS / w, mx = 0, mn = 0, hf = 0;   /* four of the sample's columns a pixel: the loudest */
            for (int j = a0; j < a1; j++) { if (wv->mx[j] > mx) mx = wv->mx[j]; if (wv->mn[j] > mn) mn = wv->mn[j]; hf += wv->hf[j]; }
            hf /= a1 > a0 ? a1 - a0 : 1;
            int a = mx * half / 255, b = mn * half / 255;
            g_fill(c, x + i, mid - a, 1, a + b + 1, wave_col(hf, 0.75f * dim));
        }
    } else g_fill(c, x, mid, w, 1, C_AXIS);
    float pos = v->val[P_POS1 + L];
    if (v->area_lo[L] <= v->area_hi[L]) {
        int a = x + (int)lrintf(v->area_lo[L] * (float)(w - 2)), b = x + (int)lrintf(v->area_hi[L] * (float)(w - 2));
        g_fill(c, a, y, b - a < 2 ? 2 : b - a, h, g_alpha(gc, 0.28f));
    }
    for (int i = 0; i < v->show_n[L]; i++) {
        float s0 = v->show_start[L][i], s1 = v->show_end[L][i], a = s0 < s1 ? s0 : s1, b = s0 < s1 ? s1 : s0;
        float gx0 = (float)x + clampf(a, 0, 1) * (float)(w - 1), gx1 = (float)x + clampf(b, 0, 1) * (float)(w - 1);
        if (gx1 - gx0 < 2) gx1 = gx0 + 2;
        grain(c, v->env[L], gx0, gx1, (float)(y + h), (float)(h - 3), g_alpha(gc, 0.16f), g_alpha(G_RGB(0xFFFFFF), 0.55f));
        g_fill(c, x + (int)(clampf(v->show_pos[L][i], 0, 1) * (float)(w - 1)), y + h - 4, 2, 4, C_INK);
    }
    g_fill(c, x + (int)lrintf(pos * (float)(w - 2)), y, 2, h, gc);
    if (hot) {   /* the group in hand: what is in it */
        const char *t = wv->state == 2 || wv->state == 1 ? wv->name : "NO SAMPLE";
        int tw = g_text_w(&F_TINY, t); if (tw > w - 60) tw = w - 60;
        g_fill(c, x, y, tw + 8, 15, g_alpha(C_BG, 0.72f));
        g_text(c, &F_TINY, x + 4, y + 12, t, wv->state == 2 ? C_INK : C_WARN, G_LEFT, w - 60);
    } else if (wv->state != 2) g_text(c, &F_TINY, W / 2, mid + 5, wv->state == 1 ? wv->name : "NO SAMPLE", C_DIM, G_CENTER, 0);
    if (muted) g_text(c, &F_TINY, W - 6, y + 12, "MUTE", C_WARN, G_RIGHT, 0);
}
static void lfo_pic(g_canvas_t *c, silo_t *e, int l, int y, int h) {
    float w64[64], ph = mod_lfo_picture(e, l, w64, 64), a = (float)(h - 10) * 0.5f, my = (float)y + (float)h * 0.5f, W = (float)c->w - 16, px = 0, py = 0;
    g_fill(c, 2, y, c->w - 4, h, C_CARD); g_fill(c, 8, y + h / 2, c->w - 16, 1, C_AXIS);
    for (int i = 0; i < 64; i++) {
        float nx = 8 + W * (float)i / 63.0f, ny = my - clampf(w64[i], -1, 1) * a;
        if (i && fabsf(ny - py) > a) { g_line(c, px, py, nx, py, 1.5f, C_ACCENT); g_line(c, nx, py, nx, ny, 1.5f, C_ACCENT); }
        else if (i) g_line(c, px, py, nx, ny, 1.5f, C_ACCENT);
        px = nx; py = ny;
    }
    g_circle(c, 8 + W * clampf(ph, 0, 1), my - clampf(e->lval[l], -1, 1) * a, 3.5f, C_INK);
}
static void env_pic(g_canvas_t *c, const silo_t *e, int m, int y, int h) {
    int b = m ? P_E2A : P_E1A; float s[4];
    for (int j = 0; j < 4; j++) s[j] = clampf((e->val[b + j] - PARAMS[b + j].min) / (PARAMS[b + j].max - PARAMS[b + j].min), 0, 1);
    float wa = 0.06f + 0.3f * s[0], wd = 0.06f + 0.3f * s[1], ws = 0.22f, wr = 0.06f + 0.3f * s[3], tot = wa + wd + ws + wr, W = (float)c->w - 16;
    float bot = (float)(y + h - 4), H = (float)(h - 9), xa = 8 + W * wa / tot, xd = xa + W * wd / tot, xs = xd + W * ws / tot, ys = bot - s[2] * H;
    g_fill(c, 2, y, c->w - 4, h, C_CARD);
    g_line(c, 8, bot, xa, bot - H, 1.5f, C_ACCENT); g_line(c, xa, bot - H, xd, ys, 1.5f, C_ACCENT);
    g_line(c, xd, ys, xs, ys, 1.5f, C_ACCENT); g_line(c, xs, ys, 8 + W, bot, 1.5f, C_ACCENT);
}

static void scrollbar(g_canvas_t *c, int rows, int n, int top) {
    if (n <= rows) return;
    int hh = rows * ROW_H, bh = hh * rows / n; if (bh < 8) bh = 8;
    g_fill(c, c->w - 3, TOP_H, 3, hh, C_TRACK);
    g_fill(c, c->w - 3, TOP_H + (hh - bh) * top / (n - rows), 3, bh, C_DIM);
}
static int follow(int top, int sel, int rows) { if (top > sel) top = sel; if (top < sel - rows + 1) top = sel - rows + 1; return top < 0 ? 0 : top; }

static void draw_samples(small_t *s, g_canvas_t *c) {
    const int W = c->w, rows = (c->h - TOP_H - BOT_H) / ROW_H, L = SEC[s->sec].arg;
    int n, sel = browse_sel(s->e, L, &n);
    browse_rows_t r; browse_rows(s->e, L, 0, &r);
    const char *t = r.title; int cut = 0;   /* the path's end matters most */
    while (*t && g_text_w(&F_TINY, t) > W - 24) { t++; cut = 1; }
    int x = 4; if (cut) x += g_text(c, &F_TINY, x, 13, "..", C_DIM, G_LEFT, 0);
    g_text(c, &F_TINY, x, 13, t, C_DIM, G_LEFT, 0);
    s->top = follow(s->top, sel, rows);
    char now[PATH_N]; snprintf(now, sizeof now, "%s", s->e->smp_path[L]);
    const char *base = strrchr(now, '/'); base = base ? base + 1 : now;
    for (int i = 0; i < rows && s->top + i < n; i++) {
        char nm[128]; int kd = browse_entry(s->e, L, s->top + i, nm, sizeof nm);
        if (!kd) break;
        int y = TOP_H + i * ROW_H, on = s->top + i == sel, cur = kd == 1 && !strcmp(nm, base);
        if (on) g_fill(c, 0, y, W - 6, ROW_H, C_ACCENT);
        uint32_t col = on || cur ? C_INK : kd == 1 ? G_RGB(0xC8D2DC) : G_RGB(GCOL[1]);
        if (cur) g_tri(c, 5, y + 4, 5, y + 14, 12, y + 9, col);
        else if (kd == 2 || kd == 4) { g_fill(c, 4, y + 5, 4, 2, col); g_fill(c, 4, y + 7, 10, 7, col); }
        g_text(c, &F_TINY, 19, y + 14, kd == 3 ? ".. UP" : nm, col, G_LEFT, W - 30);
    }
    scrollbar(c, rows, n, s->top);
    g_text(c, &F_TINY, 4, c->h - 5, "PUSH: LOAD / OPEN   -: UP   +: CLOSE", C_DIM, G_LEFT, W - 8);
}
static void draw_presets(small_t *s, g_canvas_t *c) {
    const int W = c->w, H = c->h, rows = (H - TOP_H - BOT_H) / ROW_H, now = pre_current(s);
    g_text(c, &F_TINY, 4, 13, "PRESETS", C_ACCENT, G_LEFT, 0);
    if (s->msg[0]) g_text(c, &F_TINY, W - 4, 13, s->msg, C_WARN, G_RIGHT, W - 80);
    s->top = follow(s->top, s->psel, rows);
    for (int i = 0; i < rows && s->top + i < s->pn; i++) {
        int k = s->top + i, u = s->pslot[k], y = TOP_H + i * ROW_H, on = k == s->psel;
        char nm[48], tag[8];
        if (u) { snprintf(nm, sizeof nm, "%s", s->uname[u]); snprintf(tag, sizeof tag, "U%03d", u); }
        else { factory_name(s->e, k, nm, sizeof nm); snprintf(tag, sizeof tag, "F%03d", k + 1); }
        if (on) g_fill(c, 0, y, W - 6, ROW_H, C_ACCENT);
        if (k == now) g_tri(c, 5, y + 4, 5, y + 14, 12, y + 9, C_INK);
        g_text(c, &F_TINY, 19, y + 14, nm, on || k == now ? C_INK : G_RGB(0xC8D2DC), G_LEFT, W - 74);
        g_text(c, &F_TINY, W - 12, y + 14, tag, on ? C_INK : u ? G_RGB(GCOL[1]) : C_DIM, G_RIGHT, 0);
    }
    scrollbar(c, rows, s->pn, s->top);
    if (s->menu) {
        int h = 24 + s->menu * ROW_H + 6, y0 = (H - h) / 2;
        g_fill(c, 10, y0, W - 20, h, C_CARD); g_rrect_stroke(c, 10.5f, y0 + 0.5f, W - 21, h - 1, 2, 1, C_ACCENT);
        g_text(c, &F_TINY, 18, y0 + 16, "SAVE PRESET", C_ACCENT, G_LEFT, 0);
        for (int i = 0; i < s->menu; i++) {
            int y = y0 + 24 + i * ROW_H;
            if (i == s->msel) g_fill(c, 12, y, W - 24, ROW_H, C_ACCENT);
            g_text(c, &F_TINY, 18, y + 14, s->line[i], C_INK, G_LEFT, W - 36);
        }
    }
    g_text(c, &F_TINY, 4, H - 5, s->menu ? "PUSH: CHOOSE   +: CANCEL" : "PUSH: LOAD   -: SAVE   +: CLOSE", C_DIM, G_LEFT, W - 8);
}
static void draw_page(small_t *s, g_canvas_t *c, const int16_t *pots, const uint8_t *live) {
    const int W = c->w, H = c->h, cardh = 48, cy = H - cardh - 2, iy = cy - 17;
    const sec_t *q = &SEC[s->sec];
    silo_view_t *v = &s->v;
    screen_view(s->e, v, 0);
    int bad = 0; for (int L = 0; L < NGROUP; L++) bad |= s->e->smp_missing[L];
    char b[80];
    int x = W - 4;
    if (s->e->gov < 0.95f) { snprintf(b, sizeof b, "CPU"); x -= 8 + g_text_w(&F_TINY, b); g_text(c, &F_TINY, W - 4, 13, b, C_WARN, G_RIGHT, 0); }   /* grains are being thinned */
    else { snprintf(b, sizeof b, "%d", s->e->diag_voices); x -= 8 + g_text_w(&F_TINY, b); g_text(c, &F_TINY, W - 4, 13, b, s->e->diag_voices ? C_INK : C_DIM, G_RIGHT, 0); }
    g_text(c, &F_TINY, 4, 13, v->status, bad ? C_WARN : C_INK, G_LEFT, x - 4);
    /* the lanes: the group in hand is taller; an LFO or envelope takes the lower part */
    int y0 = TOP_H, room = iy - 2 - y0, pic = 0, hot = q->kind == SEC_GROUP ? q->arg : -1;
    if (q->kind == SEC_LFO || q->kind == SEC_ENV) { pic = room * 2 / 5; room -= pic + 2; }
    int small_h = hot >= 0 ? (room - 6) / 6 : (room - 6) / 4, y = y0;
    if (small_h >= 6) for (int L = 0; L < NGROUP; L++) {
        int h = L == hot ? room - 6 - 3 * small_h : small_h;
        lane(c, v, L, y, h, L == hot);
        y += h + 2;
    }
    if (pic) { if (q->kind == SEC_LFO) lfo_pic(c, s->e, q->arg, iy - 2 - pic, pic); else env_pic(c, s->e, q->arg, iy - 2 - pic, pic); }
    /* where we are */
    uint32_t col = hot >= 0 ? G_RGB(GCOL[hot]) : C_ACCENT;
    snprintf(b, sizeof b, "%s%s%s", q->name, q->name[0] ? "  " : "", trio(s)->title);
    int tw = g_text(c, &F_TINY, 4, iy + 13, b, col, G_LEFT, 0);
    for (int t = 0; t < q->n && q->n > 1; t++) g_fill(c, tw + 12 + t * 7, iy + 6, 4, 4, t == s->trio ? col : C_EDGE);
    g_text(c, &F_TINY, W - 4, iy + 13, hot >= 0 ? "PUSH: SAMPLE" : "PUSH: PRESETS", C_DIM, G_RIGHT, 0);
    if (q->kind == SEC_PRESETS) {
        g_rrect(c, 2, cy, W - 4, cardh, 3, C_CARD); g_rrect_stroke(c, 2.5f, cy + 0.5f, W - 5, cardh - 1, 3, 1, C_EDGE);
        g_text(c, &F_TINY, 8, cy + 15, "LOADED", C_DIM, G_LEFT, 0);
        g_text(c, &F_VAL, 8, cy + 37, v->status, C_INK, G_LEFT, W - 16);
        return;
    }
    for (int k = 0, w = (W - 8) / 3; k < 3; k++) card(s, c, k, 2 + k * (w + 2), cy, w, cardh, pots, live);
}

int small_draw(small_t *s, g_canvas_t *c, const int16_t pots[3], const uint8_t live[3], int all) {
    silo_t *e = s->e;
    if (s->saving && e->save_result) {   /* the worker has saved it */
        snprintf(s->msg, sizeof s->msg, e->save_result > 0 ? "SAVED" : "SAVE FAILED");
        int ok = e->save_result > 0;
        s->saving = 0; s->dirty = 1;
        if (s->view == V_PRESETS) { pre_scan(s); if (ok) s->psel = pre_current(s); if (s->psel >= s->pn) s->psel = s->pn - 1; }
    }
    int bz = busy(e), req = 0, n = 0, bs = s->view == V_SAMPLES ? browse_sel(e, SEC[s->sec].arg, &n) : 0;
    for (int L = 0; L < NGROUP; L++) req = req * 2 + (__atomic_load_n(&e->req[L], __ATOMIC_ACQUIRE) != 0);
    int same = !all && !s->dirty && req == s->shown_req && !strcmp(s->shown_status, e->preset_status) && bs == s->shown_bsel && n == s->shown_bn;
    for (int L = 0; L < NGROUP; L++) same &= s->shown_smp[L] == __atomic_load_n(&e->smp[L], __ATOMIC_ACQUIRE);
    if (same && s->view == V_PAGE)
        same = !bz && !s->shown_busy && SEC[s->sec].kind != SEC_LFO && !memcmp(s->shown, e->val, sizeof s->shown) &&
               !memcmp(s->shown_pots, pots, sizeof s->shown_pots) && !memcmp(s->shown_live, live, sizeof s->shown_live);
    if (same) return 0;
    s->dirty = 0; s->shown_busy = bz; s->shown_req = req; s->shown_bsel = bs; s->shown_bn = n;
    snprintf(s->shown_status, sizeof s->shown_status, "%s", e->preset_status);
    for (int L = 0; L < NGROUP; L++) s->shown_smp[L] = __atomic_load_n(&e->smp[L], __ATOMIC_ACQUIRE);
    memcpy(s->shown, e->val, sizeof s->shown); memcpy(s->shown_pots, pots, sizeof s->shown_pots); memcpy(s->shown_live, live, sizeof s->shown_live);
    g_clear(c, C_BG);
    if (s->view == V_SAMPLES) draw_samples(s, c); else if (s->view == V_PRESETS) draw_presets(s, c); else draw_page(s, c, pots, live);
    return 1;
}
