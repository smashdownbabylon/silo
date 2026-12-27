/* SILO S5: the function pages. The sample list (order, the knob spread over it, a rested-on file loads, up keeps the folder left
 * selected, the drives above a drive's top); MOTION's stand-ins follow the shown view; mod maps save, load and undo; the keyboard
 * names and saves a user preset; the preset list loads what is tapped; every keyboard key is reachable. Taps go through the same
 * path as the touchscreen's (screen_tap).
 *   test_ui-aarch64 <scratch>     exit 0 = all as expected */
#include <unistd.h>
#include <sys/stat.h>
#include "silo_engine.c"
#include "silo_ui.h"
#include "silo_uist.h"
#include "silo_mod.h"

void screen_view(silo_t *e, silo_view_t *v, int page);
void screen_tap(silo_t *e, const silo_view_t *v, int x, int y);

static int bad;
static void truth(const char *w, int ok) { printf("%-84s %s\n", w, ok ? "ok" : "FAIL"); bad += !ok; }
static const mpc_engine_t *E;
static float out[128 * 2];
static void play(silo_t *e, int blocks) { for (int b = 0; b < blocks; b++) mpc_engine_render_float(e, out, 128); }
static void tone(const char *p) {
    int n = 4410; FILE *f = fopen(p, "wb"); uint32_t u; uint16_t s;
    fwrite("RIFF", 1, 4, f); u = 36 + n * 2; fwrite(&u, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); u = 16; fwrite(&u, 4, 1, f); s = 1; fwrite(&s, 2, 1, f); fwrite(&s, 2, 1, f);
    u = 44100; fwrite(&u, 4, 1, f); u = 88200; fwrite(&u, 4, 1, f); s = 2; fwrite(&s, 2, 1, f); s = 16; fwrite(&s, 2, 1, f); fwrite("data", 1, 4, f); u = n * 2; fwrite(&u, 4, 1, f);
    for (int i = 0; i < n; i++) { int16_t x = (int16_t)(9000 * sin(i * 0.05)); fwrite(&x, 2, 1, f); }
    fclose(f);
}
static int wait_path(silo_t *e, int L, const char *want, int ms) {
    for (int t = 0; t < ms / 5; t++) { if (e->smp[L] && !strcmp(e->smp_path[L], want)) return 1; usleep(5000); }
    return 0;
}
static int page_of(int kind) { for (int p = 0; p < SILO_NPAGES; p++) if (ui_page_kind(p) == kind) return p; return -1; }
static silo_view_t V;
static void view(silo_t *e, int page) { memset(&V, 0, sizeof V); V.page = page; V.panel = 1; screen_view(e, &V, page); }
/* a pixel where the view has action a (arg: which one, -1 any) */
static int find(int a, int arg, int *x, int *y) {
    int g;
    for (int py = 2; py < UI_H; py += 3) for (int px = 2; px < UI_W; px += 3) if (ui_hit(&V, px, py, &g) == a && (arg < 0 || g == arg)) { *x = px + 2; *y = py + 2; return 1; }
    return 0;
}
static int tap(silo_t *e, int page, int a, int arg) {   /* the view now, a tap on (a, arg), the values it set applied */
    int x, y;
    view(e, page);
    if (!find(a, arg, &x, &y)) { printf("  (no place for action %d arg %d)\n", a, arg); return 0; }
    screen_tap(e, &V, x, y);
    play(e, 1);
    return 1;
}

int main(int argc, char **argv) {
    const char *d = argc > 1 ? argv[1] : "/tmp/silo_ui";
    char p[900], q[900], b[128];
    snprintf(p, sizeof p, "rm -rf '%s'", d); if (system(p)) return 2;
    mkdir(d, 0777);
    snprintf(p, sizeof p, "%s/Samples", d); mkdir(p, 0777);
    snprintf(p, sizeof p, "%s/Samples/Zeta", d); mkdir(p, 0777);
    snprintf(p, sizeof p, "%s/Samples/Alpha", d); mkdir(p, 0777);
    snprintf(p, sizeof p, "%s/Samples/Alpha/in.wav", d); tone(p);
    snprintf(p, sizeof p, "%s/Samples/b.wav", d); tone(p);
    snprintf(p, sizeof p, "%s/Samples/A.WAV", d); tone(p);
    snprintf(p, sizeof p, "%s/Samples/notes.txt", d); { FILE *f = fopen(p, "w"); fputs("x", f); fclose(f); }
    snprintf(p, sizeof p, "%s/Samples/.hidden.wav", d); tone(p);

    E = mpc_engine();
    silo_t *e = E->create(NULL);
    snprintf(e->plugin_dir, sizeof e->plugin_dir, "%s", d);
    snprintf(e->samples_dir, sizeof e->samples_dir, "%s/Samples", d);
    snprintf(e->user_dir, sizeof e->user_dir, "%s/User", d);
    for (int L = 0; L < 4; L++) E->set_param(e, (char[]){'s','a','m','p','l','e',(char)('1' + L),0}, "");
    play(e, 2); usleep(100000);

    /* ---- the sample list */
    int PS = page_of(UK_SAMPLES), PP = page_of(UK_PRESETS), PM = page_of(UK_MOTION), PT = page_of(UK_SETTINGS);
    truth("the four function pages are there", PS >= 0 && PP >= 0 && PM >= 0 && PT >= 0);
    truth("tap SAMPLE 2's card: group 2's list opens", tap(e, PS, UA_CARD, P_WAV2) && e->uist->br_open == 1);
    view(e, PS);
    truth("  its rows: .., Alpha, Zeta, A.WAV (folders first, by name; no text, no hidden)",
          !strcmp(V.fn.br_row[0], "..") && !strcmp(V.fn.br_row[1], "Alpha") && !strcmp(V.fn.br_row[2], "Zeta") && !strcmp(V.fn.br_row[3], "A.WAV") && V.fn.br_kind[1] == 2 && V.fn.br_kind[3] == 1);
    int n, sel = browse_sel(e, 1, &n);
    truth("  5 entries, the first selected; the knob in its middle (0.1)", n == 5 && sel == 0 && fabsf(e->val[P_WAV2] - 0.1f) < 1e-4f);
    E->set_param(e, "wav2", "0.95");   /* the knob: the last entry, b.wav */
    for (int t = 0; t < 40 && browse_sel(e, 1, &n) != 4; t++) usleep(20000);
    truth("SAMPLE 2 turned to 0.95: b.wav selected", browse_sel(e, 1, &n) == 4);
    E->get_param(e, "wav2_display", b, sizeof b);
    truth("  its display: b.wav", !strcmp(b, "b.wav"));
    snprintf(q, sizeof q, "%s/Samples/b.wav", d);
    usleep(200000);
    truth("  not loaded before it has rested half a second", !e->smp[1]);
    truth("  loaded once it has", wait_path(e, 1, q, 1500));
    E->set_param(e, "wav2", "0.3");   /* Alpha (entry 1) */
    for (int t = 0; t < 40 && browse_sel(e, 1, &n) != 1; t++) usleep(20000);
    truth("tap OPEN on the folder Alpha: its list (.., in.wav)", tap(e, PS, UA_BR_BTN, 1) && (view(e, PS), !strcmp(V.fn.br_row[1], "in.wav")) && strstr(V.fn.br_title, "SILO SAMPLES/Alpha"));
    truth("tap BACK: the library again, Alpha still selected", tap(e, PS, UA_BR_BTN, 0) && browse_sel(e, 1, &n) == 1);
    truth("BACK at the library's top: the drives (SILO SAMPLES first)", tap(e, PS, UA_BR_BTN, 0) && (view(e, PS), !strcmp(V.fn.br_row[0], "SILO SAMPLES")) && strstr(V.fn.br_title, "DRIVES"));
    E->set_param(e, "wav2", "0.0"); play(e, 1);
    tap(e, PS, UA_BR_BTN, 1);   /* OPEN the library */
    tap(e, PS, UA_BR_ROW, 1);   /* Alpha: a tap selects */
    tap(e, PS, UA_BR_ROW, 1);   /* a second tap goes in */
    view(e, PS);
    truth("a row tapped twice: into Alpha", !strcmp(V.fn.br_row[1], "in.wav"));
    tap(e, PS, UA_BR_ROW, 1);   /* in.wav */
    snprintf(q, sizeof q, "%s/Samples/Alpha/in.wav", d);
    truth("LOAD on in.wav: it loads at once and the list closes", tap(e, PS, UA_BR_BTN, 2) && wait_path(e, 1, q, 400) && e->uist->br_open == -1);
    snprintf(p, sizeof p, "%s/browse.txt", d);
    FILE *f = fopen(p, "r"); char line[900] = ""; if (f) { fgets(line, sizeof line, f); fgets(line, sizeof line, f); fclose(f); }
    truth("where group 2 last looked is kept (browse.txt)", strstr(line, "2 ") == line && strstr(line, "/Samples/Alpha"));

    /* ---- MOTION: the stand-ins */
    E->set_param(e, "mview", "1"); play(e, 2);
    E->get_param(e, "mk2_name", b, sizeof b);
    truth("MOTION LFO view: MOTION 2 stands in for LFO 1 SHAPE", !strcmp(b, PARAMS[P_L1SHAPE].name));
    E->set_param(e, "mk2", "0.5");
    truth("  turning it moves LFO 1 SHAPE (to the middle of its range)", fabsf(e->val[P_L1SHAPE] - (PARAMS[P_L1SHAPE].min + PARAMS[P_L1SHAPE].max) * 0.5f) < 1e-4f);
    float sh = e->val[P_L1SHAPE];
    truth("  a tap on its cell steps the shape", tap(e, PM, UA_MO_CELL, 2) && stepped(e->val[P_L1SHAPE], 0, 8) == (stepped(sh, 0, 8) + 1) % 9);
    play(e, 1);
    truth("  and the stand-in follows", fabsf(e->val[P_MK2] - (e->val[P_L1SHAPE] - PARAMS[P_L1SHAPE].min) / (PARAMS[P_L1SHAPE].max - PARAMS[P_L1SHAPE].min)) < 1e-4f);
    truth("tap ROUTING", tap(e, PM, UA_MO_VIEW, 0) && stepped(e->val[P_MVIEW], 0, 3) == 0);
    truth("  slot 3's left half: the source picker", tap(e, PM, UA_MO_CELL, 4) && e->uist->mo_pick == 4);
    int li = -1; for (int i = 0; i < UI_PICK_N; i++) if (MOD_SRC_GRID[i] == 2) li = i;
    truth("  LFO 2 picked: slot 3's source", tap(e, PM, UA_MO_PICK, li) && stepped(e->val[P_MSRC3], 0, 10) == 2 && e->uist->mo_pick == -1);
    E->set_param(e, "mdst3", "6"); E->set_param(e, "mamt3", "0.4"); play(e, 1);

    /* ---- mod maps */
    truth("MAPS: SAVE, then user slot 1: saved", tap(e, PM, UA_MO_VIEW, 3) && tap(e, PM, UA_MO_TOG, 2) && tap(e, PM, UA_MO_CELL, 0));
    snprintf(p, sizeof p, "%s/User/Maps/m001.silomap", d);
    truth("  the file is there", access(p, R_OK) == 0);
    truth("FACTORY, then F1 (INIT): every routing cleared", tap(e, PM, UA_MO_TOG, 0) && tap(e, PM, UA_MO_CELL, 0) && (play(e, 1), stepped(e->val[P_MSRC3], 0, 10) == 0));
    truth("UNDO: slot 3 back (LFO 2, amount 0.4)", tap(e, PM, UA_MO_TOG, 3) && (play(e, 1), stepped(e->val[P_MSRC3], 0, 10) == 2 && fabsf(e->val[P_MAMT3] - 0.4f) < 1e-5f));
    tap(e, PM, UA_MO_TOG, 0); tap(e, PM, UA_MO_CELL, 0); play(e, 1);
    truth("USER, then U01: loads the saved map", tap(e, PM, UA_MO_TOG, 1) && tap(e, PM, UA_MO_CELL, 0) && (play(e, 1), stepped(e->val[P_MSRC3], 0, 10) == 2 && stepped(e->val[P_MDST3], 0, 59) == 6));
    view(e, PM);
    truth("  its cell lit, '1 ROUTING'", V.fn.mo_lit[0] == 2 && !strcmp(V.fn.mo_val[0], "1 ROUTING"));
    E->set_param(e, "mview", "0"); play(e, 1);

    /* ---- the keyboard and the preset list */
    truth("PRESETS: SAVE opens the keyboard", tap(e, PP, UA_SAVE, -1) && e->uist->kb_open);
    view(e, PP);
    truth("  on the first free slot, U001", e->uist->kb_slot == 1 && strstr(V.fn.kb_info, "U001"));
    int cx, cy, cw, ch, cc, kdel = -1, kshift = -1, ksave = -1, kq = -1, kspace = -1, nk = 0, cover = 1;
    for (int k = 0; ui_kb_key(k, &cx, &cy, &cw, &ch, &cc); k++) {
        nk++;
        int g; cover &= ui_hit(&V, cx + cw / 2, cy + ch / 2, &g) == UA_KB && g == k;
        if (cc == UI_KB_DEL) kdel = k; if (cc == UI_KB_SHIFT) kshift = k; if (cc == UI_KB_SAVE) ksave = k; if (cc == 'Q') kq = k; if (cc == UI_KB_SPACE) kspace = k;
    }
    truth("  45 keys, each reached at its middle", nk == 45 && cover);
    for (int i = 0; i < 30; i++) tap(e, PP, UA_KB, kdel);
    tap(e, PP, UA_KB, kq); tap(e, PP, UA_KB, kspace); tap(e, PP, UA_KB, kshift); tap(e, PP, UA_KB, kq);
    truth("  typed: 'Q q' (SHIFT: lower case)", !strcmp(e->uist->kb_text, "Q q"));
    tap(e, PP, UA_KB, ksave);
    for (int t = 0; t < 100 && e->save_result == 0; t++) usleep(10000);
    play(e, 1);
    snprintf(p, sizeof p, "%s/User/u001.silo", d);
    truth("  SAVE: U001 written, named 'Q q', the keyboard closed", access(p, R_OK) == 0 && e->save_result == 1 && !e->uist->kb_open && strstr(e->preset_status, "Q q"));
    truth("tap USER PRESET's card: the user list", tap(e, PP, UA_CARD, P_USER) && e->uist->pl_open && e->uist->pl_bank == 1);
    view(e, PP);
    truth("  U001  Q q first, U002 (empty) next", !strcmp(V.fn.pl_row[0], "U001  Q q") && !strcmp(V.fn.pl_row[1], "U002  (empty)") && V.fn.pl_empty[1]);
    truth("FACTORY: the factory list, INIT PAD first", tap(e, PP, UA_PL_BTN, 0) && (view(e, PP), !strncmp(V.fn.pl_row[0], "F001  INIT PAD", 14)));
    truth("DONE closes it", tap(e, PP, UA_PL_BTN, 4) && !e->uist->pl_open);

    /* ---- SETTINGS */
    float pm = e->val[P_PANEL];
    truth("SETTINGS: a tap on BOTTOM PANEL steps it", tap(e, PT, UA_SET, P_PANEL) && stepped(e->val[P_PANEL], 0, 2) == (stepped(pm, 0, 2) + 1) % 3);
    truth("  a tap on DIAGNOSTIC LOG turns it on", tap(e, PT, UA_SET, P_DIAG) && e->val[P_DIAG] >= 0.5f);

    E->destroy(e);
    printf("%s\n", bad ? "FAILURES" : "all ok");
    return bad ? 1 : 0;
}
