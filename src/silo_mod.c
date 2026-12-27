/* SILO: modulation. The LFOs and the per-note sources (hrand .. vsrc, from SILO v0.15), and
 * the routing: which slot moves what, once a block for the block-wide destinations and per note and group for the grain ones (new).
 * Copyright (c) 2026 helmz.stu, MIT License. Behaviour: spec/ENGINE.md "Modulation". */
#include <math.h>
#include <string.h>
#include "silo.h"
#include "silo_mod.h"

enum { S_NONE, S_LFO1, S_LFO2, S_ENV1, S_ENV2, S_VEL, S_KEY, S_MOD, S_PRESS, S_BEND, S_RAND };   /* MOD_SRC_NAME's order */
const float SYNC_BEATS[17] = {32, 16, 8, 4, 3, 2, 4.0f / 3, 1.5f, 1, 2.0f / 3, 0.75f, 0.5f, 1.0f / 3, 0.375f, 0.25f, 1.0f / 6, 0.125f};
#define RUN4(k) (P_##k##2 == P_##k##1 + 1 && P_##k##3 == P_##k##1 + 2 && P_##k##4 == P_##k##1 + 3)
#define RUN8(k) (RUN4(k) && P_##k##5 == P_##k##1 + 4 && P_##k##6 == P_##k##1 + 5 && P_##k##7 == P_##k##1 + 6 && P_##k##8 == P_##k##1 + 7)
_Static_assert(RUN8(MSRC) && RUN8(MDST) && RUN8(MAMT), "slot parameters must be contiguous");
_Static_assert(P_E1D == P_E1A + 1 && P_E1S == P_E1A + 2 && P_E1R == P_E1A + 3 && P_E2D == P_E2A + 1 && P_E2S == P_E2A + 2 && P_E2R == P_E2A + 3, "ENV parameters");
_Static_assert(RUN4(POS) && RUN4(SPRD) && RUN4(SIZE) && RUN4(DENS) && RUN4(LEVEL) && RUN4(PITCH) && RUN4(PAN), "group parameters");
static int sync_idx(float v) { return stepped(v * 16.0f, 0, 16); }
static float lfo_src(const silo_t *e, int l, const voice_t *v, int L);

float hrand(uint32_t n, uint32_t salt) {
    uint32_t x = n * 0x9E3779B1u ^ salt * 0x85EBCA77u;
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return (float)(x >> 8) / 8388607.5f - 1.0f;
}
static float vnoise(double x, uint32_t salt) {
    double fl = floor(x);
    uint32_t n = (uint32_t)(int64_t)fl;
    float t = (float)(x - fl), a = hrand(n - 1, salt), b = hrand(n, salt), c = hrand(n + 1, salt), d = hrand(n + 2, salt);
    float y = b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)));   /* Catmull-Rom */
    return y;
}
static float lfo_value(const silo_t *e, int l, double pt, uint32_t salt) {
    int sh = (int)(e->val[l ? P_L2SHAPE : P_L1SHAPE] + 0.5f);
    double fl = floor(pt);
    float ph = (float)(pt - fl);
    uint32_t n = (uint32_t)(int64_t)fl;
    switch (sh) {
    case 0: return sinf(6.2831853f * ph);
    case 1: return 1.0f - 4.0f * fabsf(ph - 0.5f);
    case 2: return 2.0f * ph - 1.0f;
    case 3: return 1.0f - 2.0f * ph;
    case 4: return ph < 0.5f ? 1.0f : -1.0f;
    case 5: return hrand(n, salt);
    case 6: { float t = ph * ph * (3.0f - 2.0f * ph), a = hrand(n - 1, salt); return a + (hrand(n, salt) - a) * t; }
    case 7: return clampf(0.62f * vnoise(pt, salt) + 0.3f * vnoise(pt * 2.37 + 11.3, salt ^ 0x5bd1e995u), -1, 1);   /* rarely reaches +-1 */
    default: return hrand(n, salt) >= 0.0f ? 1.0f : -1.0f;
    }
}
/* LFO l for layer L of note v (NULL: none held): its phase (LOCK while MPC plays: the song position; RESTART: the note's own; else the LFO's
 * free-running one) plus LAYER OFFSET x L quarter cycles; the random scope picks whose sequence it is */
static double lfo_pt(const silo_t *e, int l, const voice_t *v, int L) {
    int mode = (int)(e->val[l ? P_L2SYNC : P_L1SYNC] + 0.5f);
    double pt;
    if (mode == 2 && e->playing) pt = e->ppq_end / (double)SYNC_BEATS[sync_idx(e->val[l ? P_L2RATE : P_L1RATE])];
    else if (v && e->val[l ? P_L2RST : P_L1RST] >= 0.5f) pt = v->lpt[l];
    else pt = e->lpt[l];
    return pt + (double)(e->val[l ? P_L2OFF : P_L1OFF] * 0.25f * (float)L);
}
static uint32_t lfo_salt(const silo_t *e, int l, const voice_t *v, int L) {
    int sc = (int)(e->val[l ? P_L2RND : P_L1RND] + 0.5f);
    uint32_t s = 0x1234567u + (uint32_t)l * 7919u;
    if (sc >= 1) s += (uint32_t)(L + 1) * 104729u;
    if (sc >= 2 && v) s += v->order * 2654435761u;
    return s;
}
static float lfo_src(const silo_t *e, int l, const voice_t *v, int L) { return lfo_value(e, l, lfo_pt(e, l, v, L), lfo_salt(e, l, v, L)); }
/* the screen (S5): LFO l over two cycles from the start of the current one (n points, -1..1), and where it is now (0..1 across them) */
float mod_lfo_picture(const silo_t *e, int l, float *w, int n) {
    double pt = lfo_pt(e, l, NULL, 0), base = floor(pt);
    uint32_t salt = lfo_salt(e, l, NULL, 0);
    for (int i = 0; i < n; i++) w[i] = lfo_value(e, l, base + 2.0 * (double)i / (double)(n - 1) * 0.9999, salt);
    return (float)((pt - base) * 0.5);
}
/* a source for one note and layer: an LFO restarts with each note (RESTART) or runs free, and each layer is LAYER OFFSET x a quarter
 * cycle behind the one before; KEY is -1..1 around middle C (+-5 octaves); RANDOM is drawn per grain in spawn (0 here) */
static float vsrc(const silo_t *e, const voice_t *v, int L, int src) {
    switch (src) {
    case S_LFO1: case S_LFO2: {
        return lfo_src(e, src - S_LFO1, v, L); }   /* v0.5.2 */
    case S_ENV1: return v->menv[0];
    case S_ENV2: return v->menv[1];
    case S_VEL: return v->vraw;
    case S_KEY: return clampf((float)(v->note - 60) / 60.0f, -1, 1);
    case S_MOD: return e->mod;
    case S_PRESS: return v->press > e->chpress ? v->press : e->chpress;
    case S_BEND: return e->bend;
    default: return 0.0f;
    }
}
/* a layer's settings for one note with its modulation added (off: per kind, a sum of amount x source; full amount = half the knob's range,
 * pitch +-24 st) */

/* ---------------------------------------------------------------- the routing (new) */
static int newest_voice(const silo_t *e) {
    int n = -1;
    for (int i = 0; i < NVOICE; i++) if (e->v[i].on && (n < 0 || e->v[i].order > e->v[n].order)) n = i;
    return n;
}
/* once a block, before the grains: the slots in use; the block-wide destinations (filter, effects, LFO rates, scan speed, JITTER,
 * REVERSE) from the newest note's sources; KEY TRACK's note; then the LFOs and every note's ENV 1 / 2 move on by the block */
void mod_block(silo_t *e, int frames) {
    float bpm = e->bpm > 0 ? e->bpm : 120.0f;
    e->ppq_end = e->ppq + (double)frames * bpm / 60.0 / SR;
    e->ms_n = 0;
    for (int s = 0; s < NMOD; s++) {
        int src = stepped(e->val[P_MSRC1 + s], 0, MOD_NSRC - 1), dst = stepped(e->val[P_MDST1 + s], 0, MOD_NDST - 1);
        float amt = e->val[P_MAMT1 + s];
        e->slot_on[s] = src > 0 && dst > 0 && amt != 0.0f; e->slot_live[s] = 0.0f;
        if (!e->slot_on[s]) continue;
        int k = e->ms_n++;
        e->ms_src[k] = src; e->ms_kind[k] = MOD_DST_KIND[dst]; e->ms_grp[k] = MOD_DST_LAYER[dst]; e->ms_amt[k] = amt; e->ms_slot[k] = s;
    }
    memset(e->gm, 0, sizeof e->gm);
    int nw = newest_voice(e), held = -1;
    for (int i = 0; i < NVOICE; i++) if (e->v[i].on && e->v[i].gate && (held < 0 || e->v[i].order > e->v[held].order)) held = i;
    if (held >= 0) e->trk_note = (float)e->v[held].note; else if (nw >= 0) e->trk_note = (float)e->v[nw].note;
    if (e->ms_n) {
        float src[MOD_NSRC] = {0};
        src[S_LFO1] = e->lval[0]; src[S_LFO2] = e->lval[1]; src[S_MOD] = e->mod; src[S_BEND] = e->bend; src[S_PRESS] = e->chpress;
        if (nw >= 0) {
            const voice_t *v = &e->v[nw];
            src[S_ENV1] = v->menv[0]; src[S_ENV2] = v->menv[1]; src[S_VEL] = v->vraw; src[S_KEY] = clampf((float)(v->note - 60) / 60.0f, -1, 1);
            if (v->press > src[S_PRESS]) src[S_PRESS] = v->press;
            src[S_RAND] = v->rndn;
            src[S_LFO1] = lfo_src(e, 0, v, 0); src[S_LFO2] = lfo_src(e, 1, v, 0);
        }
        for (int k = 0; k < e->ms_n; k++) {
            float x = e->ms_amt[k] * src[e->ms_src[k]];
            if (e->ms_kind[k] >= MOD_NLK) e->gm[e->ms_kind[k]] += x;
            e->slot_live[e->ms_slot[k]] = clampf(x, -1, 1);
        }
    }
    for (int l = 0; l < 2; l++) {
        float rate = e->val[l ? P_L2RATE : P_L1RATE];
        float hz = e->val[l ? P_L2SYNC : P_L1SYNC] >= 0.5f ? bpm / 60.0f / SYNC_BEATS[sync_idx(rate)] : lfo_free_hz(rate);
        hz *= exp2f(clampf(e->gm[l ? MK_L2RATE : MK_L1RATE], -1, 1) * 4.0f);
        double step = (double)(hz * (float)frames / SR);
        e->lpt[l] += step;
        if (e->lpt[l] > 1e9) e->lpt[l] -= 1e9;
        e->lph[l] = (float)(e->lpt[l] - floor(e->lpt[l]));
        e->lval[l] = lfo_src(e, l, NULL, 0);
        for (int i = 0; i < NVOICE; i++) if (e->v[i].on) e->v[i].lpt[l] += step;
    }
    for (int i = 0; i < NVOICE; i++) {
        voice_t *v = &e->v[i];
        if (!v->on) continue;
        for (int m = 0; m < 2; m++) {
            int b = m ? P_E2A : P_E1A;
            float a = env_s(e->val[b]) * SR, d = env_s(e->val[b + 1]) * SR, s = e->val[b + 2], r = rel_s(e->val[b + 3]) * SR, n = (float)frames, x = v->menv[m];
            if (v->mst[m] == 0) { x += n / (a < 1 ? 1 : a); if (x >= 1.0f) { x = 1.0f; v->mst[m] = 1; } }
            else if (v->mst[m] == 1) { x -= (1.0f - s) * n / (d < 1 ? 1 : d); if (x <= s) { x = s; v->mst[m] = 2; } }
            else if (v->mst[m] == 2) x = s;
            else if (v->mst[m] == 3) { x -= v->mrel[m] * n / (r < 1 ? 1 : r); if (x <= 0.0f) { x = 0.0f; v->mst[m] = 4; } }
            else x = 0.0f;
            v->menv[m] = x;
        }
    }
}
/* one note's settings for group L: base with the grain destinations routed to it added (a full amount moves a knob half its range;
 * PITCH +-24 st; MORPH 8 shapes). RANDOM routings are not added here: rk gets their amounts, drawn per grain. Returns 0 when nothing
 * is routed to the group (out untouched: use base). */
int mod_group(const silo_t *e, const voice_t *v, int L, const group_t *base, group_t *out, float *rk) {
    float off[MOD_NLK] = {0};
    int any = 0, rnd = 0;
    for (int k = 0; k < MOD_NLK; k++) rk[k] = 0.0f;
    for (int k = 0; k < e->ms_n; k++) {
        if (e->ms_kind[k] >= MOD_NLK || (e->ms_grp[k] >= 0 && e->ms_grp[k] != L)) continue;
        if (e->ms_src[k] == S_RAND) { rk[e->ms_kind[k]] += e->ms_amt[k]; rnd = 1; }
        else { off[e->ms_kind[k]] += e->ms_amt[k] * vsrc(e, v, L, e->ms_src[k]); any = 1; }
    }
    if (!any && !rnd) return 0;
    *out = *base;
    if (!any) return 1;
    out->pos = e->val[P_POS1 + L] + off[MK_POS] * 0.5f;   /* clamped, or wrapped in SCAN, per grain */
    out->sprd = clampf(e->val[P_SPRD1 + L] + off[MK_SPRD] * 0.5f, 0, 1);
    out->size_v = clampf(e->val[P_SIZE1 + L] + off[MK_SIZE] * 0.5f, 0, 1);
    out->len = (int)(size_ms(out->size_v) * 0.001f * SR);
    if (out->len < 48) out->len = 48;
    out->dens_v = clampf(e->val[P_DENS1 + L] + off[MK_DENS] * 0.5f, 0, 1);
    out->gps = dens_gps(out->dens_v) * e->gov;
    float overlap = clampf(out->gps * (float)out->len / SR, 1.0f, (float)VGRAIN);
    out->gain = clampf(e->val[P_LEVEL1 + L] + off[MK_LEVEL] * 0.5f, 0, 1) * 0.55f / sqrtf(overlap);
    out->ratio = exp2f((e->val[P_PITCH1 + L] + off[MK_PITCH] * 24.0f + e->bend * e->val[P_BEND]) / 12.0f);
    out->pan = clampf(e->val[P_PAN1 + L] + off[MK_PAN] * 0.5f, 0, 1);
    out->pl = cosf(out->pan * 1.5707963f); out->pr = sinf(out->pan * 1.5707963f);
    out->morph = off[MK_MORPH] * 8.0f;
    return 1;
}
