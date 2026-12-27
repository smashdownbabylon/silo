/* SILO S3: presets. Factory list and names; a factory preset loads without a file touched on the audio thread, its values and samples
 * arrive; a project overtakes a preset still loading; SAVE writes the first free user slot, which loads back the same; an empty slot
 * changes nothing; a sample that is not there keeps the group's own; the host hears of every value a load changed.
 *   test_presets-aarch64 <scratch>     exit 0 = all as expected */
#include <dlfcn.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include "silo_engine.c"

/* file access on the audio thread: every fopen / opendir while in_render counts */
static __thread int in_render;
static int audio_io;
FILE *fopen(const char *p, const char *m) {
    static FILE *(*real)(const char *, const char *);
    if (!real) real = (FILE *(*)(const char *, const char *))dlsym(RTLD_NEXT, "fopen");
    if (in_render) __atomic_add_fetch(&audio_io, 1, __ATOMIC_RELAXED);
    return real(p, m);
}
DIR *opendir(const char *p) {
    static DIR *(*real)(const char *);
    if (!real) real = (DIR *(*)(const char *))dlsym(RTLD_NEXT, "opendir");
    if (in_render) __atomic_add_fetch(&audio_io, 1, __ATOMIC_RELAXED);
    return real(p);
}

static int bad;
static void truth(const char *w, int ok) { printf("%-84s %s\n", w, ok ? "ok" : "FAIL"); bad += !ok; }
static const mpc_engine_t *E;
static float out[128 * 2];
static void play(silo_t *e, int blocks) { in_render = 1; for (int b = 0; b < blocks; b++) mpc_engine_render_float(e, out, 128); in_render = 0; }
static int settle(silo_t *e) {   /* blocks until no preset is loading (the worker and the audio thread both had their turn) */
    char b[8];
    for (int t = 0; t < 400; t++) { play(e, 1); usleep(2000); E->get_param(e, "loading", b, sizeof b); if (b[0] == '0' && t > 2) return 1; }
    return 0;
}
static int wait_path(silo_t *e, int L, const char *want) {
    for (int t = 0; t < 400; t++) { if (e->smp[L] && !strcmp(e->smp_path[L], want)) return 1; usleep(5000); }
    return 0;
}
static float val(silo_t *e, const char *k) { char b[32]; E->get_param(e, k, b, sizeof b); return (float)atof(b); }
static void tone(const char *p) {
    int n = 44100; FILE *f = fopen(p, "wb"); uint32_t u; uint16_t s;
    fwrite("RIFF", 1, 4, f); u = 36 + n * 2; fwrite(&u, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); u = 16; fwrite(&u, 4, 1, f); s = 1; fwrite(&s, 2, 1, f); fwrite(&s, 2, 1, f);
    u = 44100; fwrite(&u, 4, 1, f); u = 88200; fwrite(&u, 4, 1, f); s = 2; fwrite(&s, 2, 1, f); s = 16; fwrite(&s, 2, 1, f); fwrite("data", 1, 4, f); u = n * 2; fwrite(&u, 4, 1, f);
    for (int i = 0; i < n; i++) { int16_t x = (int16_t)(12000 * sin(i * 2 * M_PI * 220 / 44100)); fwrite(&x, 2, 1, f); }
    fclose(f);
}
static void put(const char *path, const char *text) { FILE *f = fopen(path, "w"); fputs(text, f); fclose(f); }

int main(int argc, char **argv) {
    const char *d = argc > 1 ? argv[1] : "/tmp/silo_presets";
    char p[700], q[700];
    snprintf(p, sizeof p, "rm -rf '%s'", d); if (system(p)) return 2;
    mkdir(d, 0777);
    snprintf(p, sizeof p, "%s/Presets", d); mkdir(p, 0777);
    snprintf(p, sizeof p, "%s/Samples", d); mkdir(p, 0777);
    snprintf(p, sizeof p, "%s/Samples/Pads", d); mkdir(p, 0777);
    snprintf(p, sizeof p, "%s/Samples/Pads/a.wav", d); tone(p);
    snprintf(p, sizeof p, "%s/Samples/b.wav", d); tone(p);
    snprintf(p, sizeof p, "%s/Presets/03 Second.silo", d);
    put(p, "#silo 4\nname Second\nsample1 b.wav\nsample2 -\nsample3 -\nsample4 -\npos1 0.700000\nsize1 0.300000\nnmodel 0.000000\ncut 0.400000\npreset 9\n");
    snprintf(p, sizeof p, "%s/Presets/02 First.silo", d);
    put(p, "#silo 4\nname First\nsample1 Pads/a.wav\nsample2 Gone/missing.wav\nsample3 -\nsample4 -\npos1 0.100000\ndens2 0.900000\nvmix 0.500000\n");
    snprintf(p, sizeof p, "%s/Presets/notes.txt", d); put(p, "not a preset\n");

    E = mpc_engine();
    silo_t *e = E->create(NULL);
    snprintf(e->plugin_dir, sizeof e->plugin_dir, "%s", d);
    snprintf(e->samples_dir, sizeof e->samples_dir, "%s/Samples", d);
    snprintf(e->user_dir, sizeof e->user_dir, "%s/User", d);
    factory_scan(e);
    char n1[48], n2[48]; factory_name(e, 1, n1, sizeof n1); factory_name(e, 2, n2, sizeof n2);
    truth("factory list: INIT PAD, then the .silo files in name order, by their names", factory_count(e) == 3 && !strcmp(n1, "First") && !strcmp(n2, "Second"));

    /* a sample in group 2 first: a preset naming a missing one must keep it */
    snprintf(q, sizeof q, "%s/Samples/b.wav", d);
    E->set_param(e, "sample2", q); wait_path(e, 1, q);
    E->set_param(e, "pos2", "0.55");
    audio_io = 0;
    E->set_param(e, "preset", "1");
    int done = settle(e);
    snprintf(p, sizeof p, "%s/Samples/Pads/a.wav", d);
    truth("PRESET 1 (First) loads: the loader settles", done);
    truth("  its values: pos1 0.1, dens2 0.9, vmix 0.5", fabsf(val(e, "pos1") - 0.1f) < 1e-5f && fabsf(val(e, "dens2") - 0.9f) < 1e-5f && fabsf(val(e, "vmix") - 0.5f) < 1e-5f);
    truth("  a sound setting the file leaves out goes to its default (pos2)", fabsf(val(e, "pos2") - param_default(P_POS2)) < 1e-5f);
    truth("  its sample 1 loads (path relative to the library)", wait_path(e, 0, p));
    truth("  sample 2 is not there: group 2 keeps its own, and says so", !strcmp(e->smp_path[1], q) && e->smp_missing[1]);
    truth("  no file opened on the audio thread", audio_io == 0);
    char st[80]; E->get_param(e, "preset_status", st, sizeof st);
    truth("  status F002  First", !strcmp(st, "F002  First"));
    char key[64]; int nk = 0, saw_pos1 = 0;
    while (mpc_engine_changed(e, key, sizeof key) > 0 && nk < 1000) { nk++; saw_pos1 |= !strcmp(key, "pos1"); }
    truth("  the host hears of the changed values (pos1 among them)", nk > 100 && saw_pos1 && mpc_engine_changed(e, key, sizeof key) == 0);

    if (PARAMS[P_PRESET].max >= 2) {   /* a build with one factory preset has PRESET 0..1 */
    E->set_param(e, "preset", "2"); settle(e);
    truth("PRESET 2 (Second): unknown keys skipped, 'preset' in the file ignored", fabsf(val(e, "pos1") - 0.7f) < 1e-5f && fabsf(val(e, "cut") - 0.4f) < 1e-5f && (int)val(e, "preset") == 2);
    }
    E->set_param(e, "preset", "0"); settle(e);
    truth("PRESET 0 = INIT PAD: INIT PAD's values (size1 0.65)", fabsf(val(e, "size1") - 0.65f) < 1e-5f);

    /* a project overtakes a preset still loading */
    static char proj[65536];
    E->set_param(e, "pos3", "0.123"); E->get_param(e, "state", proj, sizeof proj);
    E->set_param(e, "pos3", "0.9");
    E->set_param(e, "preset", "1");   /* asked for ... */
    E->set_param(e, "state", proj);   /* ... and the project arrives before a block */
    settle(e);
    truth("a project loaded while a preset is loading wins (pos3 0.123, pos1 not First's)", fabsf(val(e, "pos3") - 0.123f) < 1e-5f && fabsf(val(e, "pos1") - 0.1f) > 1e-3f);

    /* SAVE, then load it back */
    E->set_param(e, "pos1", "0.333"); E->set_param(e, "dens4", "0.777");
    E->set_param(e, "save", "1"); E->set_param(e, "save", "0");
    snprintf(p, sizeof p, "%s/User/u001.silo", d);
    int saved = 0; for (int t = 0; t < 400 && !saved; t++) { play(e, 1); usleep(2000); saved = e->save_result == 1; }
    truth("SAVE (no user preset in use): written to the first free slot, U001", saved && access(p, F_OK) == 0 && (int)val(e, "user") == 1);
    E->set_param(e, "pos1", "0.9"); E->set_param(e, "dens4", "0.1");
    E->set_param(e, "user", "2"); settle(e);
    E->get_param(e, "preset_status", st, sizeof st);
    truth("USER PRESET 2 (empty): nothing changes, status says EMPTY", fabsf(val(e, "pos1") - 0.9f) < 1e-5f && strstr(st, "EMPTY") != NULL);
    E->set_param(e, "user", "1"); settle(e);
    truth("USER PRESET 1: the saved values come back", fabsf(val(e, "pos1") - 0.333f) < 1e-5f && fabsf(val(e, "dens4") - 0.777f) < 1e-5f);
    E->set_param(e, "pos1", "0.5"); E->set_param(e, "save", "1"); E->set_param(e, "save", "0");
    saved = 0; for (int t = 0; t < 400 && !saved; t++) { play(e, 1); usleep(2000); saved = e->save_result == 1; }
    snprintf(q, sizeof q, "%s/User/u002.silo", d);
    truth("SAVE after loading U001 replaces U001 (no U002)", saved && access(q, F_OK) != 0);
    FILE *f = fopen(p, "r"); char line[200]; int smp_rel = 0;
    while (f && fgets(line, sizeof line, f)) smp_rel |= !strcmp(line, "sample1 Pads/a.wav\n") || !strcmp(line, "sample1 b.wav\n");
    if (f) fclose(f);
    truth("  the file names its samples relative to the library", smp_rel);
    truth("no file opened on the audio thread, all through", audio_io == 0);
    E->destroy(e);

    /* the shipped factory presets (the suite's copy of the package, if it has any): each reads in full */
    if (access("pkg/Presets", F_OK) == 0 && getenv("SILO_NFAC") && atoi(getenv("SILO_NFAC")) > 0) {
        silo_t *g = E->create(NULL);
        snprintf(g->plugin_dir, sizeof g->plugin_dir, "pkg");
        factory_scan(g);
        silo_preset_sync = 1;
        int fewest = NP, worst = 0;
        for (int k = 1; k < factory_count(g); k++) { E->set_param(g, "preset", "0"); char v[8]; snprintf(v, sizeof v, "%d", k); E->set_param(g, "preset", v); if (g->pimg->np < fewest) { fewest = g->pimg->np; worst = k; } }
        silo_preset_sync = 0;
        char w[100], nm[48]; factory_name(g, worst, nm, sizeof nm);
        snprintf(w, sizeof w, "the %d shipped factory presets read (fewest values: %d, %s)", factory_count(g) - 1, fewest, nm);
        truth(w, factory_count(g) - 1 == atoi(getenv("SILO_NFAC")) && fewest >= 150);
        E->destroy(g);
    }
    printf(bad ? "FAIL (%d)\n" : "PASS\n", bad);
    return bad ? 1 : 0;
}
