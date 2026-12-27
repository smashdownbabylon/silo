/* SILO: filters, delay, reverb and the output stage.
 * flt_run, the delay lines, delay_tick and verb_tick come from SILO v0.15. With their
 * extras off, delay_tick (PING-PONG) and verb_tick (CLASSIC) are the default delay and reverb, and flt_run's SVF the main filter: the setup
 * and the block code driving them (fx_*) are new. The reverb's comb and all-pass lengths are Freeverb's published tunings (Jezar,
 * public domain). Copyright (c) 2026 helmz.stu, MIT License. Behaviour: spec/ENGINE.md "Filters and effects". */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "silo.h"
#include "silo_mod.h"

#define RUN4(k) (P_##k##2 == P_##k##1 + 1 && P_##k##3 == P_##k##1 + 2 && P_##k##4 == P_##k##1 + 3)
_Static_assert(RUN4(GFM) && RUN4(GFC) && RUN4(GFR) && RUN4(GFT) && RUN4(GFD) && RUN4(GFK), "group filter parameters");
_Static_assert(MK_GCUT2 == MK_GCUT1 + 1 && MK_GCUT4 == MK_GCUT1 + 3, "GROUP CUTOFF kinds");
const float DDIV_BEATS[14] = {0.125f, 1.0f / 6, 0.25f, 0.375f, 1.0f / 3, 0.5f, 0.75f, 2.0f / 3, 1.0f, 1.5f, 4.0f / 3, 2.0f, 3.0f, 4.0f};


/* MPC XL port (v0.7.0): a stereo filter of any model over a block, in place. fc Hz, res / type / drive 0..1. Drive first (as the main SVF:
 * softclip x (1 + 7 drive), level-compensated). Models: 0 SVF (LP > BP > HP), 1 LADDER (4 poles, resonance to self-oscillation; TYPE 24 dB >
 * 12 dB), 2 COMB (one period of fc; TYPE + / -: below half, positive feedback = all harmonics; from half, negative = odd ones, an octave
 * down), 3 VOWEL (3 formant band-passes; TYPE A E I O U, CUTOFF shifts them, RESONANCE narrows), 4 NOTCH (two notches, TYPE spreads them
 * up to an octave each way of fc; RESONANCE narrows). Every state passes through flush (no denormals) and stays bounded. */
void flt_run(flt_t *f, int model, float fc, float res, float type, float drive, float *bl, float *br, int n) {
    if (!(fc >= 20.0f)) fc = 20.0f;
    if (fc > 18000.0f) fc = 18000.0f;
    res = clampf(res, 0, 1); type = clampf(type, 0, 1);
    float dr = 1.0f + clampf(drive, 0, 1) * 7.0f, drc = 1.0f / sqrtf(dr);
    float *io[2] = {bl, br};
    switch (model) {
    default: case 0: {
        float g = tanf(3.14159265f * fc / SR), k = 2.0f - 1.96f * res, a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        float wl = type < 0.5f ? 1.0f - type * 2.0f : 0.0f, wb = type < 0.5f ? type * 2.0f : 2.0f - type * 2.0f, wh = type < 0.5f ? 0.0f : type * 2.0f - 1.0f;
        for (int c = 0; c < 2; c++) {
            float *x = io[c], s1 = f->s[c][0], s2 = f->s[c][1];
            for (int i = 0; i < n; i++) {
                float sx = softclip(x[i] * dr) * drc, v3 = sx - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
                s1 = flush(2.0f * v1 - s1); s2 = flush(2.0f * v2 - s2);
                x[i] = wl * v2 + wb * (v1 * k) + wh * (sx - k * v1 - v2);
            }
            f->s[c][0] = s1; f->s[c][1] = s2;
        }
        break; }
    case 1: {
        float fl = fc > 0.42f * SR ? 0.42f * SR : fc, g = tanf(3.14159265f * fl / SR), G = g / (1.0f + g), k = res * 3.9f, comp = 1.0f + k * 0.6f;
        for (int c = 0; c < 2; c++) {
            float *x = io[c], *st = f->s[c];
            for (int i = 0; i < n; i++) {
                float u = softclip(softclip(x[i] * dr) * drc - k * st[4]), y = u, y2 = 0.0f;
                for (int p = 0; p < 4; p++) { float v = (y - st[p]) * G, o = v + st[p]; st[p] = flush(o + v); y = o; if (p == 1) y2 = o; }
                st[4] = y;
                x[i] = (y * (1.0f - type) + y2 * type) * comp;
            }
        }
        break; }
    case 2: {
        if (!f->cb) break;
        float D = SR / fc;
        if (D < 2.0f) D = 2.0f;
        if (D > (float)(CMAX - 3)) D = (float)(CMAX - 3);
        float fb = res * 0.97f * (type < 0.5f ? 1.0f : -1.0f), out = 1.0f - 0.6f * fabsf(fb);
        int w = f->cw;
        for (int i = 0; i < n; i++) {
            float rp = (float)w - D;
            if (rp < 0) rp += (float)CMAX;
            int r0 = (int)rp, r1 = r0 + 1 >= CMAX ? 0 : r0 + 1;
            float fr = rp - (float)r0;
            for (int c = 0; c < 2; c++) {
                float *b = f->cb + c * CMAX, d = b[r0] + (b[r1] - b[r0]) * fr;
                f->dmp[c] = flush(f->dmp[c] + 0.6f * (d - f->dmp[c]));
                float y = softclip(softclip(io[c][i] * dr) * drc + fb * f->dmp[c]);
                b[w] = flush(y);
                io[c][i] = y * out;
            }
            if (++w >= CMAX) w = 0;
        }
        f->cw = w;
        break; }
    case 3: {
        static const float FMT[5][3] = {{800, 1150, 2900}, {350, 2000, 2800}, {270, 2140, 2950}, {450, 800, 2830}, {325, 700, 2700}};
        static const float FGN[5][3] = {{1.0f, 0.5f, 0.25f}, {1.0f, 0.3f, 0.2f}, {1.0f, 0.25f, 0.2f}, {1.0f, 0.6f, 0.1f}, {1.0f, 0.3f, 0.06f}};
        float pos = type * 4.0f;
        int i0 = (int)pos;
        if (i0 > 3) i0 = 3;
        float t = pos - (float)i0, shift = clampf(sqrtf(fc / 1660.0f), 0.3f, 3.0f), k = 1.0f / (3.0f + res * 17.0f);
        float a1[3], a2[3], a3[3], gn[3];
        for (int b = 0; b < 3; b++) {
            float F = (FMT[i0][b] + (FMT[i0 + 1][b] - FMT[i0][b]) * t) * shift;
            if (F < 50.0f) F = 50.0f;
            if (F > 0.42f * SR) F = 0.42f * SR;
            float g = tanf(3.14159265f * F / SR);
            a1[b] = 1.0f / (1.0f + g * (g + k)); a2[b] = g * a1[b]; a3[b] = g * a2[b];
            gn[b] = (FGN[i0][b] + (FGN[i0 + 1][b] - FGN[i0][b]) * t) * k * 1.6f;
        }
        for (int c = 0; c < 2; c++) {
            float *x = io[c], *st = f->s[c];
            for (int i = 0; i < n; i++) {
                float sx = softclip(x[i] * dr) * drc, o = 0.0f;
                for (int b = 0; b < 3; b++) {
                    float s1 = st[2 * b], s2 = st[2 * b + 1], v3 = sx - s2, v1 = a1[b] * s1 + a2[b] * v3, v2 = s2 + a2[b] * s1 + a3[b] * v3;
                    st[2 * b] = flush(2.0f * v1 - s1); st[2 * b + 1] = flush(2.0f * v2 - s2);
                    o += gn[b] * v1;
                }
                x[i] = o;
            }
        }
        break; }
    case 4: {
        float k = 2.0f - 1.96f * res, a1[2], a2[2], a3[2];
        for (int b = 0; b < 2; b++) {
            float F = fc * exp2f(b ? type : -type);
            if (F > 0.42f * SR) F = 0.42f * SR;
            float g = tanf(3.14159265f * F / SR);
            a1[b] = 1.0f / (1.0f + g * (g + k)); a2[b] = g * a1[b]; a3[b] = g * a2[b];
        }
        for (int c = 0; c < 2; c++) {
            float *x = io[c], *st = f->s[c];
            for (int i = 0; i < n; i++) {
                float y = softclip(x[i] * dr) * drc;
                for (int b = 0; b < 2; b++) {
                    float s1 = st[2 * b], s2 = st[2 * b + 1], v3 = y - s2, v1 = a1[b] * s1 + a2[b] * v3, v2 = s2 + a2[b] * s1 + a3[b] * v3;
                    st[2 * b] = flush(2.0f * v1 - s1); st[2 * b + 1] = flush(2.0f * v2 - s2);
                    y = y - k * v1;
                }
                x[i] = y;
            }
        }
        break; }
    }
}

/* ------------------------------------------------------------------------------------------------ MPC XL port (v0.8.0): delay and reverb */
static void dl_init(dline_t *d, int n) { d->b = calloc((size_t)n, sizeof(float)); d->n = d->b ? n : 0; d->w = 0; }
static inline void dl_push(dline_t *d, float x) { if (!d->n) return; d->b[d->w] = x; if (++d->w >= d->n) d->w = 0; }
static inline float dl_tap(const dline_t *d, int k) {   /* the sample pushed k pushes ago (1 = the last) */
    if (!d->n) return 0.0f;
    if (k < 1) k = 1;
    if (k > d->n) k = d->n;
    int i = d->w - k;
    if (i < 0) i += d->n;
    return d->b[i];
}
static inline float dl_tapf(const dline_t *d, float k) {
    if (!d->n) return 0.0f;
    if (k < 1.0f) k = 1.0f;
    if (k > (float)(d->n - 1)) k = (float)(d->n - 1);
    int k0 = (int)k;
    float f = k - (float)k0;
    return dl_tap(d, k0) * (1.0f - f) + dl_tap(d, k0 + 1) * f;
}
static inline float dl_ap(dline_t *d, float x, float g, float k) {   /* an all-pass of delay k */
    float vd = dl_tapf(d, k), u = x + g * vd;
    dl_push(d, flush(u));
    return vd - g * u;
}
#define PLS (SR / 29761.0f)   /* the plate's published delays are at 29761 Hz */
static void verb_alloc(verb_t *v) {
    memset(v, 0, sizeof *v);
    dl_init(&v->pre, (int)(0.25f * SR) + 8);
    for (int i = 0; i < 4; i++) dl_init(&v->dif[i], 1024);
    for (int i = 0; i < 8; i++) dl_init(&v->fd[i], 8192);
    dl_init(&v->ps, 4096);
    for (int c = 0; c < 2; c++) {
        dl_init(&v->pa[c], (int)(1000 * PLS) + 64); dl_init(&v->pd1[c], (int)(4500 * PLS) + 8);
        dl_init(&v->pa2[c], (int)(2700 * PLS) + 8); dl_init(&v->pd2[c], (int)(3800 * PLS) + 8);
    }
}
static void verb_free(verb_t *v) {
    free(v->pre.b);
    for (int i = 0; i < 4; i++) free(v->dif[i].b);
    for (int i = 0; i < 8; i++) free(v->fd[i].b);
    free(v->ps.b);
    for (int c = 0; c < 2; c++) { free(v->pa[c].b); free(v->pd1[c].b); free(v->pa2[c].b); free(v->pd2[c].b); }
}
/* the delay, one sample, when anything new is in use (the defaults run the old ping-pong code unchanged). o: in / out (the delay's mix
 * added). Times in samples: tl the left / both; the right at 3/4 in STEREO. The repeats pass TONE (dlpa) and LOW CUT (hp, 0 = none). */
static inline float dread(const float *b, float t, int w) {
    if (t < 1.0f) t = 1.0f;
    if (t > (float)(DMAX - 3)) t = (float)(DMAX - 3);
    float rp = (float)w - t;
    if (rp < 0) rp += (float)DMAX;
    int r0 = (int)rp;
    float rf = rp - (float)r0;
    if (r0 >= DMAX) r0 -= DMAX;
    int r1 = r0 + 1 >= DMAX ? 0 : r0 + 1;
    return b[r0] + (b[r1] - b[r0]) * rf;
}
static void delay_tick(silo_t *e, float *o, float dtime_t, int mode, float mod, float hp, float dfb, float dlpa, float dmix) {
    e->dcur += (dtime_t - e->dcur) * 0.0008f;
    e->dcur2 += (dtime_t * (mode == 1 ? 0.75f : 1.0f) - e->dcur2) * 0.0008f;
    float offl = 0.0f, offr = 0.0f;
    if (mod > 0.0f) {   /* wow (0.55 Hz, up to 8 ms) and flutter (5.3 Hz, up to 0.8 ms), only ever later; the right side swings the other way */
        e->dmph[0] += 0.55f / SR; if (e->dmph[0] >= 1.0f) e->dmph[0] -= 1.0f;
        e->dmph[1] += 5.3f / SR; if (e->dmph[1] >= 1.0f) e->dmph[1] -= 1.0f;
        float sa = sinf(6.2831853f * e->dmph[0]), sb = sinf(6.2831853f * e->dmph[1]);
        offl = mod * (0.004f * SR * (1.0f + sa) + 0.0004f * SR * (1.0f + sb));
        offr = mode == 2 ? offl : mod * (0.004f * SR * (1.0f - sa) + 0.0004f * SR * (1.0f - sb));
    }
    float tl = dread(e->dl[0], e->dcur + offl, e->dw), tr = dread(e->dl[1], (mode == 2 ? e->dcur : e->dcur2) + offr, e->dw);
    if (mode == 2) tr = tl;
    float in[2] = {mode == 0 ? tr : tl, mode == 0 ? tl : tr};   /* PING-PONG crosses */
    float a = hp > 0.0f ? 1.0f / (1.0f + 6.2831853f * hp / SR) : 0.0f;
    for (int c = 0; c < 2; c++) {
        e->dlp[c] = flush(e->dlp[c] + dlpa * (in[c] - e->dlp[c]));
        float y = e->dlp[c];
        if (hp > 0.0f) for (int st = 0; st < 2; st++) { float h = a * (e->dhpy[c][st] + y - e->dhpx[c][st]); e->dhpx[c][st] = y; e->dhpy[c][st] = flush(h); y = h; }   /* 12 dB / oct */
        float src = mode == 2 ? (o[0] + o[1]) * 0.5f : o[c];
        e->dl[c][e->dw] = flush(src + dfb * y);
    }
    if (++e->dw >= DMAX) e->dw = 0;
    o[0] += tl * dmix; o[1] += tr * dmix;
}
/* the reverb, one sample, when anything new is in use. rin: what feeds it (as CLASSIC's). rs: the left and right returns, to be added
 * x REVERB MIX like CLASSIC's. size / damp 0..1; frz: hold the tail; mod 0..1 */
static void verb_tick(silo_t *e, float rin, float *rs, int type, float size, float damp, float pre, float lowcut, float mod, int frz) {
    verb_t *v = &e->vb;
    if (pre > 0.0f) { dl_push(&v->pre, rin); rin = dl_tapf(&v->pre, pre * 0.25f * SR); }
    if (lowcut > 0.0f) {
        float a = 1.0f / (1.0f + 6.2831853f * lcut_hz(lowcut) / SR), h = a * (v->hpy + rin - v->hpx);
        v->hpx = rin; v->hpy = flush(h); rin = h;
    }
    if (frz) rin = 0.0f;
    rs[0] = rs[1] = 0.0f;
    if (type == 0) {   /* CLASSIC with modulation / freeze: Freeverb's combs, read up to 12 samples early, swaying */
        float vfb = frz ? 1.0f : 0.70f + 0.28f * size, vd = frz ? 0.0f : damp * 0.4f;
        if (frz) mod = 0.0f;   /* frozen: whole-sample reads, nothing lost a pass */
        if (mod > 0.0f) { v->cph += 0.37f / SR; if (v->cph >= 1.0f) v->cph -= 1.0f; }
        for (int s = 0; s < 2; s++) {
            for (int c = 0; c < 8; c++) {
                float *b = e->comb[s][c];
                int idx = e->ci[s][c], len = e->clen[s][c];
                float ov = b[idx];
                if (mod > 0.0f) {
                    float m = mod * 6.0f * (1.0f + sinf(6.2831853f * (v->cph + (float)(c + 4 * s) * 0.0917f)));
                    int m0 = (int)m; float mf = m - (float)m0;
                    int i0 = idx + m0, i1 = i0 + 1;
                    while (i0 >= len) i0 -= len;
                    while (i1 >= len) i1 -= len;
                    ov = b[i0] * (1.0f - mf) + b[i1] * mf;
                }
                e->cf[s][c] = flush(ov * (1.0f - vd) + e->cf[s][c] * vd);
                b[idx] = flush(rin + e->cf[s][c] * vfb);
                if (++idx >= len) idx = 0;
                e->ci[s][c] = idx;
                rs[s] += ov;
            }
            for (int a = 0; a < 4; a++) {
                float *b = e->ap[s][a];
                int idx = e->ai[s][a];
                float bo = b[idx], inp = rs[s];
                rs[s] = bo - inp;
                b[idx] = flush(inp + bo * 0.5f);
                if (++idx >= e->alen[s][a]) idx = 0;
                e->ai[s][a] = idx;
            }
        }
        return;
    }
    /* input diffusion (the plate's four; the networks share them) */
    static const float DIF[4] = {142, 107, 379, 277};
    float x = rin;
    if (type == 3) { v->pbw += (x - v->pbw) * 0.9995f; x = v->pbw; }
    for (int i = 0; i < 4; i++) x = dl_ap(&v->dif[i], x, i < 2 ? 0.75f : 0.625f, floorf(DIF[i] * PLS));
    if (type == 3) {   /* PLATE (Dattorro): two tank halves feeding each other */
        float decay = frz ? 1.0f : 0.4f + 0.55f * size, dmp = frz ? 0.0f : 0.05f + damp * 0.65f;
        v->pph += 1.0f / SR; if (v->pph >= 1.0f) v->pph -= 1.0f;
        float ex = frz ? 0.0f : mod * 16.0f * PLS;
        float back[2] = {dl_tap(&v->pd2[1], (int)(3163 * PLS)), dl_tap(&v->pd2[0], (int)(3720 * PLS))};
        static const float AP1[2] = {672, 908}, D1[2] = {4453, 4217}, AP2[2] = {1800, 2656};
        for (int c = 0; c < 2; c++) {
            float t = x + decay * back[c];
            float m = ex * (1.0f + sinf(6.2831853f * (v->pph + 0.25f * (float)c)));
            t = dl_ap(&v->pa[c], t, -0.7f, floorf(AP1[c] * PLS) + m);
            dl_push(&v->pd1[c], t);
            t = dl_tap(&v->pd1[c], (int)(D1[c] * PLS));
            v->plp[c] = flush(t * (1.0f - dmp) + v->plp[c] * dmp);
            t = v->plp[c] * decay;
            t = dl_ap(&v->pa2[c], t, 0.5f, floorf(AP2[c] * PLS));
            dl_push(&v->pd2[c], frz ? t : flush(t));
        }
        #define TP(d, k) dl_tap(&v->d, (int)((float)(k) * PLS))
        rs[0] = TP(pd1[1], 266) + TP(pd1[1], 2974) - TP(pa2[1], 1913) + TP(pd2[1], 1996) - TP(pd1[0], 1990) - TP(pa2[0], 187) - TP(pd2[0], 1066);
        rs[1] = TP(pd1[0], 353) + TP(pd1[0], 3627) - TP(pa2[0], 1228) + TP(pd2[0], 2673) - TP(pd1[1], 2111) - TP(pa2[1], 335) - TP(pd2[1], 121);
        #undef TP
        rs[0] *= 16.8f; rs[1] *= 16.8f;   /* about CLASSIC's level */
        return;
    }
    /* ROOM, HALL, SHIMMER: 8 delay lines, a Householder mix, a low-pass and a gain per line from the decay time */
    static const float RM[8] = {11.3f, 13.7f, 17.9f, 19.3f, 23.1f, 27.7f, 29.3f, 31.9f}, HL[8] = {41, 47, 53, 59, 67, 73, 79, 89};
    const float *base = type == 1 ? RM : HL;
    float scale = type == 1 ? 0.6f + 1.2f * size : 0.6f + 0.9f * size;
    float rt = type == 1 ? 0.25f + 2.0f * size : type == 2 ? 1.0f + 11.0f * size * size : 4.0f + 16.0f * size;
    float dmp = frz ? 0.0f : (type == 1 ? 0.2f : 0.05f) + damp * 0.75f;
    float depth = frz ? 0.0f : mod * (type == 1 ? 4.0f : 12.0f);
    if (depth > 0.0f) { v->fph += 0.29f / SR; if (v->fph >= 1.0f) v->fph -= 1.0f; }
    float o[8], y[8], sum = 0.0f;
    for (int i = 0; i < 8; i++) {
        float len = floorf(base[i] * 0.001f * SR * scale);   /* whole samples: a frozen tail loses nothing a pass */
        float m = depth > 0.0f ? depth * (1.0f + sinf(6.2831853f * (v->fph + 0.125f * (float)i))) : 0.0f;
        o[i] = dl_tapf(&v->fd[i], len + m);
        v->flp[i] = flush(v->flp[i] + (o[i] - v->flp[i]) * (1.0f - dmp));
        float g = frz ? 1.0f : powf(10.0f, -3.0f * len / (rt * SR));
        y[i] = v->flp[i] * g; sum += y[i];
    }
    float sh = 0.0f;
    if (type == 4) {   /* SHIMMER: the network's sound an octave up, two crossfading read heads */
        float mono = (o[0] + o[1] + o[2] + o[3] + o[4] + o[5] + o[6] + o[7]) * 0.125f;
        dl_push(&v->ps, mono);
        v->psp += 1.0f / 2048.0f; if (v->psp >= 1.0f) v->psp -= 1.0f;
        for (int h = 0; h < 2; h++) {
            float p = v->psp + 0.5f * (float)h; if (p >= 1.0f) p -= 1.0f;
            float wnd = sinf(3.14159265f * p);
            sh += dl_tapf(&v->ps, 2.0f + 2048.0f * (1.0f - p)) * wnd * wnd;
        }
    }
    static const float SG[8] = {1, -1, 1, -1, -1, 1, -1, 1};
    for (int i = 0; i < 8; i++) {
        float z = y[i] - 0.25f * sum + x * SG[i] * 0.5f;
        if (type == 4 && !frz) z = softclip(0.93f * z + 0.3f * sh * SG[(i + 3) & 7]);   /* 0.93^2 + 0.3^2 < 1: no runaway */
        dl_push(&v->fd[i], flush(z));
    }
    rs[0] = (o[0] - o[1] + o[2] - o[3] + o[4] - o[5] + o[6] - o[7]) * 0.6f;
    rs[1] = (o[0] + o[1] - o[2] - o[3] + o[4] + o[5] - o[6] - o[7]) * 0.6f;
    float gain = type == 1 ? 35.0f : type == 2 ? 31.0f : 40.0f;   /* about CLASSIC's level (measured: noise in, the steady return) */
    rs[0] *= gain; rs[1] *= gain;
}


/* ---------------------------------------------------------------- set up (new) */
static const int COMB_T[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617}, AP_T[4] = {556, 441, 341, 225}, SPREAD = 23;
int fx_init(silo_t *e) {
    int ok = 1;
    for (int c = 0; c < 2; c++) { e->dl[c] = calloc(DMAX, sizeof(float)); ok &= e->dl[c] != NULL; }
    for (int s = 0; s < 2; s++) {
        for (int c = 0; c < 8; c++) { e->clen[s][c] = COMB_T[c] + s * SPREAD; e->comb[s][c] = calloc((size_t)e->clen[s][c], sizeof(float)); ok &= e->comb[s][c] != NULL; }
        for (int a = 0; a < 4; a++) { e->alen[s][a] = AP_T[a] + s * SPREAD; e->ap[s][a] = calloc((size_t)e->alen[s][a], sizeof(float)); ok &= e->ap[s][a] != NULL; }
    }
    verb_alloc(&e->vb);
    e->mf.cb = calloc(2 * CMAX, sizeof(float));
    for (int L = 0; L < NGROUP; L++) e->gf[L].cb = calloc(2 * CMAX, sizeof(float));
    e->fcut = cut_hz(e->val[P_CUT]);
    e->dcur = e->dcur2 = dly_ms(e->val[P_DTIME]) * 0.001f * SR;
    return ok;
}
void fx_free(silo_t *e) {
    for (int c = 0; c < 2; c++) free(e->dl[c]);
    for (int s = 0; s < 2; s++) { for (int c = 0; c < 8; c++) free(e->comb[s][c]); for (int a = 0; a < 4; a++) free(e->ap[s][a]); }
    verb_free(&e->vb);
    free(e->mf.cb);
    for (int L = 0; L < NGROUP; L++) free(e->gf[L].cb);
}
static void flt_clear(flt_t *f) { memset(f->s, 0, sizeof f->s); f->dmp[0] = f->dmp[1] = 0; f->fc = 0; f->cw = 0; if (f->cb) memset(f->cb, 0, 2 * CMAX * sizeof(float)); }
static float key_track(const silo_t *e, float fc, float amount) {
    return amount > 0.0f ? clampf(fc * exp2f(amount * (e->trk_note - 60.0f) / 12.0f), 20.0f, 18000.0f) : fc;
}

/* ---------------------------------------------------------------- the block (new) */
/* GROUP FILTERs: a group with one on played its grains into e->gb; each runs on them (and rings on half a second after its group's last
 * grain, then stops and starts clean next time), then joins the mix */
void fx_group_filters(silo_t *e, float *mixL, float *mixR, const unsigned char *used, int frames) {
    const float *gm = e->gm;
    for (int L = 0; L < NGROUP; L++) {
        int m = stepped(e->val[P_GFM1 + L], 0, FILTER_NMODEL);
        flt_t *f = &e->gf[L];
        if (m > 0) { if (used[L]) e->gtail[L] = (int)(0.5f * SR); else if (e->gtail[L] > 0) e->gtail[L] -= frames; }
        if (m == 0 || e->gtail[L] <= 0) { e->gtail[L] = 0; if (e->gf_on[L]) { flt_clear(f); e->gf_on[L] = 0; } continue; }
        e->gf_on[L] = 1;
        float fc = key_track(e, cut_hz(clampf(e->val[P_GFC1 + L] + (gm[MK_NCUT] + gm[MK_GCUT1 + L]) * 0.5f, 0, 1)), e->val[P_GFK1 + L]);
        f->fc = f->fc <= 0.0f ? fc : f->fc + (fc - f->fc) * 0.35f;
        flt_run(f, m - 1, f->fc, e->val[P_GFR1 + L] + gm[MK_NRES] * 0.5f, e->val[P_GFT1 + L], e->val[P_GFD1 + L] + gm[MK_NDRIVE] * 0.5f, e->gb[L][0], e->gb[L][1], frames);
        for (int i = 0; i < frames; i++) { mixL[i] += e->gb[L][0][i]; mixR[i] += e->gb[L][1][i]; }
    }
}
/* the main filter, the delay, the reverb, width and volume, into out (interleaved float) */
void fx_out(silo_t *e, float *mixL, float *mixR, int any_grain, float *out, int frames) {
    const float *gm = e->gm;
    float bpm = e->bpm > 0 ? e->bpm : 120.0f;
    /* the main filter: the SVF always (fully open it still shapes the very top), the other models for half a second after the last grain */
    float target = key_track(e, cut_hz(clampf(e->val[P_CUT] + gm[MK_CUT] * 0.5f, 0, 1)), e->val[P_FKEY]);
    e->fcut += (target - e->fcut) * 0.35f;
    float fc = e->fcut > 18000.0f ? 18000.0f : e->fcut, res = clampf(e->val[P_RES] + gm[MK_RES] * 0.5f, 0, 1), drive = clampf(e->val[P_DRIVE] + gm[MK_DRIVE] * 0.5f, 0, 1);
    int model = stepped(e->val[P_FMODEL], 0, FILTER_NMODEL - 1);
    if (model == 0) flt_run(&e->msvf, 0, fc, res, e->val[P_FTYPE], drive, mixL, mixR, frames);
    else {
        if (any_grain) e->mtail = (int)(0.5f * SR); else if (e->mtail > 0) e->mtail -= frames;
        if (e->mtail > 0) { e->mf_on = 1; flt_run(&e->mf, model, fc, res, e->val[P_FTYPE], drive, mixL, mixR, frames); }
        else { e->mtail = 0; if (e->mf_on) { flt_clear(&e->mf); e->mf_on = 0; } }
    }
    /* delay */
    int dmode = stepped(e->val[P_DMODE], 0, 2);
    float dtime = (e->val[P_DSYNC] >= 0.5f ? DDIV_BEATS[stepped(clampf(e->val[P_DTIME], 0, 1) * 13.0f, 0, 13)] * 60.0f / bpm : dly_ms(e->val[P_DTIME]) * 0.001f) * SR;
    float dfb = clampf(e->val[P_DFB] + gm[MK_DFB] * 0.5f, 0, 1) * 0.92f, dmix = clampf(e->val[P_DMIX] + gm[MK_DMIX] * 0.5f, 0, 1);
    float tone = e->val[P_DTONE], dlpa = 0.04f + 0.95f * tone * tone, dhp = e->val[P_DLOW] >= 0.005f ? lcut_hz(e->val[P_DLOW]) : 0.0f;
    if (dmode != 1) e->dcur2 = e->dcur;   /* STEREO's right time starts from the left's */
    /* reverb */
    int vtype = stepped(e->val[P_VTYPE], 0, REVERB_NTYPE - 1);
    float vmix = clampf(e->val[P_VMIX] + gm[MK_VMIX] * 0.5f, 0, 1) * 3.0f, vlow = e->val[P_VLOW] >= 0.005f ? e->val[P_VLOW] : 0.0f;
    e->vfrz_on = clampf(e->val[P_VFRZ] + gm[MK_VFRZ], 0, 1) >= 0.5f;
    float vol = e->val[P_VOL] * 1.3f, side = e->val[P_WIDTH] * 1.25f;
    for (int i = 0; i < frames; i++) {
        float o[2] = {mixL[i], mixR[i]}, rs[2];
        delay_tick(e, o, dtime, dmode, e->val[P_DMOD], dhp, dfb, dlpa, dmix);
        verb_tick(e, (o[0] + o[1]) * 0.015f, rs, vtype, e->val[P_VSIZE], e->val[P_VDAMP], e->val[P_VPRE], vlow, e->val[P_VMOD], e->vfrz_on);
        o[0] += rs[0] * vmix; o[1] += rs[1] * vmix;
        float m = (o[0] + o[1]) * 0.5f, sd = (o[0] - o[1]) * 0.5f * side;
        out[i * 2] = softclip((m + sd) * vol) * (32760.0f / 32768.0f);
        out[i * 2 + 1] = softclip((m - sd) * vol) * (32760.0f / 32768.0f);
    }
}
