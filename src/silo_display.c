/* SILO: the text MPC shows for a parameter, by its display kind (build/silo_display.h, from spec/params.jsonl).
 * Copyright (c) 2026 helmz.stu, MIT License. The texts match the spec measured from v0.15.4 (spec/v0.15.4_display.tsv). */
#include <math.h>
#include <stdio.h>
#include "silo.h"
#include "silo_display.h"

static int time_text(char *b, int n, float sec) {   /* under a second in whole ms, else seconds with one decimal */
    float ms = sec * 1000.0f;
    if (ms < 999.5f) return snprintf(b, (size_t)n, "%.0fms", ms);
    return snprintf(b, (size_t)n, "%.1fs", sec);
}
/* v: the plain value. Returns the length, 0 = no text of our own (the wrapper then shows the number) */
int display_text(const silo_t *e, int i, float v, char *b, int n) {
    if (i < 0 || i >= NP || n <= 0) return 0;
    if (i == P_PRESET) { char nm[48]; int k = (int)lrintf(v); factory_name(e, k, nm, sizeof nm); return snprintf(b, (size_t)n, "F%03d %s", k + 1, nm); }
    if (i >= P_WAV1 && i <= P_WAV4) return browse_label((silo_t *)e, i - P_WAV1, b, n);   /* the selected entry */
    if (i >= P_MK1 && i <= P_MK8) { int t = mk_target(e, i - P_MK1); return t < 0 ? snprintf(b, (size_t)n, "-") : display_text(e, t, e->val[t], b, n); }
    if (i == P_USER) return snprintf(b, (size_t)n, "U%03d", (int)lrintf(v));   /* the slot itself (1..999) */
    if (DISP[i].nlab) {
        int k = (int)floorf(v - PARAMS[i].min + 0.5f);
        if (k < 0) k = 0;
        if (k >= DISP[i].nlab) k = DISP[i].nlab - 1;
        return snprintf(b, (size_t)n, "%s", DISP[i].lab[k]);
    }
    switch (DISP[i].fmt) {
    case F_PCT: return snprintf(b, (size_t)n, "%.0f%%", v * 100.0f);
    case F_SIZE: return time_text(b, n, 0.005f * powf(1000.0f, v));
    case F_ENV_TIME: return time_text(b, n, 0.001f * powf(4000.0f, v));
    case F_REL_TIME: return time_text(b, n, 0.005f * powf(1200.0f, v));
    case F_DENS: { float g = 0.1f * powf(10000.0f, v); return snprintf(b, (size_t)n, g < 9.95f ? "%.1f/s" : "%.0f/s", g); }
    case F_ST_SIGNED: return snprintf(b, (size_t)n, "%+.0fst", v);
    case F_ST: return snprintf(b, (size_t)n, "%.0fst", v);
    case F_PAN: {
        int p = (int)lrintf((v - 0.5f) * 200.0f);
        if (p == 0) return snprintf(b, (size_t)n, "C");
        return snprintf(b, (size_t)n, "%c%d", p < 0 ? 'L' : 'R', p < 0 ? -p : p);
    }
    case F_SCAN_SPEED: {
        float s = fabsf(v) < 0.04f ? 0.0f : fabsf(v - 1.0f) < 0.04f ? 1.0f : fabsf(v + 1.0f) < 0.04f ? -1.0f : v;
        return s == 0.0f ? snprintf(b, (size_t)n, "FREEZE") : snprintf(b, (size_t)n, "%+.2fx", s);
    }
    case F_CURVE: {
        int c = (int)lrintf(v * 100.0f);
        if (c == 0) return snprintf(b, (size_t)n, "LIN");
        return snprintf(b, (size_t)n, "%s %d", c < 0 ? "LOG" : "EXP", c < 0 ? -c : c);
    }
    case F_GXF: case F_SXF: {
        if (v < 0.001f) return snprintf(b, (size_t)n, "OFF");
        float ms = DISP[i].fmt == F_GXF ? 0.5f * powf(40.0f, v) : powf(1000.0f, v);
        return snprintf(b, (size_t)n, ms < 9.95f ? "%.1f ms" : "%.0f ms", ms);
    }
    case F_MUTE: return snprintf(b, (size_t)n, v >= 0.5f ? "MUTED" : "PLAYING");
    case F_SPCT: return snprintf(b, (size_t)n, "%+.0f%%", v * 100.0f);   /* a routing's amount */
    case F_DEG: return snprintf(b, (size_t)n, "%.0f deg", v * 90.0f);     /* LAYER OFFSET: up to a quarter cycle per layer */
    case F_LFO_RATE: {   /* FREE: Hz; TEMPO and LOCK: a note value (SYNC_BEATS) */
        static const char *const SYNC_NAME[17] = {"8 BARS", "4 BARS", "2 BARS", "1 BAR", "1/2 D", "1/2", "1/2 T", "1/4 D", "1/4", "1/4 T", "1/8 D", "1/8", "1/8 T", "1/16 D", "1/16", "1/16 T", "1/32"};
        if (e && e->val[i == P_L2RATE ? P_L2SYNC : P_L1SYNC] >= 0.5f) return snprintf(b, (size_t)n, "%s", SYNC_NAME[stepped(v * 16.0f, 0, 16)]);
        float hz = lfo_free_hz(v);
        return snprintf(b, (size_t)n, hz < 0.995f ? "%.2f Hz" : "%.1f Hz", hz);
    }
    default: return 0;
    }
}
