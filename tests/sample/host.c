/* SILO's page on the MPC Sample, driven the way Melodee does: a small VST2 host loads the built plugin, plays notes,
 * turns the pots, wheel and buttons, checks what comes back and writes the pictures (PPM).
 *   host <plugin library> <out_dir> [bench]        (tests/sample/run.sh)
 * Copyright (c) 2026 helmz.stu, MIT License. */
#define VSTPluginMain unused_main   /* the wrapper's VST2 types */
#include "wrapper/vst2_wrap.c"
#undef VSTPluginMain
#include "sample_screen.h"
#include <dlfcn.h>
#include <unistd.h>
const mpc_engine_t *mpc_engine(void) { return NULL; }
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static VstTimeInfo ti; static int has_screen; static _Atomic int asked, ask_run;
static intptr_t host(AEffect *e, int32_t op, int32_t i, intptr_t v, void *p, float o) {
    (void)e; (void)o;
    if (op == audioMasterGetTime) return (intptr_t)&ti;
    if (op == 37) return has_screen && !strcmp(p, SAMPLE_SCREEN_VST2_CANDO);
    if (op == 35 && i == SAMPLE_SCREEN_VST2) { asked++; if (v & SAMPLE_SCREEN_RUN) ask_run++; return 1; }
    return 0;
}
static AEffect *E; static const sample_screen_t *S; static uint32_t px[320 * 240]; static sample_screen_frame_t F;
static const char *out; static double worst, sum; static int draws; static float peak;
static void blocks(int n) {
    static float l[128], r[128]; float *o[2] = { l, r };
    for (int i = 0; i < n; i++) { E->processReplacing(E, NULL, o, 128); for (int j = 0; j < 128; j++) if (fabsf(l[j]) > peak) peak = fabsf(l[j]); }
}
static int draw(const char *name) {
    struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a); int r = S->draw(E, &F); clock_gettime(CLOCK_MONOTONIC, &b);
    double ms = (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6; sum += ms; draws++; if (ms > worst) worst = ms;
    F.redraw_all = 0;
    if (name) {
        char p[1024]; snprintf(p, sizeof p, "%s/%s.ppm", out, name); FILE *f = fopen(p, "wb"); fprintf(f, "P6\n%u %u\n255\n", F.width, F.height);
        for (uint32_t y = 0; y < F.height; y++) for (uint32_t x = 0; x < F.width; x++) { uint32_t c = px[y * F.stride + x]; fputc(c >> 16 & 255, f); fputc(c >> 8 & 255, f); fputc(c & 255, f); }
        fclose(f);
    }
    return r;
}
static void in(uint32_t k, int v, int shift) { sample_screen_input_t i = { k, v, shift }; S->input(E, &i); }
#define WHEEL SAMPLE_SCREEN_WHEEL
#define PUSH SAMPLE_SCREEN_PUSH
#define STEP SAMPLE_SCREEN_STEP
static int idx(const char *k) { for (int i = 0; i < NPARAMS; i++) if (!strcmp(PARAMS[i].key, k)) return i; printf("no key %s\n", k); return 0; }
static int pots(const char *a, const char *b, const char *c) {
    uint32_t id[3]; S->controls(E, id); const char *k[3] = { a, b, c };
    for (int i = 0; i < 3; i++) if (id[i] != (k[i] ? (uint32_t)idx(k[i]) : SAMPLE_SCREEN_NO_CONTROL)) return 0;
    return 1;
}
static void note(int n, int vel) { VstMidiEvent m; memset(&m, 0, sizeof m); m.type = 1; m.byteSize = sizeof m; m.midiData[0] = vel ? 0x90 : 0x80; m.midiData[1] = n; m.midiData[2] = vel;
    VstEvents ev; memset(&ev, 0, sizeof ev); ev.numEvents = 1; ev.events[0] = (VstEvent *)&m; E->dispatcher(E, effProcessEvents, 0, 0, &ev, 0); }
static void state(char *b, int n) { char *c = NULL; E->dispatcher(E, effGetChunk, 1, 0, (void *)&c, 0); snprintf(b, n, "%s", c ? c : ""); }
static int has(const char *t) { static char st[40000]; state(st, sizeof st); return strstr(st, t) != NULL; }
static void wait_ms(int ms) { for (int i = 0; i < ms / 10; i++) { blocks(3); usleep(10000); } }   /* the worker reads files meanwhile */

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    out = argv[2];
    void *lib = dlopen(argv[1], RTLD_NOW); if (!lib) { printf("%s\n", dlerror()); return 2; }
    AEffect *(*entry)(audioMasterCallback) = (AEffect * (*)(audioMasterCallback))dlsym(lib, "VSTPluginMain");
    ti.tempo = 120; ti.sampleRate = 44100; ti.timeSigNumerator = ti.timeSigDenominator = 4; ti.flags = kVstTempoValid | kVstPpqPosValid;
    if (argc < 4) {   /* a host without screens: the wrapper alone, nothing asked */
        E = entry(host); blocks(50); CHECK(E->dispatcher(E, effCanDo, 0, 0, SAMPLE_SCREEN_VST2_CANDO, 0) != 1, "a screen offered to a host without any");
        CHECK(!asked, "asked"); E->dispatcher(E, effClose, 0, 0, NULL, 0);
    }
    has_screen = 1; E = entry(host); if (!E) return 2;
    CHECK(E->dispatcher(E, effCanDo, 0, 0, SAMPLE_SCREEN_VST2_CANDO, 0) == 1, "canDo");
    S = (const sample_screen_t *)E->dispatcher(E, 50, SAMPLE_SCREEN_VST2, 0, NULL, 0); if (!S) return 2;
    F = (sample_screen_frame_t){ px, 320, 218, 320, SAMPLE_SCREEN_PAGE, 1, 0x3fa9f5, 0, 0, 0, { 0 }, 1, { -1, -1, -1 } };
    wait_ms(600); CHECK(draw("00_init") == 1, "first draw"); wait_ms(50); draw(NULL); CHECK(draw(NULL) == 0, "nothing changed, yet drawn");
    CHECK(has("Default/"), "INIT PAD's samples loaded"); CHECK(pots("vol", "width", "bend"), "it opens on MAIN");
    in(WHEEL, 26, 0); CHECK(pots("e2r", NULL, NULL), "the wheel: all that works on everything first"); in(WHEEL, 1, 0); CHECK(pots("pos1", "size1", "dens1"), "then G1 GRAIN");
    in(WHEEL, -27, 0); CHECK(pots("vol", "width", "bend"), "back to MAIN"); in(WHEEL, -5, 0); in(STEP, -1, 0); CHECK(pots("vol", "width", "bend"), "it stays at the start");
    in(WHEEL, 2, 0); in(STEP, -1, 0); CHECK(pots("vol", "width", "bend"), "- goes to the first section's start");
    in(WHEEL, 1000, 0); CHECK(pots(NULL, NULL, NULL), "the end: PRESETS"); in(WHEEL, 1, 0); in(STEP, 1, 0); CHECK(pots(NULL, NULL, NULL), "it stays at the end");
    in(WHEEL, -1, 0); CHECK(pots("galen4", NULL, NULL), "one back from the end: G4's last"); in(WHEEL, -1000, 0); CHECK(pots("vol", "width", "bend"), "the start again");
    for (int i = 0; i < 9; i++) in(STEP, 1, 0); CHECK(pots("pos1", "size1", "dens1"), "nine sections on: G1");
    note(60, 100); note(64, 100); note(67, 100); blocks(700); peak = 0; blocks(300); CHECK(peak > 0.001f, "it sounds: %g", peak);
    CHECK(draw("01_playing") == 1, "playing");
    draw(NULL); asked = 0; blocks(690); CHECK(asked > 40 && asked < 60, "2 s of playing asks for %d draws", asked);
    if (argc > 3) {
        for (int n = 40; n < 56; n++) note(n, 100);
        sum = worst = 0; draws = 0;
        for (int i = 0; i < 600; i++) { blocks(6); if (i % 40 == 39) in(STEP, 1, 0); draw(NULL); }
        printf("draw: %.3f ms mean, %.3f ms worst of %d\n", sum / draws, worst, draws); return 0;
    }
    /* the pots are absolute while the page is in view */
    for (int v = 127; v >= 0; v--) { E->setParameter(E, idx("pos1"), v / 127.0f); CHECK(fabsf(E->getParameter(E, idx("pos1")) - v / 127.0f) < 0.002f, "pos1 at pot %d: %g", v, E->getParameter(E, idx("pos1"))); }
    E->setParameter(E, idx("pos1"), 0.4f); E->setParameter(E, idx("dens1"), 0.5f); draw(NULL);
    in(WHEEL, 3, 1); blocks(2); CHECK(fabsf(E->getParameter(E, idx("dens1")) - 0.53f) < 0.002f, "SHIFT + wheel steps the last turned: %g", E->getParameter(E, idx("dens1")));
    in(WHEEL, 1, 0); CHECK(pots("pitch1", "level1", "pan1"), "G1 SOUND"); draw("02_sound");
    in(WHEEL, 1, 1); blocks(2); CHECK(fabsf(E->getParameter(E, idx("pitch1")) - 65 / 128.0f) < 0.002f, "pitch steps a semitone: %g", E->getParameter(E, idx("pitch1")));
    in(WHEEL, 1, 0); CHECK(pots("gmode1", "sspd1", "sprd1"), "G1 MOVE"); F.pots[1] = 100; F.pots_live[1] = 0; draw("03_move"); F.pots[1] = -1;
    in(WHEEL, 6, 0); CHECK(pots("gemode1", "gsel1", "gmorph1"), "G1 SHAPE"); draw("04_shape"); in(WHEEL, -8, 0); CHECK(pots("pos1", "size1", "dens1"), "back");
    in(STEP, 1, 0); in(STEP, 1, 0); CHECK(pots("pos3", "size3", "dens3"), "G3"); blocks(2); draw("05_g3");
    for (int i = 0; i < 11; i++) in(STEP, -1, 0); CHECK(pots("vol", "width", "bend"), "MAIN"); blocks(2); draw("06_main");
    in(STEP, 1, 0); CHECK(pots("cut", "res", "drive"), "FILTER"); draw("07_filter"); in(STEP, 1, 0); in(STEP, 1, 0); draw("08_reverb");
    in(STEP, 1, 0); CHECK(pots("msrc1", "mdst1", "mamt1"), "ROUTE 1");
    E->setParameter(E, idx("msrc1"), 1.0f / PARAMS[idx("msrc1")].max); E->setParameter(E, idx("mdst1"), 3.0f / PARAMS[idx("mdst1")].max); E->setParameter(E, idx("mamt1"), 0.8f); blocks(2); draw("09_route");
    in(STEP, 1, 0); CHECK(pots("l1rate", "l1shape", "l1off"), "LFO 1"); draw("10_lfo"); in(STEP, 1, 0); in(STEP, 1, 0); draw("11_env"); in(STEP, 1, 0);
    /* every trio, start to end: each pot a parameter, none twice */
    in(WHEEL, -1000, 0);
    { int seen[NPARAMS] = { 0 }, n = 0; uint32_t was[3] = { 0 };
      for (int t = 0; t < 200; t++) { uint32_t id[3]; S->controls(E, id); if (t && !memcmp(id, was, sizeof id)) break; memcpy(was, id, sizeof id); n++;
        for (int k = 0; k < 3; k++) if (id[k] != SAMPLE_SCREEN_NO_CONTROL) { CHECK(id[k] < NPARAMS && !seen[id[k]], "%s twice", PARAMS[id[k]].key); seen[id[k]] = 1; } draw(NULL); in(WHEEL, 1, 0); }
      int miss = 0; for (int i = 0; i < NPARAMS; i++) if (!seen[i] && strncmp(PARAMS[i].key, "mk", 2) && strncmp(PARAMS[i].key, "pc", 2)) { printf("%s%s", miss++ ? " " : "not on a pot: ", PARAMS[i].key); }
      printf("\n%d groups of three\n", n); CHECK(n == 80, "%d groups of three", n); }
    in(WHEEL, -1000, 0);
    /* samples: push in a group opens its list; a file loads on push and the list stays */
    for (int i = 0; i < 100 && !pots("pos1", "size1", "dens1"); i++) in(WHEEL, 1, 0);
    in(PUSH, 1, 0); CHECK(pots(NULL, NULL, NULL), "pots idle over the list"); draw("12_samples");
    in(WHEEL, 2, 0); ask_run = 0; in(PUSH, 1, 0); wait_ms(400); CHECK(ask_run > 1, "the loaded sample asks for a block"); CHECK(has("sample1 ") && has("/Default/3 "), "the third file loaded"); draw("13_sample_loaded");
    in(STEP, -1, 0); draw("14_folder_up"); in(STEP, 1, 0); CHECK(pots("pos1", "size1", "dens1"), "+ closes");
    /* presets */
    for (int i = 0; i < 4; i++) in(STEP, 1, 0); CHECK(pots(NULL, NULL, NULL), "PRESETS has no pots"); draw("15_presets_group"); in(PUSH, 1, 0); draw("16_presets");
    if (getenv("SILO_NFAC") && atoi(getenv("SILO_NFAC")) >= 12) { in(WHEEL, 12, 0); in(PUSH, 1, 0); wait_ms(900); draw("17_loaded"); CHECK(has("preset 12."), "factory preset 13 loaded"); }
    E->setParameter(E, idx("cut"), 0.33f); blocks(4);
    in(STEP, -1, 0); draw("18_save"); in(STEP, 1, 0); in(STEP, -1, 0); in(PUSH, 1, 0); wait_ms(300); draw("19_saved"); CHECK(has("user 1."), "saved in user slot 1");
    in(PUSH, 1, 0); wait_ms(500); CHECK(fabsf(E->getParameter(E, idx("cut")) - 0.33f) < 0.02f, "the user preset holds the sound: %g", E->getParameter(E, idx("cut")));
    in(STEP, -1, 0); draw("20_save_over"); in(STEP, 1, 0); in(WHEEL, -1000, 0); in(PUSH, 1, 0); wait_ms(300); CHECK(has("preset 0."), "INIT PAD again");
    in(STEP, 1, 0); draw("21_page");
    /* the smallest page a host may give, and a strip */
    F.width = 240; F.height = 160; F.redraw_all = 1; draw("22_small"); in(PUSH, 1, 0); draw(NULL); in(STEP, 1, 0); in(STEP, 1, 0); draw(NULL);
    F.height = 96; F.area = SAMPLE_SCREEN_STRIP; F.redraw_all = 1; draw("23_strip");
    E->dispatcher(E, effClose, 0, 0, NULL, 0);
    printf("%d checks, %d failed; draw %.2f ms mean, %.2f worst\n", checks, fails, sum / draws, worst);
    return fails != 0;
}
