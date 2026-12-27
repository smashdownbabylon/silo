/* SILO: the sound core. Notes and their envelopes, when grains start, and the grains themselves; then the output stage.
 * Copyright (c) 2026 helmz.stu, MIT License. Behaviour: spec/ENGINE.md (written from it).
 * S2: modulation (silo_mod.c), TONE and GRAIN ALGO here, filters and effects (silo_fx.c). The TONE / ALGO helpers below (tone_scan_move,
 * follow_u, algo_renew, algo_steps, tone_cycles, tone_formant_st, arate_*) come from SILO v0.15. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "silo.h"
#include "silo_mod.h"

/* ---------------------------------------------------------------- curves (spec/ENGINE.md "Curves") */
static inline float gxf_ms(float v) { return 0.5f * powf(40.0f, v); }
static inline float sxf_ms(float v) { return powf(1000.0f, v); }
static float scan_speed(float v) {
    if (fabsf(v) < 0.04f) return 0.0f;
    if (fabsf(v - 1.0f) < 0.04f) return 1.0f;
    if (fabsf(v + 1.0f) < 0.04f) return -1.0f;
    return v;
}
static const float PULSE_BEATS[16] = {4, 3, 2, 4.0f / 3, 1.5f, 1, 2.0f / 3, 0.75f, 0.5f, 1.0f / 3, 0.375f, 0.25f, 1.0f / 6, 0.125f, 1.0f / 12, 0.0625f};

/* per-group parameter indexes */
#define G4(k) {P_##k##1, P_##k##2, P_##k##3, P_##k##4}
static const int K_POS[4] = G4(POS), K_SIZE[4] = G4(SIZE), K_DENS[4] = G4(DENS), K_PITCH[4] = G4(PITCH), K_LEVEL[4] = G4(LEVEL),
    K_SPRD[4] = G4(SPRD), K_PAN[4] = G4(PAN), K_ATK[4] = G4(ATK), K_DEC[4] = G4(DEC), K_SUS[4] = G4(SUS), K_REL[4] = G4(REL),
    K_GMODE[4] = G4(GMODE), K_GDIR[4] = G4(GDIR), K_SSPD[4] = G4(SSPD), K_MUTE[4] = G4(MUTE), K_GEMODE[4] = G4(GEMODE),
    K_GEA[4] = G4(GEA), K_GED[4] = G4(GED), K_GES[4] = G4(GES), K_GER[4] = G4(GER), K_GECRV[4] = G4(GECRV), K_GSEL[4] = G4(GSEL), K_GMORPH[4] = G4(GMORPH),
    K_TONE[4] = G4(TONE), K_GALG[4] = G4(GALG), K_GRATE[4] = G4(GRATE), K_GASPD[4] = G4(GASPD), K_GALEN[4] = G4(GALEN), K_GFM[4] = G4(GFM);

/* ---------------------------------------------------------------- random numbers: PCG32 (O'Neill), one stream per instance */
static uint32_t rnd_u32(silo_t *e) {
    uint32_t x = e->rng;
    e->rng = x * 747796405u + 2891336453u;
    uint32_t w = ((x >> ((x >> 28) + 4u)) ^ x) * 277803737u;
    return (w >> 22) ^ w;
}
static inline float rnd01(silo_t *e) { return (float)(rnd_u32(e) >> 8) * (1.0f / 16777216.0f); }
static inline float rnd11(silo_t *e) { return rnd01(e) * 2.0f - 1.0f; }

/* ---------------------------------------------------------------- TONE and GRAIN ALGO helpers (moved) */
static float tone_cycles(float v) { return 0.5f * powf(64.0f, v); }      /* 0.5 .. 32 cycles; 0.5 = 4 cycles */
static float tone_formant_st(float v) { return (v - 0.5f) * 48.0f; }    /* -24 .. +24 st; 0.5 = the note */
#define TONE_C3_HZ 261.62556f   /* note 60 (MPC's C3), the note a sample plays at its own speed */
static int arate_grains(float v) { if (v >= 0.5f) return 0; int k = (int)(exp2f(v / 0.5f * 6.0f) + 0.5f); return k < 1 ? 1 : k > 64 ? 64 : k; }   /* 0: on the tempo */
static int arate_sync(float v) { int k = 3 + (int)((v - 0.5f) / 0.5f * 13.0f + 0.5f); return k < 3 ? 3 : k > 16 ? 16 : k; }   /* SYNC_BEATS index */
/* v0.12.0: TONE in SCAN: where to move the held read point. Near `want`, the start whose next ~23 ms looks most like what plays now (from
 * `from`): a move lands in step with the sample's own cycles, so the alike grains keep the note's pitch (WSOLA). Coarse search (every 4th
 * sample, lags in 2s, over +-600 samples: a cycle down to ~73 Hz), then the best +-2 sample by sample. */
#define TS_HOLD 0.06f
static float tone_scan_move(const sample_t *a, float from, float want) {
    int n = a->n, f0 = (int)(from * (float)n), w0 = (int)(want * (float)n), R = 600, W = 1024;
    if (n < 4 * W) return want;
    #define TS_AT(i) a->d[(((i) % n) + n) % n]
    double best = -1e30; int bl = 0;
    for (int pass = 0; pass < 2; pass++) {
        int lo = pass ? bl - 2 : -R, hi = pass ? bl + 2 : R, st = pass ? 1 : 2, c0 = bl;
        for (int l = lo; l <= hi; l += st) {
            if (pass && l == c0 && best > -1e30) continue;
            double xy = 0, yy = 0;
            for (int i = 0; i < W; i += 4) { float x = TS_AT(f0 + i), y = TS_AT(w0 + l + i); xy += x * y; yy += y * y; }
            double sc = xy / sqrt(yy + 1e-9);
            if (sc > best) { best = sc; bl = l; }
        }
    }
    #undef TS_AT
    return wrap01((float)(w0 + bl) / (float)n);
}

/* v0.12.0: GRAIN ALGO FOLLOW: the sample's loudness around the read point (32 reads over ~23 ms) against the sample's own average loudness
 * (measured once per sample, 4096 reads): 6 dB under it -> -1, 6 dB over -> +1, so quiet and loud samples both use the whole range */
static float follow_u(const sample_t *a, float at) {
    int n = a->n, c = (int)(at * (float)n);
    double sum = 0;
    for (int k = 0; k < 32; k++) { int i = c + (k - 16) * 32; i %= n; if (i < 0) i += n; sum += (double)a->d[i] * a->d[i]; }
    float db = 20.0f * log10f(sqrtf((float)(sum / 32.0)) + 1e-6f);
    return clampf((db - a->avg_db) / 6.0f, -1, 1);
}
/* v0.12.0: GRAIN ALGO: a new value for group L of note v (STEP random, WALK a move from the last, PATTERN the next of 8, FOLLOW the sample) */
static void algo_renew(silo_t *e, voice_t *v, int L, int alg, const sample_t *a, float at) {
    switch (alg) {
    case 1: v->aval[L] = rnd01(e) * 2.0f - 1.0f; break;
    case 2: { float x = v->aval[L] + (rnd01(e) * 2.0f - 1.0f) * 0.4f; if (x > 1.0f) x = 2.0f - x; if (x < -1.0f) x = -2.0f - x; v->aval[L] = x; break; }
    case 3: v->aval[L] = e->apat[L][v->aidx[L]++ & 7]; break;
    case 4: v->aval[L] = follow_u(a, at); break;
    default: v->aval[L] = 0.0f; break;
    }
}
static float algo_steps(float st, int mode) {   /* ALGO STEPS: the speed free, in octaves, or the nearest octave or fifth */
    if (mode == 1) return 12.0f * roundf(st / 12.0f);
    if (mode == 2) { float best = 0.0f; for (int k = -3; k <= 2; k++) for (int f = 0; f <= 7; f += 7) { float c = (float)(k * 12 + f); if (fabsf(c - st) < fabsf(best - st)) best = c; } return best; }
    return st;
}

/* ---------------------------------------------------------------- set up, settings */
static void build_windows(silo_t *e) {
    build_window(e->win, e->val[P_SHAPE]);
    for (int L = 0; L < NGROUP; L++) build_env_window(e->gwin[L], e->val[K_GEA[L]], e->val[K_GED[L]], e->val[K_GES[L]], e->val[K_GER[L]], e->val[K_GECRV[L]]);
}
void core_init(silo_t *e) {
    shapes_init();
    /* the same grains every time, as v0.15.4 (tests and renders repeat); SILO_SEED (tests only) picks another sequence */
    const char *seed = getenv("SILO_SEED");
    e->rng = 0x853c49e6u + (seed ? (uint32_t)strtoul(seed, NULL, 10) * 2654435761u : 0u);
    e->gov = 1.0f;
    e->bpm = 120.0f; e->ppq = 0;
    e->trk_note = 60.0f;
    for (int L = 0; L < NGROUP; L++) for (int k = 0; k < 8; k++) {   /* GRAIN ALGO PATTERN values, from a fixed hash of group and step */
        uint32_t h = (uint32_t)(L * 8 + k + 1) * 2654435761u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
        e->apat[L][k] = (float)(h & 0xffff) / 32767.5f - 1.0f;
    }
    build_windows(e);
}
/* a setting changed (i < 0: all of them, a project or a preset): the envelope tables it feeds are rebuilt at the next block */
void core_settings_changed(silo_t *e, int i) {
    int w = i < 0 || i == P_SHAPE;
    for (int L = 0; L < NGROUP; L++) w |= i == K_GEA[L] || i == K_GED[L] || i == K_GES[L] || i == K_GER[L] || i == K_GECRV[L];
    if (w) e->win_dirty = 1;
}

/* ---------------------------------------------------------------- notes */
static void voice_on(silo_t *e, int note, int vel) {
    int vi = -1;
    for (int i = 0; i < NVOICE && vi < 0; i++) if (e->v[i].on && e->v[i].gate && e->v[i].note == note) vi = i;   /* the same note: restart it */
    for (int i = 0; i < NVOICE && vi < 0; i++) if (!e->v[i].on) vi = i;
    if (vi < 0) {   /* steal the quietest releasing voice, else the oldest */
        float q = 2.0f;
        for (int i = 0; i < NVOICE; i++) if (!e->v[i].gate && e->v[i].loudest < q) { q = e->v[i].loudest; vi = i; }
        if (vi < 0) { uint32_t o = UINT32_MAX; for (int i = 0; i < NVOICE; i++) if (e->v[i].order < o) { o = e->v[i].order; vi = i; } }
    }
    voice_t *v = &e->v[vi];
    memset(v, 0, sizeof *v);
    v->on = 1; v->gate = 1; v->note = note;
    v->vraw = (float)vel / 127.0f;
    v->vel = 0.35f + 0.65f * v->vraw;
    v->order = ++e->order;
    v->rndn = rnd11(e);   /* RANDOM for the block-wide destinations; ENV 1 / 2 and the LFO phases start at 0 */
}
static void voice_release(voice_t *v) {
    v->gate = 0; v->held = 0;
    for (int L = 0; L < NGROUP; L++) { v->stage[L] = 3; v->rel_from[L] = v->env[L]; }
    for (int m = 0; m < 2; m++) if (v->mst[m] < 3) { v->mst[m] = 3; v->mrel[m] = v->menv[m]; }
}
static void voice_off(silo_t *e, int note) {
    for (int i = 0; i < NVOICE; i++) {
        voice_t *v = &e->v[i];
        if (v->on && v->gate && v->note == note) { if (e->sustain) v->held = 1; else voice_release(v); }
    }
}
void core_midi(silo_t *e, const uint8_t *m, int n) {
    if (n < 1) return;
    int st = m[0] & 0xf0;
    if (st == 0x90 && n >= 3) { if (m[2]) voice_on(e, m[1], m[2]); else voice_off(e, m[1]); }
    else if (st == 0x80 && n >= 3) voice_off(e, m[1]);
    else if (st == 0xe0 && n >= 3) e->bend = (float)((m[1] | (m[2] << 7)) - 8192) / 8192.0f;
    else if (st == 0xd0 && n >= 2) e->chpress = m[1] / 127.0f;
    else if (st == 0xa0 && n >= 3) { for (int i = 0; i < NVOICE; i++) if (e->v[i].on && e->v[i].note == m[1]) e->v[i].press = m[2] / 127.0f; }
    else if (st == 0xb0 && n >= 3) {
        if (m[1] == 64) {
            int down = m[2] >= 64;
            if (!down && e->sustain) for (int i = 0; i < NVOICE; i++) if (e->v[i].on && e->v[i].held) voice_release(&e->v[i]);
            e->sustain = down;
        } else if (m[1] == 1) e->mod = m[2] / 127.0f;
        else if (m[1] == 120 || m[1] == 123) for (int i = 0; i < NVOICE; i++) if (e->v[i].on) voice_release(&e->v[i]);
    }
}

/* each voice's four envelopes for this block, sample by sample; a voice whose four have ended is freed */
static void run_envelopes(silo_t *e, int frames) {
    for (int vi = 0; vi < NVOICE; vi++) {
        voice_t *v = &e->v[vi];
        if (!v->on) { memset(e->envb[vi], 0, sizeof e->envb[vi]); continue; }
        int alive = 0; float loud = 0;
        for (int L = 0; L < NGROUP; L++) {
            float a = env_s(e->val[K_ATK[L]]) * SR, d = env_s(e->val[K_DEC[L]]) * SR, s = e->val[K_SUS[L]], r = rel_s(e->val[K_REL[L]]) * SR;
            float up = 1.0f / (a < 1 ? 1 : a), down = (1.0f - s) / (d < 1 ? 1 : d), out = v->rel_from[L] / (r < 1 ? 1 : r);
            float x = v->env[L]; int stg = v->stage[L];
            float *b = e->envb[vi][L];
            for (int i = 0; i < frames; i++) {
                if (stg == 0) { x += up; if (x >= 1.0f) { x = 1.0f; stg = 1; } }
                else if (stg == 1) { x -= down; if (x <= s) { x = s; stg = 2; } }
                else if (stg == 3) { x -= out; if (x <= 0.0005f) { x = 0.0f; stg = 4; } }
                else if (stg == 4) x = 0.0f;
                b[i] = x;
            }
            v->env[L] = x; v->stage[L] = stg;
            alive |= stg != 4;
            if (x > loud) loud = x;
        }
        v->loudest = loud;
        if (!alive) v->on = 0;
    }
}

/* ---------------------------------------------------------------- grains */
static int sxf_len(const silo_t *e, int n) {
    float v = e->val[P_SXF];
    if (v < 0.001f) return 0;
    int x = (int)(sxf_ms(v) * 0.001f * SR + 0.5f);
    if (x > n / 4) x = n / 4;
    return x < 2 ? 0 : x;
}
/* past the end (forward) or before the loop start (backward): around the loop, which with SAMPLE XFADE is n - xn long */
static inline float wrap_pos(float pos, float inc, int n, int xn) {
    if (xn) {
        if (inc >= 0.0f) return pos >= (float)n ? pos - (float)(n - xn) : pos;
        return pos < (float)xn ? pos + (float)(n - xn) : pos;
    }
    return pos >= (float)n ? pos - (float)n : pos < 0.0f ? pos + (float)n : pos;
}
/* a free slot near the last one used; with none near (the pool is full) the grain nearest its end is taken over, so a new grain is
 * never lost (one near its end is almost silent) */
static grain_t *grain_slot(silo_t *e) {
    int best = -1; float most = -1.0f;
    for (int k = 0; k < 48; k++) {
        int i = (e->gnext + k) % NGRAIN;
        grain_t *g = &e->g[i];
        if (!g->on) { best = i; break; }
        float done = (float)g->age / (float)(g->len > 0 ? g->len : 1);
        if (done > most) { most = done; best = i; }
    }
    e->gnext = (best + 1) % NGRAIN;
    return &e->g[best];
}
/* one grain. rk: the RANDOM routings' amounts for this note and group (NULL: none), drawn here, a new value per grain;
 * alg: GRAIN ALGO's speed (semitones) and length factor for this grain (NULL: off) */
static grain_t *grain_start(silo_t *e, const group_t *gs, int L, int vi, int at_sample, float note_ratio, float vel, float read, int scan, int maxlen,
                            const float *rk, const float *alg) {
    grain_t *g = grain_slot(e);
    const sample_t *s = gs->s;
    int n = s->n, len = gs->len;
    float spread = clampf(gs->sprd + e->mod * 0.5f, 0, 1), gmul = 1.0f, pl = gs->pl, pr = gs->pr;
    if (rk) {
        if (rk[MK_SPRD] != 0.0f) spread = clampf(spread + rnd11(e) * rk[MK_SPRD] * 0.5f, 0, 1);
        if (rk[MK_POS] != 0.0f) read += rnd11(e) * rk[MK_POS] * 0.5f;
        if (rk[MK_SIZE] != 0.0f) { len = (int)((float)len * exp2f(rnd11(e) * rk[MK_SIZE] * 2.0f)); if (len < 48) len = 48; }
        if (rk[MK_LEVEL] != 0.0f) gmul = clampf(1.0f + rnd11(e) * rk[MK_LEVEL], 0, 2);
        if (rk[MK_PAN] != 0.0f) { float pn = clampf(gs->pan + rnd11(e) * rk[MK_PAN] * 0.5f, 0, 1); pl = cosf(pn * 1.5707963f); pr = sinf(pn * 1.5707963f); }
    }
    if (alg) { len = (int)((float)len * alg[1] + 0.5f); if (len < 8) len = 8; }
    if (maxlen > 0 && len > maxlen) len = maxlen < 48 ? 48 : maxlen;
    float p = read + rnd11(e) * spread * 0.25f;
    p = scan ? wrap01(p) : clampf(p, 0.0f, 0.9999f);
    float inc = gs->ratio * note_ratio * exp2f(rnd11(e) * e->jitt * (2.0f / 12.0f));
    if (rk && rk[MK_PITCH] != 0.0f) inc *= exp2f(rnd11(e) * rk[MK_PITCH] * 2.0f);
    if (alg) inc *= exp2f(alg[0] / 12.0f);
    int dir = stepped(e->val[K_GDIR[L]], 0, 2), back;
    if (dir == 0) back = rnd01(e) < e->rev;
    else if (dir == 1) back = 1;
    else { back = e->v[vi].back[L]; e->v[vi].back[L] ^= 1; }
    int xn = sxf_len(e, n);
    float start = p * (float)n;
    if (back) {   /* starts at the far end of its stretch and reads back toward the read point */
        start += (float)len * inc;
        if (xn) { float loop = (float)(n - xn); while (start >= (float)n) start -= loop; }
        else start = fmodf(start, (float)n);
        inc = -inc;
    }
    float gain = gs->gain * vel * gmul;
    *g = (grain_t){ .s = s, .pos = start, .inc = inc, .wpos = 0, .wstep = (float)WIN_N / (float)len, .gl = gain * pl, .gr = gain * pr,
                    .delay = at_sample, .len = len, .age = 0, .group = L, .voice = vi, .xn = xn };
    switch (stepped(e->val[K_GEMODE[L]], 0, 2)) {
    case 1: g->w0 = e->gwin[L]; g->wmode = 1; break;
    case 2: {
        float m = gs->morph;
        if (rk && rk[MK_MORPH] != 0.0f) m += rnd11(e) * rk[MK_MORPH] * 8.0f;
        float sp = clampf(e->val[K_GSEL[L]] + e->val[K_GMORPH[L]] + m, 0, (float)(NSHAPE - 1));
        int k = (int)sp; float f = sp - (float)k;
        if (k >= NSHAPE - 1) { k = NSHAPE - 1; f = 0.0f; }
        g->w0 = g_shape[k]; g->w1 = f > 0.0f ? g_shape[k + 1] : NULL; g->wf = f; g->wmode = f > 0.0f ? 2 : 1;
        break; }
    default: g->w0 = e->win; g->wmode = 0; break;
    }
    __atomic_store_n(&g->on, 1, __ATOMIC_RELEASE);
    return g;
}
static int play_grains(silo_t *e, float *mixL, float *mixR, unsigned char *used, int frames) {
    float xv = e->val[P_GXF];
    int xfn = xv < 0.001f ? 0 : (int)(gxf_ms(xv) * 0.001f * SR + 0.5f), any = 0;
    float *outL[NGROUP], *outR[NGROUP];
    for (int L = 0; L < NGROUP; L++) {
        int own = stepped(e->val[K_GFM[L]], 0, FILTER_NMODEL) > 0;   /* its GROUP FILTER is on: into its own buffer */
        if (own) { memset(e->gb[L], 0, sizeof e->gb[L]); outL[L] = e->gb[L][0]; outR[L] = e->gb[L][1]; } else { outL[L] = mixL; outR[L] = mixR; }
        used[L] = 0;
    }
    for (int gi = 0; gi < NGRAIN; gi++) {
        grain_t *g = &e->g[gi];
        if (!g->on) continue;
        any = 1; used[g->group] = 1;
        float *bL = outL[g->group], *bR = outR[g->group];
        const float *d = g->s->d, *env = e->envb[g->voice][g->group], *w0 = g->w0, *w1 = g->w1;
        int n = g->s->n, len = g->len, age = g->age, xn = g->xn, wm = g->wmode, fade = xfn * 2 > len ? len / 2 : xfn;
        float pos = g->pos, inc = g->inc, wpos = g->wpos, wstep = g->wstep, wf = g->wf, gl = g->gl, gr = g->gr;
        for (int i = g->delay; i < frames && age < len; i++, age++) {
            int i0 = (int)pos, i1 = i0 + 1 >= n ? 0 : i0 + 1;
            float s = d[i0] + (d[i1] - d[i0]) * (pos - (float)i0);
            if (xn && pos >= (float)(n - xn)) {   /* SAMPLE XFADE: the end fades into the start, equal power */
                float q = pos - (float)(n - xn), t = q / (float)xn;
                int j = (int)q;
                float s2 = d[j] + (d[j + 1] - d[j]) * (q - (float)j);
                s = s * sqrtf(1.0f - t) + s2 * sqrtf(t);
            }
            float w;
            if (wm == 0) w = w0[(int)wpos];
            else {
                int k = (int)wpos; float u = wpos - (float)k;
                w = w0[k] + (w0[k + 1] - w0[k]) * u;
                if (wm == 2) { float w2 = w1[k] + (w1[k + 1] - w1[k]) * u; w += (w2 - w) * wf; }
            }
            w *= s * env[i];
            if (fade > 0) {   /* GRAIN XFADE: smoothstep in and out */
                int edge = age < len - 1 - age ? age : len - 1 - age;
                if (edge < fade) { float x = ((float)edge + 0.5f) / (float)fade; w *= x * x * (3.0f - 2.0f * x); }
            }
            bL[i] += w * gl; bR[i] += w * gr;
            pos = wrap_pos(pos + inc, inc, n, xn);
            wpos += wstep;
        }
        g->delay = 0; g->age = age; g->pos = pos; g->wpos = wpos;
        if (age >= len) __atomic_store_n(&g->on, 0, __ATOMIC_RELEASE);
    }
    return any;
}

/* ---------------------------------------------------------------- the block */

static void group_settings(silo_t *e, group_t *gs, int L, float bend_st) {
    gs->s = __atomic_load_n(&e->smp[L], __ATOMIC_ACQUIRE);
    gs->pos = e->val[K_POS[L]];
    gs->sprd = e->val[K_SPRD[L]];
    gs->len = (int)(size_ms(e->val[K_SIZE[L]]) * 0.001f * SR);
    if (gs->len < 48) gs->len = 48;
    gs->gps = dens_gps(e->val[K_DENS[L]]) * e->gov;   /* thinned when blocks run short of time */
    float overlap = clampf(gs->gps * (float)gs->len / SR, 1.0f, (float)VGRAIN);
    gs->gain = e->val[K_LEVEL[L]] * 0.55f / sqrtf(overlap);
    gs->ratio = exp2f((e->val[K_PITCH[L]] + bend_st) / 12.0f);
    gs->pan = e->val[K_PAN[L]];
    gs->pl = cosf(gs->pan * 1.5707963f); gs->pr = sinf(gs->pan * 1.5707963f);
    gs->morph = 0.0f;
    gs->dens_v = e->val[K_DENS[L]]; gs->size_v = e->val[K_SIZE[L]];
}

static void start_grains(silo_t *e, const group_t *gs, int frames) {
    int per_voice[NVOICE] = {0}, total = 0;
    for (int i = 0; i < NGRAIN; i++) if (e->g[i].on) { per_voice[e->g[i].voice]++; total++; }
    int pressure = e->gov < 0.999f || total > NGRAIN * 3 / 4;
    int cap = (int)((float)VGRAIN * (e->gov > 0.25f ? e->gov : 0.25f));
    if (cap < 8) cap = 8;
    float bpm = e->bpm > 0 ? e->bpm : 120.0f;
    for (int vi = 0; vi < NVOICE; vi++) {
        voice_t *v = &e->v[vi];
        if (!v->on) continue;
        float note_ratio = exp2f((float)(v->note - 60) / 12.0f);
        int fading = v->stage[0] >= 3 && v->stage[1] >= 3 && v->stage[2] >= 3 && v->stage[3] >= 3;
        int vcap = pressure && fading ? cap / 4 : cap;
        for (int L = 0; L < NGROUP; L++) {
            if (!gs[L].s || e->val[K_LEVEL[L]] < 0.002f || e->val[K_MUTE[L]] >= 0.5f) { v->next[L] = 0; continue; }   /* playing grains finish */
            /* this note's own settings when anything is routed to the group */
            group_t own, tone_gs;
            float rk[MOD_NLK];
            const group_t *g = mod_group(e, v, L, &gs[L], &own, rk) ? &own : &gs[L];
            int has_rk = 0;
            if (g == &own) for (int k = 0; k < MOD_NLK; k++) has_rk |= rk[k] != 0.0f;
            int mode = stepped(e->val[K_GMODE[L]], 0, 2), scan = mode == 1, pulse = mode == 2;
            float gap = SR / g->gps;
            float scan_step = scan ? (scan_speed(e->val[K_SSPD[L]]) + e->gm[MK_SSPD] * 2.0f) * (float)frames / (float)g->s->n : 0.0f;
            /* TONE (CLOUD / SCAN): one grain per cycle of the note, CYCLES long; DENSITY moves the formant; loudness as CYCLES overlapping */
            int tone = !pulse && e->val[K_TONE[L]] >= 0.5f;
            if (tone) {
                float f0 = clampf(TONE_C3_HZ * note_ratio * g->ratio, 8.0f, SR * 0.25f), cyc = tone_cycles(g->size_v);
                float ov = clampf(g->gps * (float)g->len / SR, 1.0f, (float)VGRAIN);
                gap = SR / f0;
                tone_gs = *g;
                tone_gs.len = (int)(cyc * gap + 0.5f);
                if (tone_gs.len < 8) tone_gs.len = 8;
                tone_gs.gain = g->gain * sqrtf(ov) / sqrtf(cyc > 1.0f ? cyc : 1.0f);
                tone_gs.ratio = g->ratio * exp2f(tone_formant_st(g->dens_v) / 12.0f);
                g = &tone_gs;
            }
            float pbeats = PULSE_BEATS[stepped(g->dens_v * 15.0f, 0, 15)], pgap = pbeats * 60.0f / bpm * SR;
            /* GRAIN ALGO: one value per note and group, renewed every RATE (grains, or a note length on the tempo) */
            int alg = stepped(e->val[K_GALG[L]], 0, 4), agr = alg ? arate_grains(e->val[K_GRATE[L]]) : 0, asteps = stepped(e->val[P_GASTEPS], 0, 2);
            float astep = alg && !agr ? SYNC_BEATS[arate_sync(e->val[K_GRATE[L]])] * 60.0f / bpm * SR : 0.0f;
            float aspd = e->val[K_GASPD[L]] * 24.0f, alen = e->val[K_GALEN[L]] * 2.0f;
            while (v->next[L] < (float)frames) {
                int d = v->next[L] > 0 ? (int)v->next[L] : 0;
                float read = scan ? wrap01(g->pos + v->scan[L] + scan_step * (float)d / (float)frames) : g->pos;
                if (tone && scan) {   /* the read point holds TS_HOLD, then moves in step with the sample: the note's pitch stays */
                    if (!v->tset[L]) { v->tpos[L] = read; v->tset[L] = 1; v->tleft[L] = (float)d + TS_HOLD * SR; }
                    else if (v->tleft[L] <= (float)d) { v->tpos[L] = tone_scan_move(g->s, v->tpos[L], read); v->tleft[L] = (float)d + TS_HOLD * SR; }
                    read = v->tpos[L];
                }
                float ag[2] = {0.0f, 1.0f};
                const float *ap = NULL;
                if (alg) {
                    if (agr) { if (v->acnt[L] <= 0) { algo_renew(e, v, L, alg, g->s, read); v->acnt[L] = agr; } v->acnt[L]--; }
                    else { int guard = 0; while (v->aleft[L] <= (float)d && guard++ < 64) { algo_renew(e, v, L, alg, g->s, read); v->aleft[L] += astep; } }
                    ag[0] = algo_steps(v->aval[L] * aspd, asteps); ag[1] = exp2f(v->aval[L] * alen); ap = ag;
                }
                int sounding = v->stage[L] < 3 || (v->stage[L] == 3 && v->env[L] > 0.001f);
                if (sounding && per_voice[vi] < vcap) {
                    grain_t *ng = grain_start(e, g, L, vi, d, note_ratio, v->vel, read, scan, pulse ? (int)(pgap * 0.9f) : 0, has_rk ? rk : NULL, ap);
                    per_voice[vi]++;
                    if (tone) {   /* the grain starts at the fraction of a sample where its cycle starts */
                        float adv = clampf((float)(d + 1) - v->next[L], 0.0f, 1.0f);
                        ng->delay = d + 1; ng->pos += ng->inc * adv; ng->wpos += ng->wstep * adv;
                        ng->pos = wrap_pos(ng->pos, ng->inc, ng->s->n, ng->xn);
                    }
                }
                if (pulse) {
                    float step = pgap;
                    if (e->playing) {   /* to the next line of the beat grid */
                        double q = e->ppq + (double)d * bpm / 60.0 / SR, next = (floor(q / pbeats + 1e-6) + 1.0) * pbeats;
                        step = (float)((next - q) * 60.0 / bpm * SR);
                        if (step < pgap * 0.25f) step += pgap;
                    }
                    v->next[L] += step;
                    continue;
                }
                float m = 1.0f + e->jitt * rnd11(e) * 0.9f;
                if (has_rk && rk[MK_DENS] != 0.0f) m *= exp2f(rnd11(e) * rk[MK_DENS] * 2.0f);
                v->next[L] += gap * m * (alg && !tone ? ag[1] : 1.0f);   /* a shorter grain, the next one sooner */
            }
            v->next[L] -= (float)frames;
            v->tleft[L] = v->tleft[L] > (float)frames ? v->tleft[L] - (float)frames : 0.0f;
            if (alg && !agr) v->aleft[L] -= (float)frames; else v->aleft[L] = 0.0f;
            if (scan) v->scan[L] = wrap01(v->scan[L] + scan_step);
        }
    }
}

static void show_grains(silo_t *e) {
    int tot[NGROUP] = {0}, seen[NGROUP] = {0}, cnt[NGROUP] = {0};
    for (int i = 0; i < NGRAIN; i++) if (e->g[i].on) tot[e->g[i].group]++;
    for (int i = 0; i < NGRAIN; i++) {
        const grain_t *g = &e->g[i];
        if (!g->on) continue;
        int L = g->group, j = seen[L]++;
        if (cnt[L] >= SHOW_N || (tot[L] > SHOW_N && j * SHOW_N / tot[L] != cnt[L])) continue;
        int c = cnt[L]++;
        float n = (float)g->s->n, st = g->pos - g->inc * (float)g->age;
        e->show_pos[L][c] = g->pos / n; e->show_start[L][c] = st / n; e->show_end[L][c] = (st + g->inc * (float)g->len) / n;
        e->show_prog[L][c] = g->len > 0 ? (float)g->age / (float)g->len : 0.0f;
        e->show_pan[L][c] = g->gl + g->gr > 1e-6f ? (g->gr - g->gl) / (g->gr + g->gl) : 0.0f;
    }
    for (int L = 0; L < NGROUP; L++) e->show_n[L] = cnt[L];
}

void core_render(silo_t *e, float *out, int frames) {
    if (frames > MAXBLK) frames = MAXBLK;
    if (frames < 1) return;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    preset_take(e);   /* a preset the worker has read: its values, now, at a block's start */
    screen_take(e);   /* positions set by a finger on a lane */
    if (e->win_dirty) { e->win_dirty = 0; build_windows(e); }
    float mixL[MAXBLK] = {0}, mixR[MAXBLK] = {0};
    float bend_st = e->bend * e->val[P_BEND];
    group_t gs[NGROUP];
    for (int L = 0; L < NGROUP; L++) group_settings(e, &gs[L], L, bend_st);
    run_envelopes(e, frames);
    mod_block(e, frames);
    e->rev = clampf(e->val[P_REV] + e->gm[MK_REV] * 0.5f, 0, 1);
    e->jitt = clampf(e->val[P_JITT] + e->gm[MK_JITT] * 0.5f, 0, 1);
    start_grains(e, gs, frames);
    unsigned char gused[NGROUP];
    int any = play_grains(e, mixL, mixR, gused, frames);
    fx_group_filters(e, mixL, mixR, gused, frames);
    fx_out(e, mixL, mixR, any, out, frames);
    show_grains(e);
    if (e->playing) e->ppq += (double)frames * (double)(e->bpm > 0 ? e->bpm : 120.0f) / 60.0 / SR;
    /* the load governor */
    clock_gettime(CLOCK_MONOTONIC, &t1);
    float used = ((float)(t1.tv_sec - t0.tv_sec) + (float)(t1.tv_nsec - t0.tv_nsec) * 1e-9f) / ((float)frames / SR);
    e->load += (used - e->load) * 0.15f;
    if (e->load > 0.65f || used > 0.9f) { e->gov *= used > 0.9f ? 0.95f : 0.97f; if (e->gov < 0.12f) e->gov = 0.12f; }
    else if (e->load < 0.45f && e->gov < 1.0f) { e->gov += 0.004f; if (e->gov > 1.0f) e->gov = 1.0f; }
    /* DIAGNOSTIC LOG: the numbers the worker writes once a second (and SETTINGS shows) */
    e->diag_load = e->load;
    if (used > e->diag_peak) e->diag_peak = used;
    if (used > 0.9f) e->diag_n++;
    int ng = 0, nv = 0;
    for (int i = 0; i < NVOICE; i++) nv += e->v[i].on;
    for (int L = 0; L < NGROUP; L++) ng += e->show_n[L];
    e->diag_grains = ng; e->diag_voices = nv;
}
