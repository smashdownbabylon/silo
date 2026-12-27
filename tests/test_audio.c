/* SILO S1: the core makes sound. A sample loads on the worker (the audio thread never waits for it), a note plays grains in each mode,
 * release ends the voice, a project round trip keeps the sample.
 *   test_audio-aarch64 <scratch>     exit 0 = all as expected */
#include <unistd.h>
#include <sys/stat.h>
#include "silo_engine.c"
static int bad;
static void truth(const char *w, int ok) { printf("%-84s %s\n", w, ok ? "ok" : "FAIL"); bad += !ok; }
static const mpc_engine_t *E;
static float out[128 * 2];
static double play(silo_t *e, int blocks) { double s = 0; for (int b = 0; b < blocks; b++) { E->render ? mpc_engine_render_float(e, out, 128) : (void)0; for (int i = 0; i < 256; i++) s += out[i] * out[i]; } return 10 * log10(s / (blocks * 256.0) + 1e-20); }
static void note(silo_t *e, int on, int k) { uint8_t m[3] = {(uint8_t)(on ? 0x90 : 0x80), (uint8_t)k, (uint8_t)(on ? 100 : 0)}; E->midi(e, m, 3); }
static void tone(const char *p) {
    int n = 44100 * 2; FILE *f = fopen(p, "wb"); uint32_t u; uint16_t s;
    fwrite("RIFF", 1, 4, f); u = 36 + n * 2; fwrite(&u, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); u = 16; fwrite(&u, 4, 1, f); s = 1; fwrite(&s, 2, 1, f); fwrite(&s, 2, 1, f);
    u = 44100; fwrite(&u, 4, 1, f); u = 88200; fwrite(&u, 4, 1, f); s = 2; fwrite(&s, 2, 1, f); s = 16; fwrite(&s, 2, 1, f); fwrite("data", 1, 4, f); u = n * 2; fwrite(&u, 4, 1, f);
    for (int i = 0; i < n; i++) { int16_t x = (int16_t)(12000 * sin(i * 2 * M_PI * 220 / 44100)); fwrite(&x, 2, 1, f); }
    fclose(f);
}
static int wait_sample(silo_t *e, int L) { for (int t = 0; t < 200; t++) { if (__atomic_load_n(&e->smp[L], __ATOMIC_ACQUIRE)) return 1; usleep(5000); } return 0; }
int main(int argc, char **argv) {
    const char *d = argc > 1 ? argv[1] : "/tmp/silo_audio"; char p[600];
    mkdir(d, 0777); snprintf(p, sizeof p, "%s/tone.wav", d); tone(p);
    E = mpc_engine();
    silo_t *e = E->create(NULL);
    truth("a new instance has no sample and is silent", !e->smp[0] && (note(e, 1, 60), play(e, 50)) < -150);
    note(e, 0, 60); play(e, 600);
    E->set_param(e, "sample1", p);
    truth("the sample loads on the worker", wait_sample(e, 0) && e->smp[0]->n == 88200);
    E->set_param(e, "level2", "0"); E->set_param(e, "level3", "0"); E->set_param(e, "level4", "0");
    for (int m = 0; m < 3; m++) {
        char v[4]; snprintf(v, sizeof v, "%d", m); E->set_param(e, "gmode1", v);
        note(e, 1, 60); double lv = play(e, 700);
        char w[80]; snprintf(w, sizeof w, "GRAIN MODE %s: a held note sounds (%.1f dBFS)", m == 0 ? "CLOUD" : m == 1 ? "SCAN" : "PULSE", lv);
        truth(w, lv > -40 && lv < -3);
        note(e, 0, 60); play(e, 2200);   /* INIT PAD's 3 s release */
        truth("  ... released: the voice ends and the output goes quiet", !e->v[0].on && play(e, 100) < -90);
    }
    static char st[65536]; E->get_param(e, "state", st, sizeof st);
    silo_t *f = E->create(NULL); E->set_param(f, "state", st);
    truth("a project brings back its sample", wait_sample(f, 0) && !strcmp(f->smp_path[0], p));
    E->destroy(e); E->destroy(f);
    printf("RESULT %s\n", bad ? "FAIL" : "PASS");
    return bad ? 1 : 0;
}
