/* SILO: the screen's pages drawn offline, for a look before any device install. An instance with the test samples
 * plays a held chord for two seconds, then every page is drawn with its panel up, and the lanes alone (panel down).
 *   render_ui-aarch64 <out dir> <wav1> <wav2> <wav3> <wav4>   -> <out dir>/page_NN.ppm, lanes.ppm
 * Built and run by tools/render_ui.sh. Copyright (c) 2026 helmz.stu, MIT License. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include "silo_engine.c"
#include "silo_ui.h"
#include "silo_uist.h"

void screen_view(silo_t *e, silo_view_t *v, int page);
static void ppm(const char *path, const uint32_t *px) {
    FILE *f = fopen(path, "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", UI_W, UI_H);
    for (int i = 0; i < UI_W * UI_H; i++) { uint8_t c[3] = { px[i] >> 16, px[i] >> 8, px[i] }; fwrite(c, 1, 3, f); }
    fclose(f);
}
int main(int argc, char **argv) {
    if (argc < 6) return 2;
    setenv("SILO_NO_SCREEN", "1", 1);
    const mpc_engine_t *en = mpc_engine();
    silo_t *e = en->create(".");
    if (!e) return 1;
    char k[16];
    for (int L = 0; L < 4; L++) { snprintf(k, sizeof k, "sample%d", L + 1); en->set_param(e, k, argv[2 + L]); }
    for (int i = 0; i < 200 && (!e->smp[0] || !e->smp[1] || !e->smp[2] || !e->smp[3]); i++) usleep(20000);
    /* groups 1 and 2 in CLOUD with some spread (their grain area shows), 3 and 4 as INIT PAD (SCAN) */
    en->set_param(e, "gmode1", "0"); en->set_param(e, "gmode2", "0"); en->set_param(e, "sprd1", "0.3"); en->set_param(e, "sprd2", "0.15");
    en->set_param(e, "dens1", "0.6"); en->set_param(e, "pitch2", "12");
    e->ui_param = P_POS2;
    static const uint8_t on[3][3] = { { 0x90, 48, 100 }, { 0x90, 55, 90 }, { 0x90, 60, 90 } };
    for (int i = 0; i < 3; i++) en->midi(e, on[i], 3);
    float buf[MAXBLK * 2];
    for (int b = 0; b < 2 * 44100 / MAXBLK; b++) core_render(e, buf, MAXBLK);
    static uint32_t px[UI_W * UI_H];
    g_canvas_t c = { px, UI_W, UI_H, UI_W };
    static silo_view_t v;
    char path[600];
    for (int p = 0; p < SILO_NPAGES; p++) {
        v.page = p; v.covered = 0; v.panel = 1;
        screen_view(e, &v, p);
        ui_draw(&c, &v);
        snprintf(path, sizeof path, "%s/page_%02d.ppm", argv[1], p);
        ppm(path, px);
    }
    struct timespec t0, t1;   /* the cost of a frame (the overlay draws 15 a second) */
    v.page = 0; v.panel = 1; screen_view(e, &v, 0);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int i = 0; i < 30; i++) ui_draw(&c, &v);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    printf("render_ui: a frame takes %.1f ms (GRAIN page, %d+%d+%d+%d grains shown)\n", ((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / 30,
           v.show_n[0], v.show_n[1], v.show_n[2], v.show_n[3]);
    /* S5: the function pages' states (lists, keyboard, MOTION views, the picker) */
    int pk[5] = {-1, -1, -1, -1, -1};
    for (int p = 0; p < SILO_NPAGES; p++) if (ui_page_kind(p)) pk[ui_page_kind(p)] = p;
    struct silo_uist *u = e->uist;
    #define SHOT(pg_, name) do { float b_[MAXBLK * 2]; for (int i_ = 0; i_ < 4; i_++) core_render(e, b_, MAXBLK); \
        v.page = (pg_); v.panel = 1; screen_view(e, &v, (pg_)); ui_draw(&c, &v); snprintf(path, sizeof path, "%s/%s.ppm", argv[1], name); ppm(path, px); } while (0)
    snprintf(e->samples_dir, sizeof e->samples_dir, "%s", argv[1]);
    u->br_open = 1; browse_open(e, 1); SHOT(pk[UK_SAMPLES], "fn_samples_list"); u->br_open = -1;
    u->pl_open = 1; u->pl_bank = 0; u->pl_seen = -999; en->set_param(e, "preset", "0"); SHOT(pk[UK_PRESETS], "fn_presets_list"); u->pl_open = 0;
    u->kb_open = 1; u->kb_slot = 3; snprintf(u->kb_text, sizeof u->kb_text, "Night Glass"); u->kb_hot = 14; SHOT(pk[UK_PRESETS], "fn_keyboard"); u->kb_open = 0; u->kb_hot = -1;
    en->set_param(e, "msrc1", "1"); en->set_param(e, "mdst1", "1"); en->set_param(e, "mamt1", "0.5");
    en->set_param(e, "msrc2", "3"); en->set_param(e, "mdst2", "41"); en->set_param(e, "mamt2", "-0.3");
    en->set_param(e, "mview", "0"); SHOT(pk[UK_MOTION], "fn_motion_routing");
    u->mo_pick = 3; SHOT(pk[UK_MOTION], "fn_motion_picker"); u->mo_pick = -1;
    en->set_param(e, "mview", "1"); SHOT(pk[UK_MOTION], "fn_motion_lfo");
    en->set_param(e, "mview", "2"); SHOT(pk[UK_MOTION], "fn_motion_env");
    en->set_param(e, "mview", "3"); u->map_cur = 3; SHOT(pk[UK_MOTION], "fn_motion_maps");
    en->set_param(e, "diag", "1"); SHOT(pk[UK_SETTINGS], "fn_settings");
    v.page = 0; v.panel = 0; screen_view(e, &v, 0); ui_draw(&c, &v);
    snprintf(path, sizeof path, "%s/lanes.ppm", argv[1]); ppm(path, px);
    v.panel = 0.5f; screen_view(e, &v, 0); ui_draw(&c, &v);
    snprintf(path, sizeof path, "%s/sliding.ppm", argv[1]); ppm(path, px);
    en->destroy(e);
    printf("render_ui: %d pages\n", SILO_NPAGES);
    return 0;
}
