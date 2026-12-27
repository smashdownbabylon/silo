/* SILO: grain envelope tables. Copyright (c) 2026 helmz.stu, MIT License. Behaviour: spec/ENGINE.md "One grain".
 * The SHAPE bank (sh_* and shape_at) comes from SILO v0.15. */
#include <math.h>
#include <pthread.h>
#include "silo.h"

float g_shape[NSHAPE][WIN_N + 1];
/* Chris Wellons' "lowbias32" integer hash (public domain), as a 0..1 float: the SHAPE bank's RANDOM shapes draw from it */
static float hash01(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return (float)(x & 0xffffff) / 16777215.0f; }
static float sh_pluck(float t, float a, float k) { return t < a ? t / a : expf(-k * (t - a) / (1.0f - a)); }
static float sh_hann(float t) { return 0.5f - 0.5f * cosf(6.2831853f * t); }
static float sh_bumps(float t, int n) { float x = t * (float)n; return sh_hann(x - floorf(x)); }
static float sh_gate(float t, float on) { return t < 0.01f ? t / 0.01f : t < on ? 1.0f : t < on + 0.02f ? 1.0f - (t - on) / 0.02f : 0.0f; }
static float sh_rnd(int seed, int k) { return 0.15f + 0.85f * hash01((uint32_t)seed * 7919u + (uint32_t)k * 104729u + 17u); }
static float sh_smooth(float t, int n, int seed) {   /* Catmull-Rom through n random points (0 before and after), as a swell would */
    float x = t * (float)n; int i = (int)x; float u = x - (float)i;
    float p0 = sh_rnd(seed, i - 1), p1 = sh_rnd(seed, i), p2 = sh_rnd(seed, i + 1), p3 = sh_rnd(seed, i + 2);
    return clampf(p1 + 0.5f * u * (p2 - p0 + u * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + u * (3.0f * (p1 - p2) + p3 - p0))), 0, 1);
}
static float shape_at(int k, float t) {
    switch (k) {
    case 0: return sh_pluck(t, 0.02f, 6);
    case 1: return sh_pluck(t, 0.01f, 14);
    case 2: return sh_pluck(t, 0.01f, 4);
    case 3: return t < 0.03f ? t / 0.03f : t < 0.25f ? 1.0f : expf(-5.0f * (t - 0.25f) / 0.75f);
    case 4: return sh_pluck(t, 0.005f, 30);
    case 5: return sh_pluck(t, 0.08f, 5);
    case 6: return t < 0.01f ? t / 0.01f : 1.0f - (t - 0.01f) / 0.99f;
    case 7: return t < 0.01f ? t / 0.01f : powf(1.0f - (t - 0.01f) / 0.99f, 0.4f);
    case 8: return t < 0.01f ? t / 0.01f : powf(1.0f - (t - 0.01f) / 0.99f, 2.0f);
    case 9: return t < 0.01f ? t / 0.01f : t < 0.15f ? 1.0f - 0.6f * (t - 0.01f) / 0.14f : 0.4f * (1.0f - (t - 0.15f) / 0.85f);
    case 10: return sh_pluck(t, 0.01f, 4) * (0.65f + 0.35f * cosf(6.2831853f * 6.0f * t));
    case 11: return sh_gate(t, 0.5f);
    case 12: return sh_gate(t, 0.25f);
    case 13: return sh_gate(t, 0.75f);
    case 14: return t < 0.01f ? t / 0.01f : t < 0.08f ? 1.0f : t < 0.2f ? 1.0f - 0.5f * (t - 0.08f) / 0.12f : 0.5f * (1.0f - (t - 0.2f) / 0.8f);
    case 15: return clampf(sh_pluck(t, 0.01f, 8) * 0.8f + 0.2f * (1.0f - t), 0, 1);
    case 16: return t < 0.95f ? powf(t / 0.95f, 2.0f) : (1.0f - t) / 0.05f;
    case 17: return t < 0.96f ? powf(t / 0.96f, 4.0f) : (1.0f - t) / 0.04f;
    case 18: return t < 0.95f ? t / 0.95f : (1.0f - t) / 0.05f;
    case 19: return shape_at(0, 1.0f - t);
    case 20: return shape_at(1, 1.0f - t);
    case 21: return sh_hann(t);
    case 22: return sinf(3.14159265f * t);
    case 23: { float x = (t - 0.5f) / 0.12f; return expf(-0.5f * x * x); }
    case 24: { float x = (t - 0.5f) / 0.25f; return expf(-0.5f * x * x); }
    case 25: return 1.0f - fabsf(2.0f * t - 1.0f);
    case 26: return t * powf(1.0f - t, 3.0f) / 0.10546875f;   /* peak at 1/4 */
    case 27: return powf(t, 3.0f) * (1.0f - t) / 0.10546875f;   /* peak at 3/4 */
    case 28: return t < 0.25f ? 0.5f - 0.5f * cosf(3.14159265f * t / 0.25f) : t > 0.75f ? 0.5f - 0.5f * cosf(3.14159265f * (1.0f - t) / 0.25f) : 1.0f;
    case 29: return t < 0.1f ? 0.5f - 0.5f * cosf(3.14159265f * t / 0.1f) : t > 0.9f ? 0.5f - 0.5f * cosf(3.14159265f * (1.0f - t) / 0.1f) : 1.0f;
    case 30: { float u = t < 0.4f ? t / 0.4f : t > 0.6f ? (1.0f - t) / 0.4f : 1.0f; return u * u * (3.0f - 2.0f * u); }
    case 31: return sqrtf(sh_hann(t));
    case 32: return sh_bumps(t, 2);
    case 33: return sh_bumps(t, 3);
    case 34: return sh_bumps(t, 4);
    case 35: return sh_bumps(t, 6);
    case 36: return sh_bumps(t, 8);
    case 37: { static const float a[4] = {1.0f, 0.7f, 0.45f, 0.25f}; int i = (int)(t * 4.0f); return a[i > 3 ? 3 : i] * sh_bumps(t, 4); }
    case 38: { static const float a[4] = {0.25f, 0.45f, 0.7f, 1.0f}; int i = (int)(t * 4.0f); return a[i > 3 ? 3 : i] * sh_bumps(t, 4); }
    case 39: return sh_bumps(powf(t, 0.6f), 5);
    case 40: return sh_bumps(powf(t, 1.6f), 5);
    case 41: { int i = (int)(t * 4.0f); return (i & 1 ? 0.4f : 1.0f) * sh_bumps(t, 4); }
    case 42: return clampf(sh_pluck(t, 0.01f, 10) * 0.7f + (t >= 0.12f ? sh_pluck(t - 0.12f, 0.01f, 5) : 0.0f), 0, 1);
    case 43: return t < 0.58f ? sh_pluck(t / 0.58f, 0.03f, 5) : 0.8f * sh_pluck((t - 0.58f) / 0.42f, 0.04f, 5);
    case 44: { int i = (int)(t * 3.0f); float x = t * 3.0f - (float)(i > 2 ? 2 : i); static const float a[3] = {1.0f, 0.8f, 0.6f}; return a[i > 2 ? 2 : i] * sh_pluck(x, 0.03f, 6); }
    case 45: { float x = t * 4.0f; return sh_pluck(x - floorf(x), 0.03f, 10); }
    case 46: { float x = t * 8.0f; return sh_pluck(x - floorf(x), 0.05f, 10); }
    case 47: { float x = t * 6.0f; return sh_gate(x - floorf(x), 0.6f); }
    case 48: return ((float)(int)(t * 4.0f) + 1.0f) / 4.0f;
    case 49: return ((float)(4 - (int)(t * 4.0f))) / 4.0f;
    case 50: return ((float)(int)(t * 8.0f) + 1.0f) / 8.0f;
    case 51: return ((float)(8 - (int)(t * 8.0f))) / 8.0f;
    case 52: { int i = (int)(t * 8.0f); return (float)(i < 4 ? i + 1 : 8 - i) / 4.0f; }
    case 53: return sh_rnd(1, (int)(t * 8.0f));
    case 54: return sh_rnd(2, (int)(t * 8.0f));
    case 55: return sh_rnd(3, (int)(t * 16.0f));
    case 56: return sh_smooth(t, 8, 4);
    case 57: return sh_smooth(t, 8, 5);
    case 58: return sh_smooth(t, 16, 6);
    case 59: { float x = t * 4.0f; return 1.0f - (x - floorf(x)); }
    case 60: { float x = t * 4.0f; return x - floorf(x); }
    case 61: { float x = t * 3.0f; return sh_gate(x - floorf(x), 0.5f); }
    case 62: return sh_rnd(7, (int)(t * 32.0f)) * expf(-4.0f * t);
    default: return (0.6f + 0.4f * sinf(6.2831853f * 8.0f * t)) * sh_hann(t);
    }
}
static pthread_once_t once = PTHREAD_ONCE_INIT;
static void shapes_fill(void) {
    for (int k = 0; k < NSHAPE; k++)
        for (int i = 0; i <= WIN_N; i++) {
            float t = (float)i / WIN_N, w = clampf(shape_at(k, t), 0, 1);
            float edge = t < 1.0f - t ? t : 1.0f - t;   /* a fade over the 4 table points at each end */
            if (edge < 4.0f / WIN_N) w *= edge * (WIN_N / 4.0f);
            g_shape[k][i] = w;
        }
}
void shapes_init(void) { pthread_once(&once, shapes_fill); }

/* WINDOW mode: flat top, raised-cosine edges, each 0.5 x (1 - GRAIN WINDOW) + 0.02 of the grain */
void build_window(float *w, float gw) {
    float edge = 0.5f * (1.0f - gw) + 0.02f;
    for (int i = 0; i <= WIN_N; i++) {
        float t = (float)i / WIN_N, u = t < 1.0f - t ? t : 1.0f - t;
        w[i] = u < edge ? 0.5f - 0.5f * cosf(3.14159265f * u / edge) : 1.0f;
    }
}
/* ENV mode: attack / decay / release as shares of the grain (scaled down together past 1; attack and release at least 2 points),
 * sustain between; CURVE bends each stage (c > 0 fast at first, c < 0 slow at first) */
static float bend_curve(float x, float c) {
    if (c > 0.001f) return 1.0f - powf(1.0f - x, 1.0f + 5.0f * c);
    if (c < -0.001f) return powf(x, 1.0f - 5.0f * c);
    return x;
}
void build_env_window(float *w, float a, float d, float s, float r, float c) {
    float sum = a + d + r, lo = 2.0f / WIN_N;
    if (sum > 1.0f) { a /= sum; d /= sum; r /= sum; }
    if (a < lo) a = lo;
    if (r < lo) r = lo;
    s = clampf(s, 0, 1); c = clampf(c, -1, 1);
    for (int i = 0; i <= WIN_N; i++) {
        float t = (float)i / WIN_N, y;
        if (t < a) y = bend_curve(t / a, c);
        else if (t < a + d) y = 1.0f - (1.0f - s) * bend_curve((t - a) / d, c);
        else if (t < 1.0f - r) y = s;
        else y = s * (1.0f - bend_curve((t - (1.0f - r)) / r, c));
        w[i] = clampf(y, 0, 1);
    }
    w[WIN_N] = 0.0f;
}
