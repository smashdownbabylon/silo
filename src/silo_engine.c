/* SILO engine: the wrapper's interface (wrapper/engine.h) over the core. Parameters, state, samples, display texts.
 * Copyright (c) 2026 helmz.stu, MIT License. */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "engine.h"
#include "silo.h"

#define STATE_TAG "SILO 1"

float param_default(int i) { return PARAMS[i].min + PARAMS[i].def * (PARAMS[i].max - PARAMS[i].min); }
static int find_key(const char *k) { for (int i = 0; i < NP; i++) if (!strcmp(PARAMS[i].key, k)) return i; return -1; }
static void set_v(silo_t *e, int i, float v) { e->val[i] = clampf(v, PARAMS[i].min, PARAMS[i].max); }
static int sample_key(const char *k) { return !strncmp(k, "sample", 6) && k[6] >= '1' && k[6] <= '4' && !k[7] ? k[6] - '1' : -1; }

/* INIT PAD, a new instance's sound (dense and slow): groups 1-3 a pad, group 4 a texture, slow sparse SCAN,
 * long note envelopes, a plain open low-pass, no delay, no reverb, nothing routed. From SILO v0.15. */
void init_sound(silo_t *e) {
    static const float lvl[4] = {0.70f, 0.60f, 0.60f, 0.40f}, pan[4] = {0.5f, 0.35f, 0.65f, 0.5f}, pos[4] = {0.25f, 0.30f, 0.20f, 0.35f};
    for (int L = 0; L < NGROUP; L++) {
        set_v(e, P_POS1 + L, pos[L]); set_v(e, P_SIZE1 + L, 0.65f); set_v(e, P_DENS1 + L, 0.42f);   /* ~450 ms grains, ~5 a second */ set_v(e, P_SPRD1 + L, 0.06f);
        set_v(e, P_PITCH1 + L, 0); set_v(e, P_LEVEL1 + L, lvl[L]); set_v(e, P_PAN1 + L, pan[L]); set_v(e, P_MUTE1 + L, 0);
        set_v(e, P_ATK1 + L, 0.85f); set_v(e, P_DEC1 + L, 0.85f); set_v(e, P_SUS1 + L, 0.90f); set_v(e, P_REL1 + L, 0.90f);   /* 1.2 s, 1.2 s, 90 %, 3.0 s */
        set_v(e, P_GMODE1 + L, 1); set_v(e, P_SSPD1 + L, 0.15f); set_v(e, P_GDIR1 + L, 0);
        set_v(e, P_GEMODE1 + L, 0); set_v(e, P_GFM1 + L, 0);
    }
    set_v(e, P_CUT, 0.85f); set_v(e, P_RES, 0.10f); set_v(e, P_FTYPE, 0); set_v(e, P_DRIVE, 0); set_v(e, P_FMODEL, 0);
    set_v(e, P_JITT, 0); set_v(e, P_REV, 0);
    set_v(e, P_DMIX, 0); set_v(e, P_VMIX, 0); set_v(e, P_VFRZ, 0);
    for (int k = 0; k < 8; k++) { set_v(e, P_MSRC1 + k, 0); set_v(e, P_MAMT1 + k, 0); }
}
_Static_assert(P_POS4 == P_POS1 + 3 && P_REL4 == P_REL1 + 3 && P_GFM4 == P_GFM1 + 3 && P_MSRC8 == P_MSRC1 + 7 && P_MAMT8 == P_MAMT1 + 7, "group parameters in a row");

/* MOTION's Q-Links 9-16 (mk1-8) stand in for the shown view's 8 settings: ROUTING the 8 amounts, LFO each LFO's RATE, SHAPE,
 * OFFSET, MODE, ENV each envelope's A, D, S, R; MAPS none. From SILO v0.15. */
int mk_target(const silo_t *e, int k) {
    static const short lfo[8] = {P_L1RATE, P_L1SHAPE, P_L1OFF, P_L1SYNC, P_L2RATE, P_L2SHAPE, P_L2OFF, P_L2SYNC};
    static const short env[8] = {P_E1A, P_E1D, P_E1S, P_E1R, P_E2A, P_E2D, P_E2S, P_E2R};
    if (k < 0 || k > 7) return -1;
    int view = stepped(e->val[P_MVIEW], 0, 3);
    return view == 0 ? P_MAMT1 + k : view == 1 ? lfo[k] : view == 2 ? env[k] : -1;
}
static float norm_of(int i, float v) { float s = PARAMS[i].max - PARAMS[i].min; return s > 0 ? clampf((v - PARAMS[i].min) / s, 0, 1) : 0; }
/* the stand-ins take their targets' knob positions; those that moved (all 8 after a view change) are reported to the host */
void mk_sync(silo_t *e, int all) {
    int view = stepped(e->val[P_MVIEW], 0, 3);
    if (view != e->mk_view) { all = 1; e->mk_view = view; }   /* another view: the same knob positions mean other settings */
    for (int k = 0; k < 8; k++) {
        int t = mk_target(e, k);
        float n = t < 0 ? 0.0f : norm_of(t, e->val[t]);
        if (all || fabsf(n - e->val[P_MK1 + k]) > 1e-6f) { e->val[P_MK1 + k] = n; e->dirty[P_MK1 + k] = 1; e->changed = 1; }
    }
}

void diag_tick(silo_t *e) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    double t = (double)ts.tv_sec + ts.tv_nsec * 1e-9;
    if (t - e->diag_t < 1.0) return;
    e->diag_t = t;
    if (e->val[P_DIAG] >= 0.5f)
        silo_log("diag: %p audio %.0f%% avg %.0f%% peak, %d blocks over 90%%, grains shown %d, voices %d, thinning %s", (void *)e,
                 e->diag_load * 100.0f, e->diag_peak * 100.0f, e->diag_n, e->diag_grains, e->diag_voices, e->gov < 0.999f ? "ON" : "off");
    e->diag_peak = 0; e->diag_n = 0;
}

static void *create(const char *dir) {
    (void)dir;
    silo_t *e = calloc(1, sizeof *e);
    if (!e) return NULL;
    e->pimg = calloc(1, sizeof *e->pimg);
    if (!e->pimg) { free(e); return NULL; }
    paths_init(e);
    factory_scan(e);
    snprintf(e->preset_status, sizeof e->preset_status, "F001  INIT PAD");
    for (int i = 0; i < NP; i++) e->val[i] = param_default(i);
    init_sound(e);
    core_init(e);
    if (!fx_init(e)) { fx_free(e); free(e->pimg); free(e); return NULL; }
    pthread_mutex_init(&e->uq_lk, NULL);
    e->mk_view = -1;
    if (!browse_init(e)) { fx_free(e); free(e->pimg); free(e); return NULL; }
    if (!worker_start(e)) { browse_free(e); fx_free(e); free(e->pimg); free(e); return NULL; }
    char ds[NGROUP][PATH_N];
    if (default_samples(e, ds)) for (int L = 0; L < NGROUP; L++) sample_request(e, L, ds[L]);   /* INIT PAD's samples (a project brings its own) */
    silo_log("instance %p created (%d factory presets, samples %s)", (void *)e, e->nfac, e->samples_dir);
    screen_add(e);
    return e;
}
static void destroy(void *p) { silo_t *e = p; silo_log("instance %p destroyed", p); screen_remove(e); worker_stop(e); browse_free(e); pthread_mutex_destroy(&e->uq_lk); fx_free(e); free(e->pimg); free(e); }
static void midi(void *p, const uint8_t *m, int n) { core_midi(p, m, n); }

static int state_get(silo_t *e, char *buf, int len) {
    int o = snprintf(buf, (size_t)len, STATE_TAG "\n");
    for (int i = 0; i < NP && o < len; i++) o += snprintf(buf + o, (size_t)(len - o), "%s %.6f\n", PARAMS[i].key, e->val[i]);
    for (int L = 0; L < NGROUP && o < len; L++) if (e->smp_path[L][0]) o += snprintf(buf + o, (size_t)(len - o), "sample%d %s\n", L + 1, e->smp_path[L]);
    return o < len ? o : 0;
}
static void state_set(silo_t *e, const char *txt) {
    if (strncmp(txt, STATE_TAG "\n", strlen(STATE_TAG) + 1)) return;   /* not ours: nothing changes */
    preset_cancel(e);   /* a project overtakes a preset still loading */
    screen_quiet(e);    /* its values don't select anything on the screen */
    for (int i = 0; i < NP; i++) e->val[i] = param_default(i);
    int got[NGROUP] = {0};
    const char *l = strchr(txt, '\n');
    while (l && *++l) {
        const char *end = strchr(l, '\n');
        size_t ln = end ? (size_t)(end - l) : strlen(l);
        char line[PATH_N + 32];
        snprintf(line, sizeof line, "%.*s", (int)(ln < sizeof line - 1 ? ln : sizeof line - 1), l);
        char key[48]; float v; int L, off = 0;
        if (sscanf(line, "%47s %n", key, &off) == 1 && (L = sample_key(key)) >= 0) { got[L] = 1; if (strcmp(line + off, e->smp_path[L])) sample_request(e, L, line + off); }
        else if (sscanf(line, "%47s %f", key, &v) == 2 && isfinite(v)) { int i = find_key(key); if (i >= 0) set_v(e, i, v); }
        l = end;
    }
    for (int L = 0; L < NGROUP; L++) if (!got[L] && e->smp_path[L][0]) sample_request(e, L, "");   /* the project had none there */
    silo_log("state: %p project loaded (samples %d%d%d%d)", (void *)e, got[0], got[1], got[2], got[3]);
    core_settings_changed(e, -1);
}
static void set_param(void *p, const char *key, const char *val) {
    silo_t *e = p;
    if (!strcmp(key, "state")) { state_set(e, val); return; }
    int L = sample_key(key);
    if (L >= 0) { sample_request(e, L, val); return; }
    int i = find_key(key);
    if (i < 0) return;
    float v = (float)atof(val);
    if (!isfinite(v)) return;
    float was = e->val[i];
    set_v(e, i, v);
    core_settings_changed(e, i);
    if (v != was) screen_touched(e, i);
    if (i >= P_WAV1 && i <= P_WAV4 && v != was) __atomic_store_n(&e->br_knob[i - P_WAV1], 1, __ATOMIC_RELEASE);   /* the worker follows */
    if (i >= P_MK1 && i <= P_MK8) {   /* a stand-in: its target moves */
        int t = mk_target(e, i - P_MK1);
        if (t >= 0) { set_v(e, t, PARAMS[t].min + e->val[i] * (PARAMS[t].max - PARAMS[t].min)); core_settings_changed(e, t); e->dirty[t] = 1; e->changed = 1; }
    }   /* the screen shows this instance, selects the parameter, opens an AUTO panel */
    /* presets: PRESET loads a factory preset, USER PRESET a user one; SAVE (on press) saves into the user slot in use after a user
     * preset was loaded or saved, else the first free one. Every file is the worker's (silo_preset.c) */
    if (i == P_PRESET && (int)e->val[i] != (int)was) preset_request(e, 1, (int)e->val[i]);
    else if (i == P_USER && (int)e->val[i] != (int)was) preset_request(e, 2, (int)e->val[i]);
    else if (i == P_SAVE && e->val[i] >= 0.5f && was < 0.5f) preset_save(e, e->user_active ? (int)e->val[P_USER] : -1, NULL);
}
static int get_param(void *p, const char *key, char *buf, int len) {
    silo_t *e = p;
    if (!strcmp(key, "state")) return state_get(e, buf, len);
    if (len <= 0) return 0;
    if (!strcmp(key, "loading")) return snprintf(buf, (size_t)len, "%d", preset_loading(e));
    if (!strcmp(key, "preset_status")) return snprintf(buf, (size_t)len, "%s", e->preset_status);
    if (!strncmp(key, "preset:", 7)) {   /* MPC's PRESET menu: a factory preset's name without loading it */
        int n = atoi(key + 7);
        if (n < 0 || n > e->nfac) return 0;
        char nm[48]; factory_name(e, n, nm, sizeof nm);
        return snprintf(buf, (size_t)len, "%s", nm);
    }
    size_t kl = strlen(key);
    if (kl == 8 && !strncmp(key, "mk", 2) && key[2] >= '1' && key[2] <= '8' && !strcmp(key + 3, "_name")) {   /* MOTION n: its target's name */
        int t = mk_target(e, key[2] - '1');
        return t < 0 ? snprintf(buf, (size_t)len, "MOTION %c", key[2]) : snprintf(buf, (size_t)len, "%s", PARAMS[t].name);
    }
    if (kl > 8 && !strcmp(key + kl - 8, "_display")) {
        char k[48]; snprintf(k, sizeof k, "%.*s", (int)(kl - 8), key);
        int i = find_key(k);
        return i < 0 ? 0 : display_text(e, i, e->val[i], buf, len);
    }
    int L = sample_key(key);
    if (L >= 0) return snprintf(buf, (size_t)len, "%s", e->smp_path[L]);
    int i = find_key(key);
    return i < 0 ? 0 : snprintf(buf, (size_t)len, "%.6f", e->val[i]);
}
/* values the engine set by itself (a preset load), one key a call, for the host's knobs (engine.h) */
int mpc_engine_changed(void *p, char *key, int len) {
    silo_t *e = p;
    if (!e->changed) return 0;
    for (int i = 0; i < NP; i++) if (e->dirty[i]) { e->dirty[i] = 0; return snprintf(key, (size_t)len, "%s", PARAMS[i].key) > 0; }
    e->changed = 0;
    return 0;
}
static void render(void *p, int16_t *out, int frames) {
    float f[MAXBLK * 2];
    if (frames > MAXBLK) frames = MAXBLK;
    core_render(p, f, frames);
    for (int i = 0; i < frames * 2; i++) out[i] = (int16_t)lrintf(clampf(f[i], -1.0f, 1.0f) * 32767.0f);
}
void mpc_engine_render_float(void *p, float *out, int frames) { core_render(p, out, frames); }
static void song_pos(void *p, double ppq, double bpm, int playing, int frames) {
    (void)frames;
    silo_t *e = p;
    e->playing = playing && ppq >= 0;
    e->ppq = ppq < 0 ? 0 : ppq;
    e->bpm = bpm >= 20 && bpm <= 400 ? (float)bpm : 120.0f;
}

static const mpc_engine_t ENGINE = {create, destroy, midi, set_param, get_param, render, NULL, song_pos};
const mpc_engine_t *mpc_engine(void) { return &ENGINE; }
