/* SILO rewrite, S0: records a built SILO's behaviour (not its code) as the spec to match: for every parameter its name, its
 * starting value in a new instance, and the text MPC shows for it across its range (every step of a stepped one, 101 points of a
 * continuous one). One new instance per parameter, so no setting leaks into the next.
 *   spec_dump-aarch64 <plugin .so> <params.json of that build> > display.tsv
 * Output (tab separated): index key name norm text; plus "#init" lines: index key norm-in-a-new-instance text */
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct AEffect AEffect;
typedef intptr_t (*disp_t)(AEffect *, int32_t, int32_t, intptr_t, void *, float);
typedef void (*proc_t)(AEffect *, float **, float **, int32_t);
struct AEffect { int32_t magic; disp_t dispatcher; proc_t pd; void (*setParameter)(AEffect *, int32_t, float); float (*getParameter)(AEffect *, int32_t);
    int32_t numPrograms, numParams, numInputs, numOutputs, flags; intptr_t r1, r2; int32_t d, rq, oq; float io; void *object, *user; int32_t uid, ver; proc_t pr; };
static intptr_t master(AEffect *e, int32_t op, int32_t i, intptr_t v, void *p, float o) { (void)e; (void)i; (void)v; (void)p; (void)o; return op == 1 ? 2400 : 0; }
static AEffect *(*entry)(void *);
static float L[128], R[128];
static AEffect *open_fx(void) {
    AEffect *e = entry((void *)master);
    e->dispatcher(e, 10, 0, 0, NULL, 44100.f); e->dispatcher(e, 11, 0, 128, NULL, 0); e->dispatcher(e, 0, 0, 0, NULL, 0); e->dispatcher(e, 12, 0, 1, NULL, 0);
    return e;
}
static void block(AEffect *e) { float *o[2] = {L, R}; e->pr(e, o, o, 128); }
static void text(AEffect *e, int i, char *b) { char d[256] = "", l[64] = ""; e->dispatcher(e, 7, i, 0, d, 0); e->dispatcher(e, 6, i, 0, l, 0); snprintf(b, 320, "%s%s%s", d, l[0] ? " " : "", l); }
/* the few facts the plugin does not report: key, min, max, whether it is stepped; read from that build's params.json (a flat scan, no JSON library) */
typedef struct { char key[32]; double mn, mx; int stepped, skip; } pinfo_t;
static pinfo_t P[512]; static int NPR;
static void read_params(const char *path) {
    FILE *f = fopen(path, "r"); if (!f) { perror(path); exit(2); }
    static char buf[1 << 20]; size_t n = fread(buf, 1, sizeof buf - 1, f); buf[n] = 0; fclose(f);
    char *s = buf;
    while ((s = strstr(s, "\"key\": \"")) && NPR < 512) {
        pinfo_t *p = &P[NPR++]; s += 8;
        char *q = strchr(s, '"'); snprintf(p->key, sizeof p->key, "%.*s", (int)(q - s), s);
        char *end = strchr(s, '}');
        char *m = strstr(s, "\"min\": "); p->mn = m && m < end ? atof(m + 7) : 0;
        m = strstr(s, "\"max\": "); p->mx = m && m < end ? atof(m + 7) : 1;
        m = strstr(s, "\"display\": "); p->stepped = m && m < end && (!strncmp(m + 12, "int", 3) || !strncmp(m + 12, "options", 7));
        if (!p->stepped && p->mx - p->mn >= 2 && floor(p->mx) == p->mx && floor(p->mn) == p->mn) p->stepped = 1;   /* a whole-number range */
        /* these act when set (load / save a preset, a device setting): their texts are recorded at the start only */
        p->skip = !strcmp(p->key, "preset") || !strcmp(p->key, "user") || !strcmp(p->key, "save") || !strcmp(p->key, "diag") || !strcmp(p->key, "panel");
        s = end;
    }
}
int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: spec_dump <plugin .so> <params.json>\n"); return 2; }
    void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 2; }
    entry = (AEffect * (*)(void *)) dlsym(lib, "VSTPluginMain");
    read_params(argv[2]);
    AEffect *e = open_fx();
    for (int t = 0; t < 40; t++) block(e);
    int np = e->numParams < NPR ? e->numParams : NPR;
    char b[320], nm[256];
    printf("# SILO behaviour spec dump: %d parameters\n", np);
    for (int i = 0; i < np; i++) { text(e, i, b); nm[0] = 0; e->dispatcher(e, 8, i, 0, nm, 0); printf("#init\t%d\t%s\t%s\t%.6f\t%s\n", i, P[i].key, nm, e->getParameter(e, i), b); }
    e->dispatcher(e, 12, 0, 0, NULL, 0); e->dispatcher(e, 1, 0, 0, NULL, 0);
    for (int i = 0; i < np; i++) {
        if (P[i].skip) continue;
        AEffect *f = open_fx();
        for (int t = 0; t < 4; t++) block(f);
        int steps = P[i].stepped ? (int)(P[i].mx - P[i].mn + 0.5) : 100;
        if (steps > 300) steps = 300;
        for (int k = 0; k <= steps; k++) {
            float x = steps ? (float)k / (float)steps : 0.0f;
            f->setParameter(f, i, x); block(f);
            text(f, i, b); nm[0] = 0; f->dispatcher(f, 8, i, 0, nm, 0);
            printf("%d\t%s\t%s\t%.4f\t%s\n", i, P[i].key, nm, x, b);
        }
        f->dispatcher(f, 12, 0, 0, NULL, 0); f->dispatcher(f, 1, 0, 0, NULL, 0);
    }
    return 0;
}
