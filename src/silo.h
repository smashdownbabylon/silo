/* SILO: shared types and sizes. Copyright (c) 2026 helmz.stu, MIT License. Behaviour: spec/ENGINE.md. */
#pragma once
#include <pthread.h>
#include <math.h>
#include <stdint.h>
#include "params.h"
#include "silo_params.h"

#define SR 44100.0f
#define NGROUP 4
#define NVOICE 16
#define NGRAIN 4000
#define VGRAIN 128
#define MAXBLK 128
#define WIN_N 512          /* envelope tables: WIN_N + 1 points */
#define NSHAPE 64
#define MAX_SECONDS 300
#define SHOW_N 24          /* grains shown per lane */
#define PATH_N 1024
#define WAVE_COLS 1280     /* the screen's waveform columns per sample */

/* a loaded sample: mono 44.1 kHz float. Never changed once the audio thread can see it. */
typedef struct sample {
    float *d;
    int n;
    float avg_db;            /* average loudness (GRAIN ALGO FOLLOW, S2); 0 = not measured */
    uint8_t pk_mx[WAVE_COLS], pk_mn[WAVE_COLS], pk_hf[WAVE_COLS];   /* the screen (S4): peaks per column (0..255 of full scale), brightness */
    struct sample *retired;  /* the worker's list of replaced samples, freed when no grain reads them */
    double retired_at;
} sample_t;

typedef struct {
    const sample_t *s;
    float pos, inc;          /* read point (samples) and speed (negative: backward) */
    float wpos, wstep;       /* place in the envelope table */
    float gl, gr;            /* gain left / right */
    int delay, len, age;     /* start offset in this block, length, samples played */
    int group, voice, on;
    const float *w0, *w1;    /* envelope tables; w1: SHAPE MORPH's next shape */
    float wf;                /* blend toward w1 */
    int wmode;               /* 0 WINDOW (no interpolation), 1 one table, 2 two tables blended */
    int xn;                  /* SAMPLE XFADE length in samples, 0 off */
} grain_t;

typedef struct {
    int on, note, gate, held;
    uint32_t order;
    float vel;               /* 0.35 .. 1 */
    float vraw;              /* velocity 0..1 */
    float env[NGROUP];       /* note envelope level per group */
    int stage[NGROUP];       /* 0 attack 1 decay 2 sustain 3 release 4 done */
    float rel_from[NGROUP];
    float loudest;           /* the highest of the four (voice stealing) */
    float next[NGROUP];      /* samples until the group's next grain (from this block's start) */
    float scan[NGROUP];      /* SCAN: how far the read point has moved from POSITION (share of the sample) */
    unsigned char back[NGROUP];   /* GRAIN DIRECTION BOTH: the next grain goes backward */
    /* modulation (S2) */
    float press;             /* poly pressure 0..1 */
    float rndn;              /* RANDOM for the block-wide destinations: one value per note, -1..1 */
    float menv[2], mrel[2];  /* ENV 1 / 2: level, level at release */
    int mst[2];              /* their stages, as stage[] */
    double lpt[2];           /* this note's LFO phases in whole cycles from its start (RESTART) */
    /* TONE (S2) */
    unsigned char tset[NGROUP];
    float tpos[NGROUP], tleft[NGROUP];   /* SCAN + TONE: the held read point, samples until it moves */
    /* GRAIN ALGO (S2) */
    float aval[NGROUP], aleft[NGROUP];
    int acnt[NGROUP];
    unsigned char aidx[NGROUP];
} voice_t;

/* one group's settings for this block (and, from S2, one note's modulated copy) */
typedef struct {
    const sample_t *s;
    float pos, sprd, gps, gain, ratio, pl, pr, pan;
    int len;
    float morph;             /* SHAPE MORPH offset (S2 modulation) */
    float dens_v, size_v;    /* the knob values after modulation (PULSE note length; TONE) */
} group_t;

/* one stereo filter of any model (silo_fx.c flt_run) */
#define CMAX 2560            /* the comb at 20 Hz: 2205 samples */
typedef struct { float s[2][8]; float *cb; int cw; float fc, dmp[2]; } flt_t;
typedef struct { float *b; int n, w; } dline_t;
typedef struct {
    dline_t pre;
    float hpx, hpy;
    float cph;
    dline_t dif[4];
    dline_t fd[8]; float flp[8], fph;
    dline_t ps; float psp;
    dline_t pa[2], pd1[2], pa2[2], pd2[2]; float plp[2], pbw, pph;
} verb_t;
#define DMAX 185300          /* the delay's longest: 4.2 s (1 BAR in TEMPO at slow tempi) */
#define NMOD 8               /* modulation slots */
#define NUSER 999            /* user preset slots */
#define NFAC 256             /* factory presets read at most */
#define UQ_N 128             /* values the screen sets, waiting for the audio thread (S5) */
#define NMAPU 32             /* user mod map slots (4 pages of 8) */

/* a preset in memory: the worker reads it, the audio thread applies it */
typedef struct {
    int kind, n, gen, ok, init;   /* kind 1 factory (n 0 = INIT PAD), 2 user slot n; ok 0 = an empty user slot */
    int np; short idx[NP]; float v[NP];
    char name[48];
    char smp[NGROUP][PATH_N]; int has[NGROUP], missing[NGROUP];
} preset_t;

typedef struct silo {
    float val[NP];           /* plain values */
    uint32_t rng;
    voice_t v[NVOICE];
    uint32_t order;
    grain_t g[NGRAIN];
    int gnext;
    float envb[NVOICE][NGROUP][MAXBLK];   /* note envelopes of this block, per sample */
    float win[WIN_N + 1], gwin[NGROUP][WIN_N + 1];
    sample_t *smp[NGROUP];   /* atomic: set by the worker, read by audio */
    char smp_path[NGROUP][PATH_N];
    float bend, mod, chpress;
    int sustain;
    double ppq; float bpm; int playing;   /* MPC's song position at this render's start */
    float gov, load;
    float jitt;              /* this block's JITTER */
    int win_dirty;           /* the envelope tables need rebuilding (core_settings_changed) */
    /* modulation (S2) */
    double lpt[2]; float lph[2], lval[2];   /* the LFOs: phase in whole cycles, its fraction, value */
    float trk_note;          /* KEY TRACK's note */
    double ppq_end;          /* the song position at this block's end (LFO LOCK) */
    int ms_n, ms_src[NMOD], ms_kind[NMOD], ms_grp[NMOD], ms_slot[NMOD]; float ms_amt[NMOD];   /* the slots in use this block */
    float rev;               /* this block's REVERSE PROBABILITY */
    float gm[32];            /* this block's block-wide modulation per kind (MK_*) */
    unsigned char slot_on[NMOD]; float slot_live[NMOD];   /* for the editor (S4) */
    float apat[NGROUP][8];   /* GRAIN ALGO PATTERN values */
    /* filters, delay, reverb (S2) */
    float fcut;              /* the main cutoff, smoothed (Hz) */
    flt_t msvf, mf;          /* the main filter: SVF, and the other models */
    int mf_on, mtail;
    flt_t gf[NGROUP]; int gf_on[NGROUP], gtail[NGROUP];
    float gb[NGROUP][2][MAXBLK];   /* group filter inputs */
    float *dl[2]; int dw; float dcur, dcur2, dlp[2], dhpx[2][2], dhpy[2][2], dmph[2];
    float *comb[2][8], *ap[2][4], cf[2][8]; int ci[2][8], ai[2][4], clen[2][8], alen[2][4];
    verb_t vb;
    int vfrz_on;
    /* folders and presets (S3) */
    char plugin_dir[PATH_N], samples_dir[PATH_N], user_dir[PATH_N];
    int nfac; char fac_path[NFAC][PATH_N]; char fac_name[NFAC][48];
    preset_t *pimg;
    int preq, pgen, pstage;  /* atomics: the request (kind << 16 | n), its generation, 0 idle / 1 read, for audio / 2 applied */
    int save_slot, save_result; char save_name[48];
    char preset_status[72];  /* "F002  Lagoon Glass" (the screen, S4) */
    unsigned char smp_missing[NGROUP];
    unsigned char dirty[NP]; int changed;   /* values the engine set itself, for the host (mpc_engine_changed) */
    int user_active;         /* the sound came from (or went to) a user slot: SAVE replaces it */
    /* the worker: sample loads, freeing replaced samples */
    pthread_t th;
    pthread_mutex_t lk;
    pthread_cond_t cv;
    int th_on, stop;
    char req_path[NGROUP][PATH_N];
    int req[NGROUP];         /* 1 = a load is asked for */
    sample_t *retired;
    /* the screen (S4): per group an even pick of the running grains */
    float show_pos[NGROUP][SHOW_N], show_start[NGROUP][SHOW_N], show_end[NGROUP][SHOW_N], show_prog[NGROUP][SHOW_N], show_pan[NGROUP][SHOW_N];
    int show_n[NGROUP];
    int lane_req[NGROUP];    /* atomic: a finger on a lane asks for this position (float bits), -1 none (silo_screen.c) */
    int ui_param; double ui_t, ui_quiet;   /* the parameter the host changed last and when (the screen selects it); changes before ui_quiet don't count */
    void *ui_next;           /* the screen's list of instances */
    /* S5: the sample lists, values the screen sets, the screen's own state */
    struct browse *br;       /* silo_browse.c */
    int br_knob[NGROUP];     /* atomic: SAMPLE n was turned (set_param); the worker follows it */
    pthread_mutex_t uq_lk;   /* the screen's writers; the audio thread reads without it */
    int uq_head, uq_tail;    /* atomics */
    short uq_p[UQ_N]; float uq_v[UQ_N];
    struct silo_uist *uist;  /* silo_screen.c: lists, keyboard, MOTION editor (the overlay thread's) */
    int diag_n; float diag_load, diag_peak; int diag_grains, diag_voices;   /* DIAGNOSTIC LOG: the last second (audio thread writes) */
    double diag_t;
    int mk_view;             /* the MOTION view the stand-ins last followed (-1: none yet) */
    void (*wake_fn)(void *); void *wake_ctx;   /* e->lk: the page on the MPC Sample asks its host for a block and a draw */
} silo_t;

/* silo_log.c: silo.log in the plugin folder (any thread; never blocks) */
void silo_log_dir(const char *dir);
void silo_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void silo_log_flush(void);   /* worker / overlay thread */

/* silo_screen.c */
extern int silo_host_screen;                 /* 1: the host shows SILO's page (the MPC Sample, silo_small.c): no overlay */
void screen_add(silo_t *e);
void screen_remove(silo_t *e);
void screen_touched(silo_t *e, int param);   /* the host changed param (set_param) */
void screen_quiet(silo_t *e);                /* a project is loading: changes for a moment don't select */
void screen_take(silo_t *e);                 /* audio thread, block start: positions asked for by a finger on a lane */
void sample_peaks(sample_t *s);
void ui_set(silo_t *e, int p, float v);      /* any thread but audio: a value set from the screen, applied at the next block */
int mk_target(const silo_t *e, int k);       /* MOTION k (0..7): the parameter it stands in for in the shown view, -1 none */
void mk_sync(silo_t *e, int all);            /* audio thread: the stand-ins follow their targets (all: report all 8) */
void diag_tick(silo_t *e);                   /* worker: DIAGNOSTIC LOG ON writes the last second's numbers to silo.log */

/* silo_browse.c: per group a list of drives, or of a folder's subfolders and audio files; SAMPLE n moves along it */
int browse_init(silo_t *e);
void browse_free(silo_t *e);
void browse_tick(silo_t *e);                 /* worker, e->lk not held: follows the knobs, loads a file rested on */
void browse_open(silo_t *e, int L);          /* the list where group L's sample is (or where it last looked) */
void browse_select(silo_t *e, int L, int k); /* entry k selected (a file loads after a short rest) */
int browse_enter(silo_t *e, int L);          /* the selected folder or drive: in; "..": up; a file: load it. 1 = it was a file */
void browse_up(silo_t *e, int L);
int browse_label(silo_t *e, int L, char *b, int n);   /* the selected entry's name */
typedef struct { char title[96]; char row[4][96]; unsigned char kind[4]; int sel, n; } browse_rows_t;   /* kind: 0 none 1 file 2 folder 3 up 4 drive */
void browse_rows(silo_t *e, int L, int top, browse_rows_t *r);   /* top < 0: around the selection */
int browse_sel(silo_t *e, int L, int *n);
int browse_entry(silo_t *e, int L, int k, char *b, int n);   /* entry k's name and kind (as browse_rows_t), 0 past the end */

/* silo_shapes.c */
extern float g_shape[NSHAPE][WIN_N + 1];
void shapes_init(void);
void build_window(float *w, float grain_window);
void build_env_window(float *w, float a, float d, float s, float r, float curve);

/* silo_sample.c */
sample_t *sample_load(const char *path, int *cut, int *err);
void sample_free(sample_t *s);
int worker_start(silo_t *e);
void worker_stop(silo_t *e);
void worker_on_wake(silo_t *e, void (*fn)(void *), void *ctx);   /* the worker calls fn after a load, a save or a preset read */
void sample_request(silo_t *e, int group, const char *path);

/* silo_core.c */
void core_init(silo_t *e);
void core_midi(silo_t *e, const uint8_t *m, int n);
void core_render(silo_t *e, float *out_lr, int frames);
void core_settings_changed(silo_t *e, int i);

/* silo_fx.c */
int fx_init(silo_t *e);
void fx_free(silo_t *e);
void fx_group_filters(silo_t *e, float *mixL, float *mixR, const unsigned char *used, int frames);
void fx_out(silo_t *e, float *mixL, float *mixR, int any_grain, float *out, int frames);
void flt_run(flt_t *f, int model, float fc, float res, float type, float drive, float *bl, float *br, int n);

/* silo_mod.c */
void mod_block(silo_t *e, int frames);
int mod_group(const silo_t *e, const voice_t *v, int L, const group_t *base, group_t *out, float *rk);
float hrand(uint32_t n, uint32_t salt);
float mod_lfo_picture(const silo_t *e, int l, float *w, int n);

/* silo_preset.c */
extern int silo_preset_sync;
void paths_init(silo_t *e);
void factory_scan(silo_t *e);
int factory_count(const silo_t *e);
void factory_name(const silo_t *e, int n, char *b, int len);
int default_samples(const silo_t *e, char out[NGROUP][PATH_N]);   /* INIT PAD's: the library's Default folder; 0 = none */
void preset_request(silo_t *e, int kind, int n);
void preset_cancel(silo_t *e);
int preset_loading(const silo_t *e);
void preset_take(silo_t *e);
int preset_worker_step(silo_t *e);
void preset_save(silo_t *e, int slot, const char *name);
void user_names(const silo_t *e, unsigned char *has, char (*name)[28]);

/* silo_engine.c */
float param_default(int i);
void init_sound(silo_t *e);

/* silo_display.c */
int display_text(const silo_t *e, int i, float v, char *b, int n);

static inline float clampf(float x, float lo, float hi) { return !(x >= lo) ? lo : x > hi ? hi : x; }
static inline float softclip(float x) { x = clampf(x, -3.0f, 3.0f); return x * (27.0f + x * x) / (27.0f + 9.0f * x * x); }
static inline float flush(float x) { return (x > -1e-18f && x < 1e-18f) ? 0.0f : x; }
static inline int stepped(float v, int lo, int hi) { int k = (int)(v + 0.5f); return k < lo ? lo : k > hi ? hi : k; }
static inline float wrap01(float x) { x -= floorf(x); return x >= 1.0f ? 0.0f : x; }
/* curves (spec/ENGINE.md) */
static inline float size_ms(float v) { return 5.0f * powf(1000.0f, v); }
static inline float dens_gps(float v) { return 0.1f * powf(10000.0f, v); }
static inline float env_s(float v) { return 0.001f * powf(4000.0f, v); }
static inline float rel_s(float v) { return 0.005f * powf(1200.0f, v); }
static inline float cut_hz(float v) { return 20.0f * powf(900.0f, v); }
static inline float dly_ms(float v) { return 20.0f * powf(60.0f, v); }
static inline float lcut_hz(float v) { return 20.0f * powf(100.0f, v); }
static inline float lfo_free_hz(float v) { return 0.02f * powf(1000.0f, v); }
extern const float SYNC_BEATS[17], DDIV_BEATS[14];
