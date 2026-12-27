/* SILO: the sample lists. Per group one list: the drives, or a folder (".." first, then its subfolders, then its audio
 * files, each by name). SAMPLE n (wav1-4) spreads its range evenly over the list: entry k holds [k/n, (k+1)/n), and the
 * knob is put at (k + 0.5) / n whenever the list or the selection changes. A file the knob rests on for half a second
 * loads; folders are entered from the screen. Where each group last looked is kept in browse.txt beside the plugin.
 * Behaviour: spec/ENGINE.md "Sample browser".
 * Copyright (c) 2026 helmz.stu, MIT License.
 *
 * Threads: the worker (browse_tick: the knobs, the rest loads), the overlay thread (the screen's taps and rows) and the
 * host's display calls (browse_label). Lists are built without the lock and swapped in under it; nothing that waits on
 * a disk runs with the lock held. */
#define _GNU_SOURCE
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include "silo.h"

#define BR_MAX 4000          /* entries per list at most */
#define BR_DRIVES 16
#define REST_S 0.5

enum { K_NONE, K_FILE, K_DIR, K_UP, K_DRIVE };
typedef struct { char name[120]; unsigned char kind; } ent_t;
typedef struct { char dir[PATH_N]; ent_t *ent; int n, sel, built; double moved; int pend; } list_t;   /* dir "": the drives */
struct browse {
    pthread_mutex_t lk;
    list_t g[NGROUP];
    int nd; char dname[BR_DRIVES][64], dpath[BR_DRIVES][PATH_N];
    char last[NGROUP][PATH_N];   /* browse.txt */
};

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec * 1e-9; }
static int is_dir(const char *p) { struct stat s; return !stat(p, &s) && S_ISDIR(s.st_mode); }
static int audio_file(const char *n) {
    size_t l = strlen(n);
    return l > 4 && (!strcasecmp(n + l - 4, ".wav") || (l > 5 && (!strcasecmp(n + l - 5, ".flac") || !strcasecmp(n + l - 5, ".aiff"))) || !strcasecmp(n + l - 4, ".aif"));
}
static int ent_cmp(const void *a, const void *b) {
    const ent_t *x = a, *y = b;
    if (x->kind != y->kind) return x->kind == K_DIR ? -1 : 1;   /* folders before files */
    return strcasecmp(x->name, y->name);
}

/* ---------------------------------------------------------------- drives */
/* /proc/mounts writes a space as \040 (and tab, newline, backslash likewise) */
static void unescape(char *s) {
    char *o = s;
    for (char *i = s; *i; i++) {
        if (i[0] == '\\' && i[1] >= '0' && i[1] <= '3' && i[2] >= '0' && i[2] <= '7' && i[3] >= '0' && i[3] <= '7') {
            *o++ = (char)((i[1] - '0') * 64 + (i[2] - '0') * 8 + (i[3] - '0')); i += 3;
        } else *o++ = *i;
    }
    *o = 0;
}
static int removable_fs(const char *t) {
    static const char *const ok[] = {"vfat", "exfat", "ntfs", "ntfs3", "fuseblk", "ext2", "ext3", "ext4", "f2fs", "hfsplus", "btrfs", "xfs"};
    for (size_t i = 0; i < sizeof ok / sizeof ok[0]; i++) if (!strcmp(t, ok[i])) return 1;
    return 0;
}
static int user_place(const char *m) {
    static const char *const at[] = {"/media/", "/mnt/", "/run/media/", "/storage/", "/home/", "/nvme"};
    for (size_t i = 0; i < sizeof at / sizeof at[0]; i++) if (!strncmp(m, at[i], strlen(at[i]))) return 1;
    return 0;
}
/* the library, the internal card, and every disk mounted where a user's disks go; one entry per real folder */
static int find_drives(const silo_t *e, char names[BR_DRIVES][64], char paths[BR_DRIVES][PATH_N]) {
    int n = 0;
    char real[BR_DRIVES][PATH_MAX];
    #define ADD(nm, p) do { char r_[PATH_MAX]; if (n < BR_DRIVES && is_dir(p) && realpath(p, r_)) { int dup_ = 0; \
        for (int j = 0; j < n; j++) dup_ |= !strcmp(real[j], r_); \
        if (!dup_) { snprintf(real[n], sizeof real[n], "%s", r_); snprintf(names[n], 64, "%s", nm); snprintf(paths[n], PATH_N, "%s", p); n++; } } } while (0)
    ADD("SILO SAMPLES", e->samples_dir);
    ADD("INTERNAL", "/sdcard");
    FILE *f = fopen("/proc/mounts", "r");
    if (f) {
        char line[2 * PATH_N], dev[PATH_N], mnt[PATH_N], type[64];
        while (fgets(line, sizeof line, f) && n < BR_DRIVES) {
            if (sscanf(line, "%1023s %1023s %63s", dev, mnt, type) != 3) continue;
            unescape(mnt);
            if (!removable_fs(type) || !user_place(mnt)) continue;
            const char *nm = strrchr(mnt, '/');
            nm = nm && nm[1] ? nm + 1 : mnt;
            char up[64]; int k = 0;
            for (; nm[k] && k < 63; k++) up[k] = (char)(nm[k] >= 'a' && nm[k] <= 'z' ? nm[k] - 32 : nm[k]);
            up[k] = 0;
            ADD(up, mnt);
        }
        fclose(f);
    }
    #undef ADD
    return n;
}

/* ---------------------------------------------------------------- building a list (no lock) */
static ent_t *read_dir(const char *dir, int *count) {
    ent_t *v = malloc(sizeof(ent_t) * BR_MAX);
    if (!v) { *count = 0; return NULL; }
    int n = 0;
    v[n].kind = K_UP; snprintf(v[n].name, sizeof v[n].name, ".."); n++;
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *de;
        char p[PATH_N + 128];
        while ((de = readdir(d)) && n < BR_MAX) {
            if (de->d_name[0] == '.' || strlen(de->d_name) >= sizeof v[0].name) continue;   /* hidden, and names too long to show */
            int dir_ = de->d_type == DT_DIR, file = de->d_type == DT_REG;
            if (de->d_type == DT_UNKNOWN || de->d_type == DT_LNK) { snprintf(p, sizeof p, "%s/%s", dir, de->d_name); dir_ = is_dir(p); file = !dir_; }
            if (!dir_ && !(file && audio_file(de->d_name))) continue;
            v[n].kind = dir_ ? K_DIR : K_FILE;
            snprintf(v[n].name, sizeof v[n].name, "%s", de->d_name);
            n++;
        }
        closedir(d);
    }
    qsort(v + 1, (size_t)(n - 1), sizeof v[0], ent_cmp);
    *count = n;
    return v;
}

/* ---------------------------------------------------------------- under the lock */
static void knob_follow(silo_t *e, int L) {   /* lock held: the knob sits in the selection's middle */
    list_t *g = &e->br->g[L];
    if (g->n > 0) ui_set(e, P_WAV1 + L, ((float)g->sel + 0.5f) / (float)g->n);
}
static void save_last(silo_t *e) {   /* lock held */
    char p[PATH_N + 32];
    snprintf(p, sizeof p, "%s/browse.txt", e->plugin_dir);
    FILE *f = fopen(p, "w");
    if (!f) return;
    for (int L = 0; L < NGROUP; L++) fprintf(f, "%d %s\n", L + 1, e->br->last[L]);
    fclose(f);
}
static void load_last(silo_t *e) {
    char p[PATH_N + 32], line[PATH_N + 16];
    snprintf(p, sizeof p, "%s/browse.txt", e->plugin_dir);
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        int L = line[0] - '1';
        if (L >= 0 && L < NGROUP && line[1] == ' ' && line[2] == '/') snprintf(e->br->last[L], PATH_N, "%s", line + 2);
    }
    fclose(f);
}

/* show dir (or the drives: "") in group L's list, selecting the entry named pick (else the first) */
static void show(silo_t *e, int L, const char *dir, const char *pick) {
    struct browse *b = e->br;
    ent_t *v; int n;
    static __thread char dn[BR_DRIVES][64], dp[BR_DRIVES][PATH_N];   /* 16 KB: off the stack */
    int nd = find_drives(e, dn, dp);   /* every time: a drive's top is where BACK goes to the drives; titles name the drive */
    if (!dir[0]) {
        v = malloc(sizeof(ent_t) * (nd ? nd : 1));
        n = 0;
        if (v) for (int i = 0; i < nd; i++) { v[n].kind = K_DRIVE; snprintf(v[n].name, sizeof v[n].name, "%s", dn[i]); n++; }
    } else v = read_dir(dir, &n);
    pthread_mutex_lock(&b->lk);
    list_t *g = &b->g[L];
    free(g->ent);
    g->ent = v; g->n = v ? n : 0; g->sel = 0; g->built = 1; g->pend = 0;
    snprintf(g->dir, sizeof g->dir, "%s", dir);
    b->nd = nd; memcpy(b->dname, dn, sizeof b->dname); memcpy(b->dpath, dp, sizeof b->dpath);
    if (pick && pick[0]) for (int i = 0; i < g->n; i++) if (!strcmp(g->ent[i].name, pick)) { g->sel = i; break; }
    if (dir[0] && strcmp(b->last[L], dir)) { snprintf(b->last[L], PATH_N, "%s", dir); save_last(e); }
    knob_follow(e, L);
    pthread_mutex_unlock(&b->lk);
}

/* ---------------------------------------------------------------- the interface */
int browse_init(silo_t *e) {
    e->br = calloc(1, sizeof *e->br);
    if (!e->br) return 0;
    pthread_mutex_init(&e->br->lk, NULL);
    load_last(e);
    return 1;
}
void browse_free(silo_t *e) {
    if (!e->br) return;
    for (int L = 0; L < NGROUP; L++) free(e->br->g[L].ent);
    pthread_mutex_destroy(&e->br->lk);
    free(e->br); e->br = NULL;
}
void browse_open(silo_t *e, int L) {
    if (!e->br || L < 0 || L >= NGROUP) return;
    char dir[PATH_N], pick[PATH_N] = "";
    pthread_mutex_lock(&e->lk);
    snprintf(dir, sizeof dir, "%s", e->smp_path[L]);
    pthread_mutex_unlock(&e->lk);
    char *sl = strrchr(dir, '/');
    if (dir[0] == '/' && sl && sl != dir) { snprintf(pick, sizeof pick, "%s", sl + 1); *sl = 0; }   /* where its sample is */
    else dir[0] = 0;
    if (!dir[0] || !is_dir(dir)) {
        pthread_mutex_lock(&e->br->lk);
        snprintf(dir, sizeof dir, "%s", e->br->last[L]);
        pthread_mutex_unlock(&e->br->lk);
        pick[0] = 0;
        if (!dir[0] || !is_dir(dir)) snprintf(dir, sizeof dir, "%s", is_dir(e->samples_dir) ? e->samples_dir : "");
    }
    show(e, L, dir, pick);
}
static int load_sel(silo_t *e, int L, int now) {   /* lock NOT held. 1 = it is a file (asked for, unless already loaded) */
    char p[PATH_N + 128] = "";
    pthread_mutex_lock(&e->br->lk);
    list_t *g = &e->br->g[L];
    if (g->sel >= 0 && g->sel < g->n && g->ent[g->sel].kind == K_FILE) snprintf(p, sizeof p, "%s/%s", g->dir, g->ent[g->sel].name);
    g->pend = 0;
    pthread_mutex_unlock(&e->br->lk);
    if (!p[0]) return 0;
    pthread_mutex_lock(&e->lk);
    int same = !strcmp(e->smp_path[L], p) || (e->req[L] && !strcmp(e->req_path[L], p));
    pthread_mutex_unlock(&e->lk);
    if (!same) { silo_log("browse: group %d %s %s", L + 1, now ? "loads" : "rested on", p); sample_request(e, L, p); }
    return 1;
}
void browse_select(silo_t *e, int L, int k) {
    if (!e->br || L < 0 || L >= NGROUP) return;
    pthread_mutex_lock(&e->br->lk);
    list_t *g = &e->br->g[L];
    if (k >= 0 && k < g->n && k != g->sel) { g->sel = k; g->moved = now_s(); g->pend = 1; knob_follow(e, L); }
    pthread_mutex_unlock(&e->br->lk);
}
void browse_up(silo_t *e, int L) {
    if (!e->br || L < 0 || L >= NGROUP) return;
    char dir[PATH_N], pick[PATH_N] = "";
    int top = 0;
    pthread_mutex_lock(&e->br->lk);
    list_t *g = &e->br->g[L];
    snprintf(dir, sizeof dir, "%s", g->dir);
    for (int i = 0; i < e->br->nd; i++) top |= !strcmp(e->br->dpath[i], dir);
    pthread_mutex_unlock(&e->br->lk);
    if (!dir[0]) return;   /* the drives: nothing above */
    char *sl = strrchr(dir, '/');
    if (top || !sl || sl == dir) { show(e, L, "", NULL); return; }   /* a drive's top: up to the drives */
    snprintf(pick, sizeof pick, "%s", sl + 1);   /* coming up keeps the folder left selected */
    *sl = 0;
    show(e, L, dir, pick);
}
int browse_enter(silo_t *e, int L) {
    if (!e->br || L < 0 || L >= NGROUP) return 0;
    char to[PATH_N + 128] = ""; int kind = K_NONE;
    pthread_mutex_lock(&e->br->lk);
    list_t *g = &e->br->g[L];
    if (g->sel >= 0 && g->sel < g->n) {
        kind = g->ent[g->sel].kind;
        if (kind == K_DIR) snprintf(to, sizeof to, "%s/%s", g->dir, g->ent[g->sel].name);
        else if (kind == K_DRIVE) for (int i = 0; i < e->br->nd; i++) if (!strcmp(e->br->dname[i], g->ent[g->sel].name)) snprintf(to, sizeof to, "%s", e->br->dpath[i]);
    }
    pthread_mutex_unlock(&e->br->lk);
    if (kind == K_UP) browse_up(e, L);
    else if (kind == K_FILE) return load_sel(e, L, 1);
    else if (to[0] && strlen(to) < PATH_N) show(e, L, to, NULL);
    return 0;
}
int browse_label(silo_t *e, int L, char *b, int n) {
    if (!e->br || L < 0 || L >= NGROUP || n <= 0) return 0;
    int r = 0;
    pthread_mutex_lock(&e->br->lk);
    list_t *g = &e->br->g[L];
    if (g->sel >= 0 && g->sel < g->n) {
        const ent_t *x = &g->ent[g->sel];
        r = snprintf(b, (size_t)n, x->kind == K_DIR ? "%s/" : x->kind == K_UP ? "%s UP" : "%s", x->name);
    }
    pthread_mutex_unlock(&e->br->lk);
    if (!r) {   /* no list yet: the loaded file's name */
        pthread_mutex_lock(&e->lk);
        const char *s = strrchr(e->smp_path[L], '/');
        r = snprintf(b, (size_t)n, "%s", s ? s + 1 : e->smp_path[L][0] ? e->smp_path[L] : "-");
        pthread_mutex_unlock(&e->lk);
    }
    return r;
}
int browse_sel(silo_t *e, int L, int *n) {
    if (!e->br || L < 0 || L >= NGROUP) { *n = 0; return -1; }
    pthread_mutex_lock(&e->br->lk);
    int s = e->br->g[L].sel; *n = e->br->g[L].n;
    pthread_mutex_unlock(&e->br->lk);
    return s;
}
int browse_entry(silo_t *e, int L, int k, char *b, int n) {
    if (!e->br || L < 0 || L >= NGROUP) return 0;
    int kd = 0;
    pthread_mutex_lock(&e->br->lk);
    list_t *g = &e->br->g[L];
    if (k >= 0 && k < g->n) {
        const ent_t *x = &g->ent[k];
        kd = x->kind == K_FILE ? 1 : x->kind == K_DIR ? 2 : x->kind == K_UP ? 3 : 4;
        snprintf(b, (size_t)n, "%s", x->name);
    }
    pthread_mutex_unlock(&e->br->lk);
    return kd;
}
void browse_rows(silo_t *e, int L, int top, browse_rows_t *r) {
    memset(r, 0, sizeof *r);
    r->sel = -1;
    if (!e->br || L < 0 || L >= NGROUP) return;
    pthread_mutex_lock(&e->br->lk);
    list_t *g = &e->br->g[L];
    if (!g->dir[0]) snprintf(r->title, sizeof r->title, "GROUP %d  DRIVES", L + 1);
    else {
        const char *d = g->dir;
        for (int i = 0; i < e->br->nd; i++) {   /* the drive's name for its folder, then the rest of the path */
            size_t l = strlen(e->br->dpath[i]);
            if (!strncmp(d, e->br->dpath[i], l) && (d[l] == '/' || !d[l])) { snprintf(r->title, sizeof r->title, "GROUP %d  %s%s", L + 1, e->br->dname[i], d + l); break; }
        }
        if (!r->title[0]) snprintf(r->title, sizeof r->title, "GROUP %d  %s", L + 1, d);
    }
    if (top < 0) top = g->sel - 1;
    if (top > g->n - 4) top = g->n - 4;
    if (top < 0) top = 0;
    r->n = g->n; r->sel = g->sel; r->kind[0] = 0;
    for (int i = 0; i < 4 && top + i < g->n; i++) {
        const ent_t *x = &g->ent[top + i];
        r->kind[i] = x->kind == K_FILE ? 1 : x->kind == K_DIR ? 2 : x->kind == K_UP ? 3 : 4;
        snprintf(r->row[i], sizeof r->row[i], "%s", x->name);
    }
    r->sel = g->sel - top;   /* the selection's row (may be off the 4) */
    pthread_mutex_unlock(&e->br->lk);
}
/* the worker: a turned knob selects the entry its value falls in; an entry rested on loads */
void browse_tick(silo_t *e) {
    if (!e->br) return;
    double t = now_s();
    for (int L = 0; L < NGROUP; L++) {
        if (__atomic_exchange_n(&e->br_knob[L], 0, __ATOMIC_ACQ_REL)) {
            pthread_mutex_lock(&e->br->lk);
            int built = e->br->g[L].built;
            pthread_mutex_unlock(&e->br->lk);
            if (!built) browse_open(e, L);
            pthread_mutex_lock(&e->br->lk);
            list_t *g = &e->br->g[L];
            if (g->n > 0) {
                int k = (int)(clampf(e->val[P_WAV1 + L], 0, 1) * (float)g->n);
                if (k >= g->n) k = g->n - 1;
                if (k != g->sel) { g->sel = k; g->moved = t; g->pend = 1; }
            }
            pthread_mutex_unlock(&e->br->lk);
        }
        pthread_mutex_lock(&e->br->lk);
        int due = e->br->g[L].pend && t - e->br->g[L].moved >= REST_S;
        pthread_mutex_unlock(&e->br->lk);
        if (due) load_sel(e, L, 0);
    }
}
