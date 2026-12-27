/* SILO: where its files are, and presets. Copyright (c) 2026 helmz.stu, MIT License.
 *
 * Folders: the plugin's own (found from this library), its Samples and Presets beside it, user presets in User; silo_paths.conf beside the
 * plugin may move the sample library ("samples=/abs/path") and the user presets ("user=/abs/path").
 *
 * A preset file (.silo, text): "#silo <n>", "name <text>", "sample<N> <path>" (relative to the sample library, or absolute; "-" = none),
 * then "<key> <value>" for the sound settings. Keys this build does not know are skipped (v0.15.4's NOTE FILTER ones). Factory presets:
 * the Presets folder's .silo files in name order, after INIT PAD (F001). User presets: User/u001.silo .. u999.silo.
 *
 * Loading never touches a file on the audio thread: preset_request() only asks; the worker reads the file into a preset_t; the audio
 * thread applies its values at the start of a block (preset_take); the worker then starts the sample loads. The newest request wins; a
 * project load (preset_cancel) overtakes one in flight. Saving runs on the worker too. */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "silo.h"
#include "silo_display.h"

int silo_preset_sync;   /* tests: load and save at once on the calling thread */

/* ---------------------------------------------------------------- folders */
static int mkdirs(const char *path) {
    char p[PATH_N];
    snprintf(p, sizeof p, "%s", path);
    for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; if (mkdir(p, 0755) && errno != EEXIST) return 0; *s = '/'; }
    return !mkdir(p, 0755) || errno == EEXIST;
}
static int is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }
static int is_file(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISREG(st.st_mode); }

void paths_init(silo_t *e) {
    Dl_info di;
    snprintf(e->plugin_dir, sizeof e->plugin_dir, ".");
    if (dladdr((void *)paths_init, &di) && di.dli_fname && di.dli_fname[0] == '/') {
        snprintf(e->plugin_dir, sizeof e->plugin_dir, "%s", di.dli_fname);
        char *sl = strrchr(e->plugin_dir, '/');
        if (sl && sl != e->plugin_dir) *sl = 0;
    }
    silo_log_dir(e->plugin_dir);
    snprintf(e->samples_dir, sizeof e->samples_dir, "%s/Samples", e->plugin_dir);
    snprintf(e->user_dir, sizeof e->user_dir, "%s/User", e->plugin_dir);
    char p[PATH_N + 32], line[PATH_N + 32];
    snprintf(p, sizeof p, "%s/silo_paths.conf", e->plugin_dir);
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (line[0] == '#' || !eq || eq[1] != '/') continue;
        *eq = 0;
        if (!strcmp(line, "samples") && is_dir(eq + 1)) snprintf(e->samples_dir, sizeof e->samples_dir, "%s", eq + 1);   /* else: drive unplugged */
        else if (!strcmp(line, "user")) snprintf(e->user_dir, sizeof e->user_dir, "%s", eq + 1);
    }
    fclose(f);
}

/* ---------------------------------------------------------------- the factory list */
static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static void read_name(const char *path, char *name, int n) {
    FILE *f = fopen(path, "r");
    char line[128];
    name[0] = 0;
    if (!f) return;
    while (fgets(line, sizeof line, f)) if (!strncmp(line, "name ", 5)) { line[strcspn(line, "\r\n")] = 0; snprintf(name, (size_t)n, "%s", line + 5); break; }
    fclose(f);
}
void factory_scan(silo_t *e) {
    char dir[PATH_N + 16];
    snprintf(dir, sizeof dir, "%s/Presets", e->plugin_dir);
    e->nfac = 0;
    DIR *d = opendir(dir);
    if (!d) return;
    char *names[NFAC];
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d)) && n < NFAC) {
        size_t l = strlen(de->d_name);
        if (de->d_name[0] != '.' && l > 5 && !strcmp(de->d_name + l - 5, ".silo")) names[n++] = strdup(de->d_name);
    }
    closedir(d);
    qsort(names, (size_t)n, sizeof *names, by_name);
    for (int i = 0; i < n; i++) {
        if (names[i]) {
            snprintf(e->fac_path[e->nfac], PATH_N, "%s/%s", dir, names[i]);
            read_name(e->fac_path[e->nfac], e->fac_name[e->nfac], sizeof e->fac_name[0]);
            if (!e->fac_name[e->nfac][0]) snprintf(e->fac_name[e->nfac], sizeof e->fac_name[0], "%.40s", names[i]);
            e->nfac++;
        }
        free(names[i]);
    }
}
int factory_count(const silo_t *e) { return 1 + e->nfac; }
void factory_name(const silo_t *e, int n, char *b, int len) {
    if (n == 0) snprintf(b, (size_t)len, "INIT PAD");
    else if (n >= 1 && n <= e->nfac) snprintf(b, (size_t)len, "%s", e->fac_name[n - 1]);
    else snprintf(b, (size_t)len, "-");
}
static void user_path(const silo_t *e, int slot, char *p, size_t n) { snprintf(p, n, "%s/u%03d.silo", e->user_dir, slot); }
/* the screen's user list (S5): which slots hold a preset, and their names; has[1..NUSER], name[1..NUSER] */
void user_names(const silo_t *e, unsigned char *has, char (*name)[28]) {
    memset(has, 0, NUSER + 1);
    DIR *d = opendir(e->user_dir);
    if (!d) return;
    struct dirent *de;
    char p[PATH_N + 32];
    while ((de = readdir(d))) {
        int k = 0; char tail[8] = "";
        if (sscanf(de->d_name, "u%3d.%7s", &k, tail) != 2 || strcmp(tail, "silo") || k < 1 || k > NUSER || strlen(de->d_name) != 9) continue;
        snprintf(p, sizeof p, "%s/%s", e->user_dir, de->d_name);
        has[k] = 1;
        read_name(p, name[k], 28);
        if (!name[k][0]) snprintf(name[k], 28, "USER %d", k);
    }
    closedir(d);
}

/* ---------------------------------------------------------------- reading and writing */
static int find_key(const char *k) { for (int i = 0; i < NP; i++) if (!strcmp(PARAMS[i].key, k)) return i; return -1; }
/* a preset file into im; 0 = not there or not a SILO preset */
static int preset_read(const char *path, preset_t *im) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[PATH_N + 64];
    if (!fgets(line, sizeof line, f) || strncmp(line, "#silo ", 6)) { fclose(f); return 0; }
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        int L;
        if (!strncmp(line, "name ", 5)) { snprintf(im->name, sizeof im->name, "%s", line + 5); continue; }
        if (!strncmp(line, "sample", 6) && line[6] >= '1' && line[6] <= '4' && line[7] == ' ') {
            L = line[6] - '1';
            snprintf(im->smp[L], sizeof im->smp[L], "%s", line + 8);
            im->has[L] = 1;
            continue;
        }
        char key[32]; float v;
        if (sscanf(line, "%31s %f", key, &v) != 2 || !isfinite(v)) continue;
        int i = find_key(key);
        if (i >= 0 && SOUND[i] && im->np < NP) { im->idx[im->np] = (short)i; im->v[im->np++] = clampf(v, PARAMS[i].min, PARAMS[i].max); }
    }
    fclose(f);
    return 1;
}
/* a sample entry to a full path ("" = none) */
static void sample_full(const silo_t *e, const char *s, char *out, size_t n) {
    if (!s[0] || !strcmp(s, "-")) out[0] = 0;
    else if (s[0] == '/') snprintf(out, n, "%s", s);
    else snprintf(out, n, "%s/%s", e->samples_dir, s);
}
static int preset_write(const silo_t *e, const char *path, const char *name, const float *val, char smp[NGROUP][PATH_N]) {
    char tmp[PATH_N + 16];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return 0;
    fprintf(f, "#silo 5\nname %s\n", name);
    size_t sl = strlen(e->samples_dir);
    for (int L = 0; L < NGROUP; L++) {
        const char *s = smp[L];
        if (!s[0]) fprintf(f, "sample%d -\n", L + 1);
        else if (sl && !strncmp(s, e->samples_dir, sl) && s[sl] == '/') fprintf(f, "sample%d %s\n", L + 1, s + sl + 1);
        else fprintf(f, "sample%d %s\n", L + 1, s);
    }
    for (int i = 0; i < NP; i++) if (SOUND[i]) fprintf(f, "%s %.6f\n", PARAMS[i].key, val[i]);
    int ok = fclose(f) == 0;
    return ok && rename(tmp, path) == 0;
}

/* ---------------------------------------------------------------- loading */
/* INIT PAD's samples (as SILO v0.15): the audio files in the library's "Default" folder, by name; group N gets the Nth
 * (round again when there are fewer than four). None there: the groups keep what they have. */
static int audio_name(const char *n) {
    size_t l = strlen(n);
    return n[0] != '.' && ((l > 4 && !strcasecmp(n + l - 4, ".wav")) || (l > 5 && !strcasecmp(n + l - 5, ".flac")));   /* what the loader reads */
}
static int cmp_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
int default_samples(const silo_t *e, char out[NGROUP][PATH_N]) {
    char d[PATH_N + 16], *names[64]; int n = 0;
    snprintf(d, sizeof d, "%s/Default", e->samples_dir);
    DIR *dd = opendir(d);
    if (!dd) return 0;
    struct dirent *de;
    while ((de = readdir(dd)) && n < 64) if (audio_name(de->d_name) && (names[n] = strdup(de->d_name))) n++;
    closedir(dd);
    if (n) qsort(names, (size_t)n, sizeof names[0], cmp_name);
    for (int L = 0; L < NGROUP && n; L++) snprintf(out[L], PATH_N, "%s/%s", d, names[L % n]);
    for (int i = 0; i < n; i++) free(names[i]);
    return n > 0;
}
/* the file side (worker, or the caller when silo_preset_sync) */
static void preset_job(silo_t *e, int kind, int n, preset_t *im) {
    memset(im, 0, sizeof *im);
    im->kind = kind;
    if (kind == 1) {
        n = n < 0 ? 0 : n >= factory_count(e) ? factory_count(e) - 1 : n;
        im->ok = 1;
        if (n == 0 || !preset_read(e->fac_path[n - 1], im)) {
            im->init = 1; im->np = 0; memset(im->has, 0, sizeof im->has);
            if (n == 0 && default_samples(e, im->smp)) for (int L = 0; L < NGROUP; L++) im->has[L] = 1;   /* INIT PAD: the Default folder */
        }
        factory_name(e, n, im->name, sizeof im->name);
    } else {
        n = n < 1 ? 1 : n > NUSER ? NUSER : n;
        char p[PATH_N + 16];
        user_path(e, n, p, sizeof p);
        im->ok = preset_read(p, im);
    }
    im->n = n;
    for (int L = 0; L < NGROUP; L++) if (im->has[L]) {   /* a sample that is not there: the group keeps what it has */
        char full[PATH_N];
        sample_full(e, im->smp[L], full, sizeof full);
        if (full[0] && !is_file(full)) { im->has[L] = 0; im->missing[L] = 1; silo_log("preset: sample %d not found: %s", L + 1, full); }
        else snprintf(im->smp[L], sizeof im->smp[L], "%s", full);
    }
}
/* the value side (audio thread at a block's start): every sound setting to its default, then INIT PAD's or the file's */
static void preset_apply(silo_t *e, const preset_t *im) {
    silo_log("preset: %p applies %s %d (%s)", (void *)e, im->kind == 1 ? "factory" : "user", im->n, im->ok ? im->name : "empty");
    if (im->kind == 2 && !im->ok) { snprintf(e->preset_status, sizeof e->preset_status, "U%03d  (EMPTY)", im->n); return; }
    for (int i = 0; i < NP; i++) if (SOUND[i]) e->val[i] = param_default(i);
    if (im->init) init_sound(e);
    for (int k = 0; k < im->np; k++) e->val[im->idx[k]] = im->v[k];
    for (int L = 0; L < NGROUP; L++) e->smp_missing[L] = im->missing[L];
    e->user_active = im->kind == 2;
    if (im->kind == 1) { e->val[P_PRESET] = (float)im->n; snprintf(e->preset_status, sizeof e->preset_status, "F%03d  %s", im->n + 1, im->name); }
    else { e->val[P_USER] = (float)im->n; snprintf(e->preset_status, sizeof e->preset_status, "U%03d  %s", im->n, im->name[0] ? im->name : "USER"); }
    core_settings_changed(e, -1);
    for (int i = 0; i < NP; i++) if (SOUND[i]) e->dirty[i] = 1;
    e->dirty[P_PRESET] = e->dirty[P_USER] = 1;
    e->changed = 1;
}
static void start_samples(silo_t *e, const preset_t *im) {   /* worker, e->lk held */
    for (int L = 0; L < NGROUP; L++) if (im->has[L]) {
        snprintf(e->req_path[L], sizeof e->req_path[L], "%s", im->smp[L]);
        e->req[L] = 1;
    }
}
static void wake(silo_t *e) { if (pthread_mutex_trylock(&e->lk) == 0) { pthread_cond_signal(&e->cv); pthread_mutex_unlock(&e->lk); } }   /* else the 100 ms tick */

void preset_request(silo_t *e, int kind, int n) {
    if (silo_preset_sync || !e->th_on) {
        preset_job(e, kind, n, e->pimg);
        preset_apply(e, e->pimg);
        pthread_mutex_lock(&e->lk); start_samples(e, e->pimg); pthread_cond_signal(&e->cv); pthread_mutex_unlock(&e->lk);
        return;
    }
    silo_log("preset: %p asks for %s %d", (void *)e, kind == 1 ? "factory" : "user", n);
    __atomic_add_fetch(&e->pgen, 1, __ATOMIC_ACQ_REL);
    __atomic_store_n(&e->preq, (kind << 16) | (n & 0xffff), __ATOMIC_RELEASE);
    wake(e);
}
void preset_cancel(silo_t *e) { __atomic_add_fetch(&e->pgen, 1, __ATOMIC_ACQ_REL); __atomic_store_n(&e->preq, 0, __ATOMIC_RELEASE); }
int preset_loading(const silo_t *e) {
    return __atomic_load_n(&e->preq, __ATOMIC_ACQUIRE) || __atomic_load_n(&e->pstage, __ATOMIC_ACQUIRE) != 0;
}
/* audio thread, a block's start */
void preset_take(silo_t *e) {
    if (__atomic_load_n(&e->pstage, __ATOMIC_ACQUIRE) != 1) return;
    int cur = e->pimg->gen == __atomic_load_n(&e->pgen, __ATOMIC_ACQUIRE);
    if (cur) preset_apply(e, e->pimg);
    __atomic_store_n(&e->pstage, cur ? 2 : 0, __ATOMIC_RELEASE);   /* 2: applied, the worker starts its samples */
    wake(e);
}
/* worker, e->lk held: one step of loading or saving; 1 = did something */
int preset_worker_step(silo_t *e) {
    int st = __atomic_load_n(&e->pstage, __ATOMIC_ACQUIRE);
    if (st == 2) {
        if (e->pimg->gen == __atomic_load_n(&e->pgen, __ATOMIC_ACQUIRE)) start_samples(e, e->pimg);   /* else a project came in between */
        __atomic_store_n(&e->pstage, 0, __ATOMIC_RELEASE);
        return 1;
    }
    if (st == 1) return 0;   /* waiting for the audio thread */
    int rq = __atomic_exchange_n(&e->preq, 0, __ATOMIC_ACQ_REL);
    if (rq) {
        int gen = __atomic_load_n(&e->pgen, __ATOMIC_ACQUIRE);
        pthread_mutex_unlock(&e->lk);
        preset_job(e, rq >> 16, rq & 0xffff, e->pimg);
        pthread_mutex_lock(&e->lk);
        e->pimg->gen = gen;
        __atomic_store_n(&e->pstage, 1, __ATOMIC_RELEASE);
        return 1;
    }
    int slot = __atomic_exchange_n(&e->save_slot, 0, __ATOMIC_ACQ_REL);
    if (slot < 0) {   /* the first free slot */
        char p[PATH_N + 16];
        slot = 0;
        for (int k = 1; k <= NUSER && !slot; k++) { user_path(e, k, p, sizeof p); if (!is_file(p)) slot = k; }
        if (!slot) { snprintf(e->preset_status, sizeof e->preset_status, "SAVE FAILED (NO FREE SLOT)"); e->save_result = -1; return 1; }
    }
    if (slot) {
        float val[NP];
        char smp[NGROUP][PATH_N], name[48], p[PATH_N + 16];
        memcpy(val, e->val, sizeof val);   /* settings move only by whole floats: a copy is enough */
        memcpy(smp, e->smp_path, sizeof smp);
        if (e->save_name[0]) snprintf(name, sizeof name, "%s", e->save_name); else snprintf(name, sizeof name, "USER %d", slot);
        pthread_mutex_unlock(&e->lk);
        user_path(e, slot, p, sizeof p);
        int ok = mkdirs(e->user_dir) && preset_write(e, p, name, val, smp);
        pthread_mutex_lock(&e->lk);
        if (ok) { e->val[P_USER] = (float)slot; e->dirty[P_USER] = 1; e->user_active = 1; snprintf(e->preset_status, sizeof e->preset_status, "U%03d  %s", slot, name); }
        else snprintf(e->preset_status, sizeof e->preset_status, "SAVE FAILED (U%03d)", slot);
        e->save_result = ok ? 1 : -1;
        e->changed = 1;
        return 1;
    }
    return 0;
}
/* asks the worker to save the sound into user slot (1..999) under name. name NULL: "USER <slot>", and nothing blocks (safe on the audio
 * thread: SAVE pressed); with a name (the keyboard, S4) the caller is not the audio thread */
void preset_save(silo_t *e, int slot, const char *name) {   /* slot -1: the first free one */
    if (slot != -1 && (slot < 1 || slot > NUSER)) return;
    if (!name && !silo_preset_sync && e->th_on) {
        e->save_name[0] = 0;
        e->save_result = 0;
        __atomic_store_n(&e->save_slot, slot, __ATOMIC_RELEASE);
        wake(e);
        return;
    }
    pthread_mutex_lock(&e->lk);
    snprintf(e->save_name, sizeof e->save_name, "%.27s", name ? name : "");
    e->save_result = 0;
    __atomic_store_n(&e->save_slot, slot, __ATOMIC_RELEASE);
    if (silo_preset_sync || !e->th_on) preset_worker_step(e);
    pthread_cond_signal(&e->cv);
    pthread_mutex_unlock(&e->lk);
}
