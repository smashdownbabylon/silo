/* SILO screen: see silo_ui.h. The look follows SILO v0.15 (lanes with sound-coloured waveforms: electric blue for low,
 * white for bright; each group's grain area, position and grains in its own colour; Q-Link cards with a bar and the
 * value), drawn fresh with the rasterizer from MDR Resynth. Copyright (c) 2026 helmz.stu, MIT License. */
#include "silo_ui.h"
#include "silo_font.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define C_BG     G_RGB(0x1A2329)
#define C_LANE   G_RGB(0x27323A)
#define C_AXIS   G_RGB(0x3A4752)
#define C_INK    G_RGB(0xF0F0F0)
#define C_DIM    G_RGB(0x8C9BA8)
#define C_ACCENT G_RGB(0x2B8CFF)
#define C_CARD   G_RGB(0x1F2930)
#define C_EDGE   G_RGB(0x1E4680)
#define C_TRACK  G_RGB(0x121A20)
static const uint32_t GCOL[4] = { 0x2B8CFF, 0x3FC7F0, 0x93A6C2, 0xD2DAE2 };   /* the groups' colours */

/* layout: page margins 6; open panel: lanes in the top 312 px, a header strip, then 4 rows of 4 cards */
#define M 6
#define GAP 6
#define LANES_OPEN 312
#define HEAD_Y 316
#define CARD_Y 350
#define CARD_H 64
#define CARD_W ((UI_W - 2 * M - 3 * 8) / 4)
#define SLIDE_PX (UI_H - CARD_Y + 8)   /* how far the cards move down when the panel closes */

static float clampf_(float x, float a, float b) { return x < a ? a : x > b ? b : x; }

void ui_lane_rect(int L, float panel, int *x, int *y, int *w, int *h) {
    float bottom = (UI_H - M) + (LANES_OPEN - (UI_H - M)) * clampf_(panel, 0, 1);
    float lh = (bottom - M - 3 * GAP) / 4.0f;
    *x = M; *w = UI_W - 2 * M;
    *y = (int)lrintf(M + L * (lh + GAP)); *h = (int)lrintf(lh);
}
int ui_lane_hit(int x, int y, float panel, float *pos) {
    for (int L = 0; L < 4; L++) {
        int lx, ly, lw, lh; ui_lane_rect(L, panel, &lx, &ly, &lw, &lh);
        if (x >= lx && x < lx + lw && y >= ly && y < ly + lh) { *pos = clampf_((float)(x - lx) / (float)(lw - 1), 0, 1); return L; }
    }
    return -1;
}
int ui_cards(int page, ui_card_t *out) {
    int n = 0;
    if (page < 0 || page >= SILO_NPAGES) return 0;
    for (int k = 0; k < 16; k++) {
        int p = SILO_PAGE_KEYS[page][k];
        if (p < 0) continue;
        ui_card_t *c = &out[n++];
        c->param = p; c->x = M + (k % 4) * (CARD_W + 8); c->y = CARD_Y + (k / 4) * (CARD_H + 6); c->w = CARD_W; c->h = CARD_H;
    }
    return n;
}
int ui_card_hit(int page, int x, int y, float panel) {
    if (panel < 0.99f) return -1;   /* only when the cards are all the way up */
    ui_card_t c[16]; int n = ui_cards(page, c);
    for (int i = 0; i < n; i++) if (x >= c[i].x && x < c[i].x + c[i].w && y >= c[i].y && y < c[i].y + c[i].h) return c[i].param;
    return -1;
}

/* ---------------------------------------------------------------- the function pages' geometry (S5) */

#define COL_X(c) (M + (c) * (CARD_W + 8))
#define ROW_Y(r) (CARD_Y + (r) * (CARD_H + 6))
#define LIST_X M
#define LIST_Y ROW_Y(1)
#define LIST_W (COL_X(3) - 8 - M)
#define LIST_H (UI_H - M - LIST_Y)
#define LIST_TH 36
#define LIST_RH ((LIST_H - LIST_TH) / 4)
#define BTN_X COL_X(3)
#define BTN_W CARD_W
#define MO_HEAD_Y CARD_Y
#define MO_HEAD_H 40
#define MO_VBTN_X(b) (M + (b) * 130)
#define MO_VBTN_W 124
#define MO_TOG_X(b) (534 + (b) * 184)
#define MO_TOG_W 178
#define MO_BAND_Y (MO_HEAD_Y + MO_HEAD_H + 8)
#define MO_BAND_H (ROW_Y(2) - 8 - MO_BAND_Y)
#define MO_PICK_X(c) (M + (c) * 126)
#define MO_PICK_W 120
#define MO_PICK_Y(r) (MO_BAND_Y + (r) * 32)
#define MO_PICK_H 29

int ui_page_kind(int page) {
    static int kind[SILO_NPAGES], done;
    if (!done) {
        for (int p = 0; p < SILO_NPAGES; p++) {
            const char *n = SILO_PAGE_NAME[p];
            kind[p] = !strcmp(n, "MOTION") ? UK_MOTION : !strcmp(n, "SAMPLES") ? UK_SAMPLES : !strcmp(n, "PRESETS") ? UK_PRESETS : !strcmp(n, "SETTINGS") ? UK_SETTINGS : UK_NONE;
        }
        done = 1;
    }
    return page >= 0 && page < SILO_NPAGES ? kind[page] : UK_NONE;
}
static void br_btn_rect(int i, int *x, int *y, int *w, int *h) {   /* 2 x 2 beside the list */
    *w = (BTN_W - 6) / 2; *h = (LIST_H - 6) / 2;
    *x = BTN_X + (i % 2) * (*w + 6); *y = LIST_Y + (i / 2) * (*h + 6);
}
static void pl_btn_rect(int i, int *x, int *y, int *w, int *h) {   /* FACTORY USER / UP DOWN / DONE, on the card rows */
    int hw = (BTN_W - 6) / 2;
    *h = CARD_H; *y = ROW_Y(1 + (i < 2 ? 0 : i < 4 ? 1 : 2));
    if (i == 4) { *x = BTN_X; *w = BTN_W; } else { *x = BTN_X + (i % 2) * (hw + 6); *w = hw; }
}
static void cell_rect(int k, int *x, int *y, int *w, int *h) { *x = COL_X(k % 4); *y = ROW_Y(2 + k / 4); *w = CARD_W; *h = CARD_H; }
static int in_r(int px, int py, int x, int y, int w, int h) { return px >= x && px < x + w && py >= y && py < y + h; }

/* the keyboard: 1-0 -, Q-P, A-L ., SHIFT Z-M DEL, then CANCEL SPACE SAVE; the slot arrows beside the name */
#define KB_U 106
#define KB_G 8
#define KB_X0 16
#define KB_Y0 150
#define KB_RH 84
int ui_kb_key(int k, int *x, int *y, int *w, int *h, int *code) {
    static const char *const rows[4] = {"1234567890-", "QWERTYUIOP", "ASDFGHJKL.", "ZXCVBNM"};
    static const int indent[3] = {0, KB_U / 2, KB_U * 3 / 4};
    if (k < 0) return 0;
    *h = KB_RH;
    for (int r = 0; r < 3; r++) {
        int n = (int)strlen(rows[r]);
        if (k < n) { *x = KB_X0 + indent[r] + k * (KB_U + KB_G); *y = KB_Y0 + r * (KB_RH + KB_G); *w = KB_U; *code = rows[r][k]; return 1; }
        k -= n;
    }
    int y3 = KB_Y0 + 3 * (KB_RH + KB_G), sw = KB_U * 3 / 2, lx = KB_X0 + sw + KB_G;
    if (k == 0) { *x = KB_X0; *y = y3; *w = sw; *code = UI_KB_SHIFT; return 1; }
    if (k <= 7) { *x = lx + (k - 1) * (KB_U + KB_G); *y = y3; *w = KB_U; *code = rows[3][k - 1]; return 1; }
    if (k == 8) { *x = lx + 7 * (KB_U + KB_G); *y = y3; *w = UI_W - KB_X0 - *x; *code = UI_KB_DEL; return 1; }
    k -= 9;
    int y4 = y3 + KB_RH + KB_G;
    if (k < 3) {
        *y = y4; *h = UI_H - 6 - y4;
        if (k == 0) { *x = KB_X0; *w = 260; *code = UI_KB_CANCEL; }
        else if (k == 1) { *x = KB_X0 + 268; *w = UI_W - 2 * KB_X0 - 2 * 268; *code = UI_KB_SPACE; }
        else { *x = UI_W - KB_X0 - 260; *w = 260; *code = UI_KB_SAVE; }
        return 1;
    }
    k -= 3;
    *y = 66; *h = 72; *w = 96;
    if (k == 0) { *x = UI_W - KB_X0 - 2 * 96 - KB_G; *code = UI_KB_PREV; return 1; }
    if (k == 1) { *x = UI_W - KB_X0 - 96; *code = UI_KB_NEXT; return 1; }
    return 0;
}

int ui_hit(const silo_view_t *v, int x, int y, int *arg) {
    *arg = -1;
    const ui_fn_t *f = &v->fn;
    if (f->kb_open) {   /* the keyboard takes every touch */
        int kx, ky, kw, kh, kc;
        for (int k = 0; ui_kb_key(k, &kx, &ky, &kw, &kh, &kc); k++) if (in_r(x, y, kx, ky, kw, kh)) { *arg = k; return UA_KB; }
        return UA_NONE;
    }
    if (v->panel < 0.99f) return UA_NONE;
    int kind = ui_page_kind(v->page), bx, by, bw, bh;
    if (kind == UK_MOTION) {
        if (in_r(x, y, 0, MO_HEAD_Y, UI_W, MO_HEAD_H)) {
            for (int b = 0; b < 4; b++) if (in_r(x, y, MO_VBTN_X(b), MO_HEAD_Y, MO_VBTN_W, MO_HEAD_H)) { *arg = b; return UA_MO_VIEW; }
            if (f->mo_pick < 0) for (int b = 0; b < f->mo_ntog; b++) if (in_r(x, y, MO_TOG_X(b), MO_HEAD_Y, MO_TOG_W, MO_HEAD_H)) { *arg = b; return UA_MO_TOG; }
            return UA_NONE;
        }
        if (f->mo_pick >= 0) {
            for (int i = 0; i < UI_PICK_N; i++)
                if (f->mo_opt_st[i] && in_r(x, y, MO_PICK_X(i % UI_PICK_C), MO_PICK_Y(i / UI_PICK_C), MO_PICK_W, MO_PICK_H)) { *arg = i; return UA_MO_PICK; }
            return UA_NONE;
        }
        for (int k = 0; k < 8; k++) {
            cell_rect(k, &bx, &by, &bw, &bh);
            if (in_r(x, y, bx, by, bw, bh)) { *arg = k * 2 + (x >= bx + bw / 2); return UA_MO_CELL; }
        }
        return UA_NONE;
    }
    if (kind == UK_SAMPLES && f->br_open >= 0 && y >= LIST_Y) {
        if (in_r(x, y, LIST_X, LIST_Y + LIST_TH, LIST_W, 4 * LIST_RH)) { *arg = (y - LIST_Y - LIST_TH) / LIST_RH; return UA_BR_ROW; }
        for (int i = 0; i < UI_BR_BTNS; i++) { br_btn_rect(i, &bx, &by, &bw, &bh); if (in_r(x, y, bx, by, bw, bh)) { *arg = i; return UA_BR_BTN; } }
        return UA_NONE;
    }
    if (kind == UK_PRESETS && f->pl_open && y >= LIST_Y) {
        if (in_r(x, y, LIST_X, LIST_Y + LIST_TH, LIST_W, 4 * LIST_RH)) { *arg = (y - LIST_Y - LIST_TH) / LIST_RH; return UA_PL_ROW; }
        for (int i = 0; i < UI_PL_BTNS; i++) { pl_btn_rect(i, &bx, &by, &bw, &bh); if (in_r(x, y, bx, by, bw, bh)) { *arg = i; return UA_PL_BTN; } }
        return UA_NONE;
    }
    if (kind == UK_PRESETS && in_r(x, y, COL_X(3), ROW_Y(1), CARD_W, CARD_H)) return UA_SAVE;
    int p = ui_card_hit(v->page, x, y, v->panel);
    if (p < 0) return UA_NONE;
    *arg = p;
    return kind == UK_SETTINGS ? UA_SET : UA_CARD;
}

/* ---------------------------------------------------------------- lanes */

static uint32_t wave_col(int hf, float bright) {   /* electric blue (low) .. white (bright) */
    float t = hf / 255.0f;
    float r = 0x1F + (255 - 0x1F) * t, g = 0x6E + (255 - 0x6E) * t, b = 255;
    r = clampf_(r * bright, 0, 255); g = clampf_(g * bright, 0, 255); b = clampf_(b * bright, 0, 255);
    return 0xFF000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
}
static void time_text(char *b, int n, float s) {
    if (s < 0) s = 0;
    int m = (int)(s / 60.0f); float r = s - m * 60.0f;
    snprintf(b, (size_t)n, "%d:%04.1f", m, r);
}
/* one grain: its envelope over x0..x1 standing on base, hh tall. The translucent fill goes a pixel column at a time,
 * its top pixel covered by the fraction the curve reaches into it (so it looks as a filled shape would); the edge is
 * the original anti-aliased line through the envelope's points. */
static void draw_grain(g_canvas_t *c, const float *env, float x0, float x1, float base, float hh, uint32_t fill, uint32_t edge) {
    int a = (int)ceilf(x0), b = (int)floorf(x1), yb = (int)lrintf(base);
    float w = x1 - x0;
    for (int x = a; x <= b; x++) {
        float t = w > 0 ? clampf_(((float)x + 0.5f - x0) / w, 0, 1) : 0, f = t * (UI_WIN - 1);
        int j = (int)f; if (j > UI_WIN - 2) j = UI_WIN - 2;
        float y = base - (env[j] + (env[j + 1] - env[j]) * (f - (float)j)) * hh;
        int yi = (int)ceilf(y);
        if (yb > yi) g_fill(c, x, yi, 1, yb - yi, fill);
        if (yi - y > 0.01f) g_fill(c, x, yi - 1, 1, 1, g_alpha(fill, (float)yi - y));
    }
    float lx = x0, ly = base;
    for (int j = 1; j < UI_WIN; j++) {
        float nx = x0 + w * (float)j / (UI_WIN - 1), ny = base - env[j] * hh;
        g_line(c, lx, ly, nx, ny, 1.5f, edge);
        lx = nx; ly = ny;
    }
}
/* the part of a lane that changes only with its sample or the panel: kept between frames (ui_draw) */
static void draw_lane_still(g_canvas_t *c, const silo_view_t *v, int L) {
    int x, y, w, h; ui_lane_rect(L, v->panel, &x, &y, &w, &h);
    if (h < 8) return;
    g_rrect(c, x, y, w, h, 4, C_LANE);
    const ui_wave_t *wv = &v->w[L];
    int mid = y + h / 2, half = h / 2 - 3;
    g_fill(c, x, mid, w, 1, C_AXIS);
    if (wv->state == 2) {
        for (int i = 0; i < w; i++) {
            int col = i * UI_COLS / w;
            int a = wv->mx[col] * half / 255, b = wv->mn[col] * half / 255;
            if (a + b < 1) continue;
            g_fill(c, x + i, mid - a, 1, a + b + 1, wave_col(wv->hf[col], 0.8f));
            int a2 = a / 2, b2 = b / 2;
            if (a2 + b2 > 1) g_fill(c, x + i, mid - a2, 1, a2 + b2 + 1, wave_col(wv->hf[col], 1.15f));
        }
    } else {
        const char *t = wv->state == 1 ? wv->name : "NO SAMPLE";
        g_text(c, &F_SMALL, x + w / 2, mid + 7, t, C_DIM, G_CENTER, w - 40);
    }
}
static void draw_lane(g_canvas_t *c, const silo_view_t *v, int L) {
    int x, y, w, h; ui_lane_rect(L, v->panel, &x, &y, &w, &h);
    if (h < 8) return;
    const ui_wave_t *wv = &v->w[L];
    uint32_t gc = G_RGB(GCOL[L]);
    float pos = v->val[P_POS1 + L];
    int px = x + (int)lrintf(pos * (w - 2));
    if (v->area_lo[L] <= v->area_hi[L]) {   /* where the grains play */
        int a = x + (int)lrintf(v->area_lo[L] * (w - 2)), b = x + (int)lrintf(v->area_hi[L] * (w - 2));
        if (b - a < 4) b = a + 4;
        g_fill(c, a, y, b - a, h, g_alpha(gc, 0.30f));
    }
    g_fill(c, px, y, 2, h, gc);
    /* the grains: each its envelope over the part of the sample it reads, and a dot where it is now */
    float hh = h * 0.72f, base = y + h * 0.5f + hh * 0.5f;
    for (int k = 0; k < v->show_n[L] && k < UI_SHOW; k++) {
        float s0 = v->show_start[L][k], s1 = v->show_end[L][k];
        float x0 = x + clampf_(s0 < s1 ? s0 : s1, 0, 1) * (w - 2), x1 = x + clampf_(s0 < s1 ? s1 : s0, 0, 1) * (w - 2);
        if (x1 - x0 < 3) x1 = x0 + 3;
        draw_grain(c, v->env[L], x0, x1, base, hh, g_alpha(gc, 0.16f), g_alpha(C_INK, 0.75f));
        float pr = clampf_(v->show_prog[L][k], 0, 1), t = s0 <= s1 ? pr : 1 - pr;
        int j = (int)lrintf(t * (UI_WIN - 1));
        g_circle(c, x0 + (x1 - x0) * t, base - v->env[L][j] * hh, 3.5f, C_INK);
    }
    /* the group's number and, top right, where it reads, its grain size and pitch */
    char b[16]; snprintf(b, sizeof b, "%d", L + 1);
    g_text(c, h >= 60 ? &F_MID : &F_SMALL, x + 10, y + (h >= 60 ? 30 : 22), b, C_INK, G_LEFT, 0);
    if (h >= 34) {
        char tt[16], info[64]; time_text(tt, sizeof tt, pos * wv->secs);
        snprintf(info, sizeof info, "%s %.0fms %+.0fst", tt, v->lane_ms[L], v->lane_st[L]);
        int tw = g_text_w(&F_SMALL, info);
        g_fill(c, x + w - tw - 14, y + 4, tw + 10, 24, G_RGB(0x1C252C));
        g_text(c, &F_SMALL, x + w - 9, y + 22, info, C_INK, G_RIGHT, 0);
    }
}

/* ---------------------------------------------------------------- cards */

static void draw_card(g_canvas_t *c, const silo_view_t *v, const ui_card_t *r, int k, int dy) {
    int x = r->x, y = r->y + dy;
    int sel = r->param == v->sel;
    g_fill(c, x, y, r->w, r->h, C_CARD);
    g_rrect_stroke(c, x + 0.5f, y + 0.5f, r->w - 1, r->h - 1, 2, sel ? 2.5f : 1.2f, sel ? C_ACCENT : C_EDGE);
    g_text(c, &F_SMALL, x + 12, y + 23, PARAMS[r->param].name, sel ? C_INK : G_RGB(0x6FAEFF), G_LEFT, r->w - 24);
    int tw = g_text_w(&F_LABEL, v->text[k]), bx = x + 12, by = y + 40, bw = r->w * 58 / 100, bh = 12;
    if (bw > r->w - 40 - tw) bw = r->w - 40 - tw;   /* a long value text takes room from the bar */
    if (bw < 40) bw = 40;
    g_fill(c, bx, by, bw, bh, C_TRACK);
    float n = clampf_(v->norm[k], 0, 1);
    if (v->bip[k]) {
        int m0 = bx + bw / 2, m1 = bx + (int)lrintf(n * bw);
        g_fill(c, m0 < m1 ? m0 : m1, by, abs(m1 - m0) + 1, bh, C_ACCENT);
        g_fill(c, m0, by - 3, 2, bh + 6, C_INK);
    } else g_fill(c, bx, by, (int)lrintf(n * bw), bh, C_ACCENT);
    g_text(c, &F_LABEL, x + r->w - 12, y + 54, v->text[k], C_INK, G_RIGHT, r->w - bw - 30);
}

/* ---------------------------------------------------------------- the function pages (S5) */

static void button(g_canvas_t *c, int x, int y, int w, int h, const char *s, int on, const silo_font_t *f) {
    g_rrect(c, x, y, w, h, 4, on ? g_mix(C_CARD, C_ACCENT, 0.35f) : C_CARD);
    g_rrect_stroke(c, x + 0.5f, y + 0.5f, w - 1, h - 1, 4, on ? 2.5f : 1.2f, on ? C_ACCENT : C_EDGE);
    g_text(c, f, x + w / 2, y + h / 2 + f->size * 7 / 20, s, on ? C_INK : G_RGB(0x6FAEFF), G_CENTER, w - 12);
}
static void list_box(g_canvas_t *c, const char *title, const char rows[4][96], int sel, const unsigned char *dim, const unsigned char *kind) {
    g_fill(c, LIST_X, LIST_Y - 4, UI_W - 2 * M, UI_H - LIST_Y + 4 - M, C_BG);
    g_rrect(c, LIST_X, LIST_Y, LIST_W, LIST_H, 4, C_CARD);
    g_rrect_stroke(c, LIST_X + 0.5f, LIST_Y + 0.5f, LIST_W - 1, LIST_H - 1, 4, 1.2f, C_EDGE);
    g_text(c, &F_SMALL, LIST_X + 14, LIST_Y + 25, title, C_ACCENT, G_LEFT, LIST_W - 28);
    g_fill(c, LIST_X + 10, LIST_Y + LIST_TH - 2, LIST_W - 20, 1, C_EDGE);
    for (int r = 0; r < 4; r++) {
        int ry = LIST_Y + LIST_TH + r * LIST_RH;
        if (!rows[r][0]) continue;
        if (r == sel) {
            g_rrect(c, LIST_X + 6, ry + 2, LIST_W - 12, LIST_RH - 4, 3, g_mix(C_CARD, C_ACCENT, 0.30f));
            g_rrect_stroke(c, LIST_X + 6.5f, ry + 2.5f, LIST_W - 13, LIST_RH - 5, 3, 1.5f, C_ACCENT);
        }
        int tx = LIST_X + 22;
        if (kind && (kind[r] == 2 || kind[r] == 4)) {   /* a folder or a drive: a small folder mark */
            g_rrect(c, tx, ry + LIST_RH / 2 - 7, 18, 13, 2, C_DIM); g_fill(c, tx, ry + LIST_RH / 2 - 10, 8, 4, C_DIM); tx += 28;
        } else if (kind && kind[r] == 3) {   /* "..": an up arrow */
            float cx = tx + 9, cy = ry + LIST_RH / 2;
            g_tri(c, cx - 8, cy + 3, cx + 8, cy + 3, cx, cy - 7, C_DIM); g_fill(c, tx + 6, cy + 3, 6, 6, C_DIM); tx += 28;
        }
        g_text(c, &F_LABEL, tx, ry + LIST_RH / 2 + 9, rows[r], r == sel ? C_INK : dim && dim[r] ? C_DIM : G_RGB(0xC8D2DC), G_LEFT, LIST_X + LIST_W - 16 - tx);
    }
}
static void draw_samples(g_canvas_t *c, const silo_view_t *v) {
    const ui_fn_t *f = &v->fn;
    if (f->br_open < 0) return;
    char rows[4][96]; memcpy(rows, f->br_row, sizeof rows);
    list_box(c, f->br_title, rows, f->br_sel, NULL, f->br_kind);
    static const char *const bn[UI_BR_BTNS] = {"BACK", "OPEN", "LOAD", "DONE"};
    for (int i = 0; i < UI_BR_BTNS; i++) { int x, y, w, h; br_btn_rect(i, &x, &y, &w, &h); button(c, x, y, w, h, bn[i], 0, &F_MID); }
}
static void draw_presets(g_canvas_t *c, const silo_view_t *v) {
    const ui_fn_t *f = &v->fn;
    if (!f->pl_open) { button(c, COL_X(3), ROW_Y(1), CARD_W, CARD_H, "SAVE", 0, &F_MID); return; }
    char rows[4][96];
    for (int r = 0; r < 4; r++) snprintf(rows[r], sizeof rows[r], "%s", f->pl_row[r]);
    list_box(c, f->pl_title, rows, f->pl_sel, f->pl_empty, NULL);
    static const char *const bn[UI_PL_BTNS] = {"FACTORY", "USER", "UP", "DOWN", "DONE"};
    for (int i = 0; i < UI_PL_BTNS; i++) {
        int x, y, w, h; pl_btn_rect(i, &x, &y, &w, &h);
        button(c, x, y, w, h, bn[i], i < 2 && f->pl_bank == i, &F_LABEL);
        if (i == 2 || i == 3) {   /* arrows beside UP / DOWN */
            float ax = x + 18, ay = y + h / 2;
            if (i == 2) g_tri(c, ax - 7, ay + 5, ax + 7, ay + 5, ax, ay - 7, C_DIM); else g_tri(c, ax - 7, ay - 5, ax + 7, ay - 5, ax, ay + 7, C_DIM);
        }
    }
}
static void draw_settings(g_canvas_t *c, const silo_view_t *v) {
    for (int i = 0; i < 3; i++)
        if (v->fn.set_line[i][0]) g_text(c, &F_LABEL, M + 14, ROW_Y(1) + 30 + i * 40, v->fn.set_line[i], i ? C_DIM : C_INK, G_LEFT, UI_W - 2 * M - 28);
}
static void bar(g_canvas_t *c, int bx, int by, int bw, int bh, float n, int bip) {
    g_fill(c, bx, by, bw, bh, C_TRACK);
    n = clampf_(n, 0, 1);
    if (bip) {
        int m0 = bx + bw / 2, m1 = bx + (int)lrintf(n * bw);
        g_fill(c, m0 < m1 ? m0 : m1, by, abs(m1 - m0) + 1, bh, C_ACCENT);
        g_fill(c, m0, by - 3, 2, bh + 6, C_INK);
    } else g_fill(c, bx, by, (int)lrintf(n * bw), bh, C_ACCENT);
}
static void draw_lfo_pic(g_canvas_t *c, const ui_fn_t *f, int l, int x, int y, int w, int h) {
    g_rrect(c, x, y, w, h, 4, C_CARD);
    g_fill(c, x + 8, y + h / 2, w - 16, 1, C_AXIS);
    float px = 0, py = 0, a = (h - 14) * 0.5f, my = y + h * 0.5f;
    for (int i = 0; i < 64; i++) {
        float nx = x + 8 + (w - 16) * (float)i / 63.0f, ny = my - clampf_(f->mo_lw[l][i], -1, 1) * a;
        if (i) g_line(c, px, py, nx, (fabsf(ny - py) > a ? py : ny), 1.5f, C_ACCENT);   /* a jump: flat, then straight up or down */
        if (i && fabsf(ny - py) > a) g_line(c, nx, py, nx, ny, 1.5f, C_ACCENT);
        px = nx; py = ny;
    }
    float dx = x + 8 + (w - 16) * clampf_(f->mo_lph[l], 0, 1), dy = my - clampf_(f->mo_lval[l], -1, 1) * a;
    g_circle(c, dx, dy, 6.5f, G_RGB(0x0A1018)); g_circle(c, dx, dy, 5, C_INK);
    char b[24]; snprintf(b, sizeof b, "LFO %d", l + 1);
    g_text(c, &F_SMALL, x + 10, y + 20, b, C_DIM, G_LEFT, 0);
}
static void draw_env_pic(g_canvas_t *c, const ui_fn_t *f, int m, int x, int y, int w, int h) {
    g_rrect(c, x, y, w, h, 4, C_CARD);
    const float *s = f->mo_adsr[m];
    float wa = 0.06f + 0.3f * s[0], wd = 0.06f + 0.3f * s[1], wsus = 0.22f, wr = 0.06f + 0.3f * s[3], tot = wa + wd + wsus + wr;
    float x0 = x + 10, W = w - 20, top = y + 8, bot = y + h - 6, H = bot - top;
    float xa = x0 + W * wa / tot, xd = xa + W * wd / tot, xs = xd + W * wsus / tot, xr = x0 + W, ys = bot - s[2] * H;
    g_line(c, x0, bot, xa, top, 1.5f, C_ACCENT); g_line(c, xa, top, xd, ys, 1.5f, C_ACCENT);
    g_line(c, xd, ys, xs, ys, 1.5f, C_ACCENT); g_line(c, xs, ys, xr, bot, 1.5f, C_ACCENT);
    int st = f->mo_est[m]; float e = clampf_(f->mo_elev[m], 0, 1), dx = -1;
    if (st == 0) dx = x0 + (xa - x0) * e;
    else if (st == 1) dx = xa + (xd - xa) * (s[2] < 0.999f ? clampf_((1 - e) / (1 - s[2]), 0, 1) : 1);
    else if (st == 2) dx = (xd + xs) * 0.5f;
    else if (st == 3) dx = xs + (xr - xs) * (s[2] > 0.001f ? clampf_(1 - e / s[2], 0, 1) : 1);
    if (dx >= 0) { float dy = bot - e * H; g_circle(c, dx, dy, 6.5f, G_RGB(0x0A1018)); g_circle(c, dx, dy, 5, C_INK); }
    char b[24]; snprintf(b, sizeof b, "ENV %d", m + 1);
    g_text(c, &F_SMALL, x + 10, y + 20, b, C_DIM, G_LEFT, 0);
}
static void draw_motion(g_canvas_t *c, const silo_view_t *v) {
    const ui_fn_t *f = &v->fn;
    static const char *const vn[4] = {"ROUTING", "LFO", "ENV", "MAPS"};
    for (int b = 0; b < 4; b++) button(c, MO_VBTN_X(b), MO_HEAD_Y, MO_VBTN_W, MO_HEAD_H, vn[b], f->mo_view == b, &F_SMALL);
    if (f->mo_pick >= 0) {
        g_text(c, &F_LABEL, MO_TOG_X(0), MO_HEAD_Y + 29, f->mo_title, C_INK, G_LEFT, UI_W - M - MO_TOG_X(0));
        for (int i = 0; i < UI_PICK_N; i++)
            if (f->mo_opt_st[i]) button(c, MO_PICK_X(i % UI_PICK_C), MO_PICK_Y(i / UI_PICK_C), MO_PICK_W, MO_PICK_H, f->mo_opt[i], f->mo_opt_st[i] == 2, &F_SMALL);
        return;
    }
    for (int b = 0; b < f->mo_ntog; b++) button(c, MO_TOG_X(b), MO_HEAD_Y, MO_TOG_W, MO_HEAD_H, f->mo_tog[b], f->mo_tog_on[b], &F_SMALL);
    int hw = (UI_W - 2 * M - 8) / 2;
    if (f->mo_view == 1) for (int l = 0; l < 2; l++) draw_lfo_pic(c, f, l, M + l * (hw + 8), MO_BAND_Y, hw, MO_BAND_H);
    else if (f->mo_view == 2) for (int m = 0; m < 2; m++) draw_env_pic(c, f, m, M + m * (hw + 8), MO_BAND_Y, hw, MO_BAND_H);
    else g_text(c, &F_LABEL, UI_W / 2, MO_BAND_Y + MO_BAND_H / 2 + 9, f->mo_band, C_DIM, G_CENTER, UI_W - 40);
    for (int k = 0; k < 8; k++) {
        int x, y, w, h; cell_rect(k, &x, &y, &w, &h);
        int sel = v->sel == P_MK1 + k, lit = f->mo_lit[k];
        g_fill(c, x, y, w, h, lit == 2 ? g_mix(C_CARD, C_ACCENT, 0.30f) : C_CARD);
        g_rrect_stroke(c, x + 0.5f, y + 0.5f, w - 1, h - 1, 2, sel || lit == 2 ? 2.5f : 1.2f, sel || lit == 2 ? C_ACCENT : C_EDGE);
        int rw = f->mo_right[k][0] ? g_text_w(&F_SMALL, f->mo_right[k]) : 0;
        g_text(c, &F_SMALL, x + 12, y + 23, f->mo_top[k], lit ? (sel ? C_INK : G_RGB(0x6FAEFF)) : C_DIM, G_LEFT, w - 30 - rw);
        if (rw) g_text(c, &F_SMALL, x + w - 12, y + 23, f->mo_right[k], lit ? C_INK : C_DIM, G_RIGHT, w / 2);
        if (!f->mo_bar[k]) { g_text(c, &F_LABEL, x + 12, y + 54, f->mo_val[k], lit ? C_INK : C_DIM, G_LEFT, w - 24); continue; }
        int tw = g_text_w(&F_LABEL, f->mo_val[k]), bx = x + 12, by = y + 40, bw = w * 58 / 100, bh = 12;
        if (bw > w - 40 - tw) bw = w - 40 - tw;
        if (bw < 40) bw = 40;
        bar(c, bx, by, bw, bh, f->mo_norm[k], f->mo_bip[k]);
        if (f->mo_live_on[k]) { int mx = bx + (int)lrintf((0.5f + 0.5f * clampf_(f->mo_live[k], -1, 1)) * bw); g_fill(c, mx - 2, by - 5, 4, bh + 10, C_INK); }   /* the routing's output now */
        g_text(c, &F_LABEL, x + w - 12, y + 54, f->mo_val[k], lit ? C_INK : C_DIM, G_RIGHT, w - bw - 30);
    }
}
static void draw_keyboard(g_canvas_t *c, const silo_view_t *v) {
    const ui_fn_t *f = &v->fn;
    g_clear(c, C_BG);
    g_text(c, &F_BIG, 18, 46, f->kb_title, C_ACCENT, G_LEFT, UI_W / 2);
    g_text(c, &F_LABEL, UI_W - 18, 42, f->kb_info, C_INK, G_RIGHT, UI_W / 2 - 30);
    int fx = KB_X0, fy = 66, fw = UI_W - KB_X0 - 2 * 96 - KB_G - 16 - fx, fh = 72;
    g_rrect(c, fx, fy, fw, fh, 4, C_TRACK);
    g_rrect_stroke(c, fx + 0.5f, fy + 0.5f, fw - 1, fh - 1, 4, 2, C_ACCENT);
    char t[40]; snprintf(t, sizeof t, "%s_", f->kb_text);
    g_text(c, &F_BIG, fx + 16, fy + fh / 2 + 12, t, C_INK, G_LEFT, fw - 32);
    int x, y, w, h, code;
    for (int k = 0; ui_kb_key(k, &x, &y, &w, &h, &code); k++) {
        char l[12];
        if (code >= 32) { char ch = (char)code; if (f->kb_shift && ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a'); l[0] = ch; l[1] = 0; }
        else snprintf(l, sizeof l, "%s", code == UI_KB_SHIFT ? "SHIFT" : code == UI_KB_DEL ? "DEL" : code == UI_KB_SPACE ? "SPACE" : code == UI_KB_CANCEL ? "CANCEL" : code == UI_KB_SAVE ? "SAVE" : code == UI_KB_PREV ? "<" : ">");
        int on = k == f->kb_hot || (code == UI_KB_SHIFT && f->kb_shift) || code == UI_KB_SAVE;
        button(c, x, y, w, h, l, on, code >= 32 || code == UI_KB_PREV || code == UI_KB_NEXT ? &F_BIG : &F_MID);
        if (k == f->kb_hot) g_rrect_stroke(c, x + 0.5f, y + 0.5f, w - 1, h - 1, 4, 2.5f, C_INK);
    }
}

/* what the still part depends on */
static uint32_t still_key(const silo_view_t *v) {
    uint32_t h = 2166136261u;
    #define MIX(x) (h = (h ^ (uint32_t)(x)) * 16777619u)
    uint32_t pb; memcpy(&pb, &v->panel, 4); MIX(pb);
    for (int L = 0; L < 4; L++) {
        const ui_wave_t *w = &v->w[L];
        MIX(w->state); uint32_t sb; memcpy(&sb, &w->secs, 4); MIX(sb);
        for (const char *q = w->name; *q; q++) MIX(*q);
        for (int i = 0; i < UI_COLS; i += 7) MIX(w->mx[i] | w->mn[i] << 8 | w->hf[i] << 16);
    }
    #undef MIX
    return h;
}
void ui_draw(g_canvas_t *c, const silo_view_t *v) {
    static uint32_t still[UI_W * UI_H], key; static int have;
    if (v->fn.kb_open) { draw_keyboard(c, v); return; }
    uint32_t k = still_key(v);
    if (!have || k != key || c->w != UI_W || c->h != UI_H || c->stride != UI_W) {
        g_canvas_t sc = { still, UI_W, UI_H, UI_W };
        g_clear(&sc, C_BG);
        for (int L = 0; L < 4; L++) draw_lane_still(&sc, v, L);
        key = k; have = 1;
    }
    if (c->w == UI_W && c->h == UI_H && c->stride == UI_W) memcpy(c->px, still, sizeof still);
    for (int L = 0; L < 4; L++) draw_lane(c, v, L);
    float p = clampf_(v->panel, 0, 1);
    if (p <= 0.001f || v->page < 0 || v->page >= SILO_NPAGES) return;
    int dy = (int)lrintf((1.0f - p) * SLIDE_PX);
    g_fill(c, 0, HEAD_Y - 2 + dy, UI_W, 1, C_EDGE);
    g_text(c, &F_LABEL, M + 10, HEAD_Y + 25 + dy, SILO_PAGE_NAME[v->page], C_ACCENT, G_LEFT, 0);
    g_text(c, &F_SMALL, UI_W - M - 10, HEAD_Y + 24 + dy, v->status, C_DIM, G_RIGHT, 600);
    int kind = ui_page_kind(v->page);
    if (kind == UK_MOTION) { draw_motion(c, v); return; }   /* function pages: the panel is always up (no slide) */
    int list = (kind == UK_SAMPLES && v->fn.br_open >= 0) || (kind == UK_PRESETS && v->fn.pl_open);
    ui_card_t r[16]; int n = ui_cards(v->page, r);
    for (int i = 0; i < n; i++) {
        int k = 0;
        while (k < 16 && SILO_PAGE_KEYS[v->page][k] != r[i].param) k++;
        if (list && k >= 4) continue;   /* the list covers rows 2-4 */
        draw_card(c, v, &r[i], k, dy);
    }
    if (kind == UK_SAMPLES) draw_samples(c, v);
    else if (kind == UK_PRESETS) draw_presets(c, v);
    else if (kind == UK_SETTINGS) draw_settings(c, v);
}
