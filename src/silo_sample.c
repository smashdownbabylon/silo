/* SILO: samples. Decoding (WAV / FLAC via dr_libs), mono, 44.1 kHz, and the worker thread that loads them and frees the
 * ones replaced. Copyright (c) 2026 helmz.stu, MIT License. Behaviour: spec/ENGINE.md "Samples". */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#define DR_WAV_IMPLEMENTATION
#include "dr_wav.h"
#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"
#include "silo.h"

static double mono_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec * 1e-9; }

/* MemAvailable in MB, -1 if unknown */
static long free_mb(void) {
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f) return -1;
    char line[128]; long kb = -1;
    while (fgets(line, sizeof line, f)) if (sscanf(line, "MemAvailable: %ld kB", &kb) == 1) break;
    fclose(f);
    return kb < 0 ? -1 : kb / 1024;
}

/* a source file, whichever format */
typedef struct { int flac; drwav w; drflac *f; unsigned ch; double rate; uint64_t frames; } src_t;
static int src_open(src_t *s, const char *path) {
    memset(s, 0, sizeof *s);
    size_t l = strlen(path);
    if (l > 5 && !strcasecmp(path + l - 5, ".flac")) {
        s->f = drflac_open_file(path, NULL);
        if (!s->f) return 0;
        s->flac = 1; s->ch = s->f->channels; s->rate = s->f->sampleRate; s->frames = s->f->totalPCMFrameCount;
    } else {
        if (!drwav_init_file(&s->w, path, NULL)) return 0;
        s->ch = s->w.channels; s->rate = s->w.sampleRate; s->frames = s->w.totalPCMFrameCount;
    }
    if (s->ch == 0) s->ch = 1;
    if (s->rate < 1) s->rate = SR;
    return 1;
}
static uint64_t src_read(src_t *s, uint64_t n, float *buf) { return s->flac ? drflac_read_pcm_frames_f32(s->f, n, buf) : drwav_read_pcm_frames_f32(&s->w, n, buf); }
static void src_close(src_t *s) { if (s->flac) drflac_close(s->f); else drwav_uninit(&s->w); }

/* path -> a sample, or NULL (*err 1 unreadable, 2 not enough memory); *cut = 1 when the file was longer than MAX_SECONDS */
sample_t *sample_load(const char *path, int *cut, int *err) {
    src_t s;
    *cut = 0; *err = 1;
    if (!src_open(&s, path)) return NULL;
    uint64_t want = s.frames, cap = (uint64_t)(MAX_SECONDS * s.rate);
    if (want == 0 || s.ch > 16) { src_close(&s); return NULL; }
    if (want > cap) { want = cap; *cut = 1; }
    int same_rate = fabs(s.rate - SR) < 1.0;
    double mb = (double)want * 4.0 / 1048576.0 * (same_rate ? 1.0 : 1.0 + SR / s.rate);
    long avail = free_mb();
    if (avail >= 0 && mb + 150.0 > (double)avail) { src_close(&s); *err = 2; return NULL; }
    float *mono = malloc(sizeof(float) * (size_t)want), *chunk = malloc(sizeof(float) * 4096 * s.ch);
    if (!mono || !chunk) { free(mono); free(chunk); src_close(&s); *err = 2; return NULL; }
    uint64_t got = 0;
    while (got < want) {
        uint64_t k = src_read(&s, want - got < 4096 ? want - got : 4096, chunk);
        if (!k) break;
        for (uint64_t i = 0; i < k; i++) {
            float sum = 0;
            for (unsigned c = 0; c < s.ch; c++) sum += chunk[i * s.ch + c];
            mono[got + i] = sum / (float)s.ch;
        }
        got += k;
    }
    free(chunk);
    src_close(&s);
    if (got < 64) { free(mono); return NULL; }
    sample_t *out = calloc(1, sizeof *out);
    if (!out) { free(mono); *err = 2; return NULL; }
    if (same_rate) { out->d = mono; out->n = (int)got; }
    else {   /* linear resampling to 44.1 kHz */
        int n = (int)((double)got * SR / s.rate);
        float *r = n >= 64 ? malloc(sizeof(float) * (size_t)n) : NULL;
        if (!r) { free(mono); free(out); *err = 2; return NULL; }
        double step = s.rate / SR;
        for (int i = 0; i < n; i++) {
            double x = i * step;
            uint64_t j = (uint64_t)x;
            float f = (float)(x - (double)j), a = mono[j < got ? j : got - 1], b = mono[j + 1 < got ? j + 1 : got - 1];
            r[i] = a + (b - a) * f;
        }
        free(mono);
        out->d = r; out->n = n;
    }
    *err = 0;
    {   /* the average loudness (GRAIN ALGO FOLLOW), once here instead of on the audio thread: 4096 reads spread over the sample */
        int st = out->n / 4096 > 1 ? out->n / 4096 : 1, m = 0; double t = 0;
        for (int i = 0; i < out->n; i += st, m++) t += (double)out->d[i] * out->d[i];
        out->avg_db = 20.0f * log10f(sqrtf((float)(t / (m > 0 ? m : 1))) + 1e-6f);
    }
    sample_peaks(out);
    return out;
}
/* the screen's waveform (S4): per column the highest and lowest sample, and how bright it sounds: the energy of the
 * sample-to-sample change against the energy of the signal (about 2 pi f / SR for a sine of f Hz) */
void sample_peaks(sample_t *s) {
    for (int c = 0; c < WAVE_COLS; c++) {
        int a = (int)((int64_t)s->n * c / WAVE_COLS), b = (int)((int64_t)s->n * (c + 1) / WAVE_COLS);
        if (b <= a) b = a + 1;
        if (b > s->n) b = s->n;
        float mx = 0, mn = 0; double e = 1e-12, de = 0;
        for (int i = a; i < b; i++) {
            float x = s->d[i];
            if (x > mx) mx = x;
            if (x < mn) mn = x;
            e += (double)x * x;
            if (i > 0) { double d = x - s->d[i - 1]; de += d * d; }
        }
        float r = sqrtf((float)(de / e)), t = (r - 0.03f) / 0.5f;
        s->pk_mx[c] = (uint8_t)lrintf(clampf(mx, 0, 1) * 255.0f);
        s->pk_mn[c] = (uint8_t)lrintf(clampf(-mn, 0, 1) * 255.0f);
        s->pk_hf[c] = (uint8_t)lrintf(clampf(t, 0, 1) * 255.0f);
    }
}
void sample_free(sample_t *s) { if (s) { free(s->d); free(s); } }

/* a replaced sample may be freed once no grain reads it (and a second has passed: a block in flight still holds the pointer) */
static void sweep(silo_t *e, int all) {
    sample_t **pp = &e->retired;
    double now = mono_now();
    while (*pp) {
        sample_t *s = *pp;
        int used = 0;
        if (!all) {
            if (now - s->retired_at < 1.0) used = 1;
            for (int i = 0; i < NGRAIN && !used; i++) if (__atomic_load_n(&e->g[i].on, __ATOMIC_ACQUIRE) && e->g[i].s == s) used = 1;
        }
        if (used) pp = &s->retired;
        else { *pp = s->retired; sample_free(s); }
    }
}
static void install(silo_t *e, int L, sample_t *s, const char *path) {
    sample_t *old = __atomic_exchange_n(&e->smp[L], s, __ATOMIC_ACQ_REL);
    snprintf(e->smp_path[L], sizeof e->smp_path[L], "%s", path);
    if (old) { old->retired_at = mono_now(); old->retired = e->retired; e->retired = old; }
}
static void *worker(void *p) {
    silo_t *e = p;
    pthread_mutex_lock(&e->lk);
    while (!e->stop) {
        int did = 0;
        for (int L = 0; L < NGROUP && !e->stop; L++) {
            if (!e->req[L]) continue;
            char path[PATH_N];
            snprintf(path, sizeof path, "%s", e->req_path[L]);
            e->req[L] = 0;
            pthread_mutex_unlock(&e->lk);
            int cut, err;
            sample_t *s = path[0] ? sample_load(path, &cut, &err) : NULL;
            pthread_mutex_lock(&e->lk);
            if (s || !path[0]) install(e, L, s, path);   /* a failed load keeps what the group has */
            if (s) silo_log("sample: %p group %d loaded %s (%.1f s%s)", (void *)e, L + 1, path, s->n / SR, cut ? ", cut" : "");
            else if (path[0]) silo_log("sample: %p group %d FAILED (%s) %s", (void *)e, L + 1, err == 2 ? "memory" : "unreadable", path);
            else silo_log("sample: %p group %d emptied", (void *)e, L + 1);
            did = 1;
        }
        did |= preset_worker_step(e);
        if (did && e->wake_fn) {   /* not under the lock: the host may call back in */
            void (*fn)(void *) = e->wake_fn; void *ctx = e->wake_ctx;
            pthread_mutex_unlock(&e->lk); fn(ctx); pthread_mutex_lock(&e->lk);
        }
        if (!did) {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_nsec += 100000000;
            if (ts.tv_nsec >= 1000000000) { ts.tv_nsec -= 1000000000; ts.tv_sec++; }
            pthread_cond_timedwait(&e->cv, &e->lk, &ts);
            sweep(e, 0);
            pthread_mutex_unlock(&e->lk); browse_tick(e); diag_tick(e); silo_log_flush(); pthread_mutex_lock(&e->lk);
        }
    }
    pthread_mutex_unlock(&e->lk);
    return NULL;
}
int worker_start(silo_t *e) {
    pthread_mutex_init(&e->lk, NULL);
    pthread_cond_init(&e->cv, NULL);
    e->th_on = pthread_create(&e->th, NULL, worker, e) == 0;
    return e->th_on;
}
void worker_on_wake(silo_t *e, void (*fn)(void *), void *ctx) { pthread_mutex_lock(&e->lk); e->wake_ctx = ctx; e->wake_fn = fn; pthread_mutex_unlock(&e->lk); }
void worker_stop(silo_t *e) {
    pthread_mutex_lock(&e->lk); e->stop = 1; pthread_cond_signal(&e->cv); pthread_mutex_unlock(&e->lk);
    if (e->th_on) pthread_join(e->th, NULL);
    for (int L = 0; L < NGROUP; L++) { sample_free(e->smp[L]); e->smp[L] = NULL; }
    sweep(e, 1);
    pthread_mutex_destroy(&e->lk);
    pthread_cond_destroy(&e->cv);
}
/* asks the worker for a sample (path "" = none); never blocks for the load itself */
void sample_request(silo_t *e, int L, const char *path) {
    if (L < 0 || L >= NGROUP) return;
    pthread_mutex_lock(&e->lk);
    snprintf(e->req_path[L], sizeof e->req_path[L], "%s", path);
    e->req[L] = 1;
    pthread_cond_signal(&e->cv);
    pthread_mutex_unlock(&e->lk);
}
