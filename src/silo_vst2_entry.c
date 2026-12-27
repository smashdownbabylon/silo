/* SILO: the VST2 entry. The wrapper (wrapper/vst2_wrap.c, included whole) does everything an MPC needs; this adds SILO's
 * page on the MPC Sample in a host that shows one (sample_screen.h: Melodee), drawn by silo_small.c. In any other host,
 * the MPC XL's own app among them, every call goes straight to the wrapper. After MDR Resynth's mdr_vst2_entry.c
 * (helmz.stu). Copyright (c) 2026 helmz.stu, MIT License.
 *
 * Threads: draw, input and controls come from one thread of the host's; setParameter, processReplacing and SILO's
 * worker touch the page only through its atomics. */
#define VSTPluginMain silo_wrapped_main
#include "wrapper/vst2_wrap.c"
#undef VSTPluginMain
#include "silo_small.h"
#include "sample_screen.h"

enum { audioMasterVendorSpecific_ = 35, audioMasterCanDo_ = 37, effVendorSpecific_ = 50 };
#define PAGE_SEEN_MS 600   /* the page is in view while it was drawn this recently (it asks to be, every 200 ms) */

typedef struct {
    wrap_t *w; small_t *s;
    int seen[3];                 /* the pots' parameters, for setParameter (atomic) */
    uint64_t drawn_ms;           /* the last draw, 0 never (atomic) */
    int touched;                 /* 1 + the parameter a pot last turned, 0 none since the last draw (atomic) */
    int moving;                  /* ask for draws often (atomic) */
    int owed;                    /* audio frames since the last draw asked for */
} page_t;

static uint64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000; }
static void ask(wrap_t *w, int flags) { w->master(&w->fx, audioMasterVendorSpecific_, SAMPLE_SCREEN_VST2, flags, NULL, 0); }
static void wake(void *ctx) { ask(ctx, SAMPLE_SCREEN_RUN); }   /* the worker has something: a block takes it, then draw */
static page_t *page_of(const void *e) { return ((wrap_t *)((const AEffect *)e)->object)->spage; }
static void page_set(void *ctx, int p, float v) {
    char b[32]; snprintf(b, sizeof b, "%g", v);
    eng_set(ctx, PARAMS[p].key, b);
}
static void see(page_t *p) {
    for (int k = 0; k < 3; k++) __atomic_store_n(&p->seen[k], small_param(p->s, k), __ATOMIC_RELAXED);
    __atomic_store_n(&p->moving, small_moving(p->s), __ATOMIC_RELAXED);
}

static bool page_draw(const void *e, const sample_screen_frame_t *f) {
    page_t *p = page_of(e);
    if (!p || !f->pixels || f->width < SAMPLE_SCREEN_MIN_WIDTH || f->height < SAMPLE_SCREEN_MIN_STRIP_HEIGHT) return false;
    __atomic_store_n(&p->drawn_ms, now_ms(), __ATOMIC_RELEASE);
    small_touched(p->s, __atomic_exchange_n(&p->touched, 0, __ATOMIC_ACQ_REL) - 1);
    g_canvas_t c = { f->pixels, (int)f->width, (int)f->height, (int)f->stride };
    int r = small_draw(p->s, &c, f->pots, f->pots_live, f->redraw_all);
    see(p);
    return r;
}
static bool page_input(const void *e, const sample_screen_input_t *in) {
    page_t *p = page_of(e);
    int kind = in->kind == SAMPLE_SCREEN_WHEEL ? SMALL_WHEEL : in->kind == SAMPLE_SCREEN_PUSH ? SMALL_PUSH : in->kind == SAMPLE_SCREEN_STEP ? SMALL_STEP : -1;
    if (!p || kind < 0) return false;
    int r = small_input(p->s, kind, in->value, in->shift != 0);
    see(p);
    ask(p->w, SAMPLE_SCREEN_RUN);   /* a preset or a stepped value is taken by the next block */
    return r;
}
static void page_controls(const void *e, uint32_t ids[3]) {
    page_t *p = page_of(e);
    for (int k = 0; k < 3; k++) { int i = p ? small_param(p->s, k) : -1; ids[k] = i < 0 ? SAMPLE_SCREEN_NO_CONTROL : (uint32_t)i; }
}
static const sample_screen_t SCREEN = { page_draw, page_input, page_controls };

/* A pot sends where it is, 0..1. The wrapper reads a small move as one click of the XL's data wheel, so a pot's value goes
 * to the engine as it is, for the page's three parameters while the page is in view. */
static void entry_set(AEffect *e, int32_t i, float n) {
    wrap_t *w = e->object; page_t *p = w->spage;
    uint64_t seen = __atomic_load_n(&p->drawn_ms, __ATOMIC_ACQUIRE);
    if (seen && now_ms() - seen < PAGE_SEEN_MS)
        for (int k = 0; k < 3; k++) if (i >= 0 && i == __atomic_load_n(&p->seen[k], __ATOMIC_RELAXED)) {
            char b[32]; norm_to_str(&PARAMS[i], n, b, sizeof b);
            eng_set(w, PARAMS[i].key, b);
            w->last_pos[i] = -1; w->qacc[i] = 0;
            __atomic_store_n(&p->touched, i + 1, __ATOMIC_RELEASE);
            ask(w, 0);
            return;
        }
    setParameter(e, i, n);
}
static void entry_run(AEffect *e, float **in, float **out, int32_t n) {
    wrap_t *w = e->object; page_t *p = w->spage;
    processReplacing(e, in, out, n);
    /* a moving picture about 25 times a second, else a look now and then: draw() answers when nothing changed */
    p->owed += n;
    if (p->owed >= (__atomic_load_n(&p->moving, __ATOMIC_RELAXED) ? 1764 : 8820)) { p->owed = 0; ask(w, 0); }
}
static intptr_t entry_dispatch(AEffect *e, int32_t op, int32_t idx, intptr_t v, void *ptr, float o) {
    wrap_t *w = e->object; page_t *p = w->spage;
    if (op == effCanDo && ptr && !strcmp(ptr, SAMPLE_SCREEN_VST2_CANDO)) return 1;
    if (op == effVendorSpecific_ && idx == SAMPLE_SCREEN_VST2) return (intptr_t)&SCREEN;
    if (op != effClose) return dispatcher(e, op, idx, v, ptr, o);
    intptr_t r = dispatcher(e, op, idx, v, ptr, o);   /* the engine first, whose worker may still wake the host */
    small_free(p->s); free(p);
    return r;
}

__attribute__((visibility("default"))) AEffect *VSTPluginMain(audioMasterCallback master) {
    int screen = master && master(NULL, audioMasterCanDo_, 0, 0, (void *)SAMPLE_SCREEN_VST2_CANDO, 0) == 1;
    if (screen) silo_host_screen = 1;   /* before the engine starts the XL's overlay */
    AEffect *e = silo_wrapped_main(master);
    if (!e || !screen) return e;
    wrap_t *w = e->object;
    page_t *p = calloc(1, sizeof *p);
    if (!p || !(p->s = small_new(w->dsp, page_set, w))) { free(p); return e; }   /* no page: the host's own */
    p->w = w; see(p);
    w->spage = p;
    e->dispatcher = entry_dispatch; e->setParameter = entry_set; e->processReplacing = entry_run;
    worker_on_wake(w->dsp, wake, w);
    return e;
}
