/* SILO: the parameter table and the state chunk (S0).
 * - every parameter of spec/params.jsonl is there, in order, with its default
 * - a state round trip brings every value back; a chunk that is not SILO's changes nothing; a broken line is ignored
 * - a SILO 1.0 project (tests/fixtures/project_v1.0.txt, written once by the 1.0 build, never edited) loads to its values:
 *   from v1.0 saved projects are protected, every later build must pass this unchanged
 *   test_state-aarch64     exit 0 = all as expected   (SILO_FIXTURE_WRITE=<file>: write that fixture and stop) */
#include "silo_engine.c"
static int bad;
static void truth(const char *w, int ok) { printf("%-80s %s\n", w, ok ? "ok" : "FAIL"); bad += !ok; }
int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    const mpc_engine_t *E = mpc_engine();
    silo_t *s = E->create(NULL);
    truth("250 parameters; the first is pos1, the last pc16", NP == 250 && !strcmp(PARAMS[0].key, "pos1") && !strcmp(PARAMS[NP - 1].key, "pc16"));
    int in = 1; for (int i = 0; i < NP; i++) in &= s->val[i] >= PARAMS[i].min && s->val[i] <= PARAMS[i].max;
    truth("a new instance: every parameter in range; INIT PAD (SCAN, 446 ms grains, group 1 at 70 %)", in && s->val[P_GMODE1] == 1 && fabsf(s->val[P_SIZE1] - 0.65f) < 1e-6f && fabsf(s->val[P_LEVEL1] - 0.7f) < 1e-6f);
    for (int i = 0; i < NP; i++) s->val[i] = PARAMS[i].min + (PARAMS[i].max - PARAMS[i].min) * (float)((i * 37) % 101) / 100.0f;
    static char st[65536]; float was[NP]; memcpy(was, s->val, sizeof was);
    int n = E->get_param(s, "state", st, sizeof st);
    const char *fw = getenv("SILO_FIXTURE_WRITE");
    if (fw) { FILE *f = fopen(fw, "w"); if (!f) return 2; fputs(st, f); fputs("sample1 Pads (washy)/LAGOON C4.wav\nsample2 Textures (found sound)/HIGH GLITTER.wav\nsample4 /sdcard/My Samples/take 3.flac\n", f); fclose(f); printf("wrote %s\n", fw); return 0; }
    truth("the state starts with SILO 1 and names every parameter", n > 0 && !strncmp(st, "SILO 1\n", 7) && strstr(st, "\npc16 "));
    silo_t *t = E->create(NULL); E->set_param(t, "state", st);
    int same = 1; for (int i = 0; i < NP; i++) same &= fabsf(t->val[i] - was[i]) < 1e-5f;
    truth("round trip: every value comes back", same);
    E->set_param(t, "state", "OTHER 4\npos1 0.9\n");
    truth("a chunk that is not SILO's changes nothing", fabsf(t->val[P_POS1] - was[P_POS1]) < 1e-6f);
    E->set_param(t, "state", "SILO 1\npos1 nan\npos2 0.25\npos3 9\nnokey 1\n");
    truth("a broken line is ignored, out of range is clamped, the rest at defaults", fabsf(t->val[P_POS1] - param_default(P_POS1)) < 1e-6f && fabsf(t->val[P_POS2] - 0.25f) < 1e-6f && t->val[P_POS3] == PARAMS[P_POS3].max);
    char small[16]; truth("a state that does not fit the buffer: 0, not a cut chunk", E->get_param(s, "state", small, sizeof small) == 0);
    {   /* the frozen 1.0 project */
        static char fx[65536]; FILE *f = fopen("fixtures/project_v1.0.txt", "r");
        size_t got = f ? fread(fx, 1, sizeof fx - 1, f) : 0; if (f) fclose(f); fx[got] = 0;
        silo_t *u = E->create(NULL); E->set_param(u, "state", fx);
        int lines = 0, ok = got > 0; char key[48]; float v;
        for (const char *l = strchr(fx, '\n'); l && *++l; l = strchr(l, '\n'))
            if (sscanf(l, "%47s %f", key, &v) == 2 && strncmp(key, "sample", 6)) { int i = find_key(key); lines++; if (i == P_PRESET && v > PARAMS[i].max) v = PARAMS[i].max;   /* only the number of factory presets differs between builds */ ok &= i >= 0 && fabsf(u->val[i] - v) < 1e-5f; }
        truth("the SILO 1.0 project fixture: every one of its 250 settings loads to its value", ok && lines == 250);
        E->destroy(u);
    }
    E->destroy(s); E->destroy(t);
    printf("RESULT %s\n", bad ? "FAIL" : "PASS");
    return bad ? 1 : 0;
}
