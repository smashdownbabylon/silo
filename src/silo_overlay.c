/* SILO overlay: see silo_overlay.h. From MDR Resynth 0.7.1's mdr_overlay.c (helmz.stu): the DRM plane, the picture
 * read-back, touch reading and the thread loop are its code with SILO's changes (tab code, covered state, lanes, the
 * lowest free plane). Written from the Linux kernel's DRM and evdev interfaces (raw ioctls, no libdrm), so the plugin
 * still needs only libc, libm and libpthread. Copyright (c) 2026 helmz.stu, MIT License. */
#define _GNU_SOURCE
#include "silo_overlay.h"
#include <stddef.h>
#include <string.h>

/* ---------------- pure helpers ---------------- */

uint32_t ov_marker_colour(int block, int tab) {
    static const uint32_t RG[OV_MK_N] = { OV_MK0_RG, OV_MK1_RG, OV_MK2_RG };
    int digit = block == 0 ? tab % OV_MK_LO : tab / OV_MK_LO;
    return RG[block] | (uint32_t)(OV_MK_B0 + digit * OV_MK_STEP);
}
static int near_tol(uint32_t a, uint32_t b, int tol) {
    for (int s = 0; s < 24; s += 8) {
        int d = (int)((a >> s) & 255) - (int)((b >> s) & 255);
        if (d > tol || d < -tol) return 0;
    }
    return 1;
}
static int near(uint32_t a, uint32_t b) { return near_tol(a, b, OV_MK_TOL); }
static int px_at(const uint32_t *fb, int w, int h, int pitch, int ox, int px, int py, uint32_t *out) {
    int dx = ox + (OV_PAGE_H - 1) - py, dy = px;
    if (dx < 0 || dx >= w || dy < 0 || dy >= h) return 0;
    *out = fb[(size_t)dy * pitch + dx] & 0xFFFFFFu;
    return 1;
}
static int block_ok(const uint32_t *fb, int w, int h, int pitch, int ox, int b, int tab) {
    for (int k = 0; k < OV_MK_SIZE; k++) {   /* the block's diagonal: a position one pixel out fails */
        uint32_t c;
        if (!px_at(fb, w, h, pitch, ox, OV_MK_X[b] + k, OV_MK_Y[b] + k, &c) || !near(c, ov_marker_colour(b, tab))) return 0;
    }
    return 1;
}
/* a block's digit from its blue (-1: not a digit) */
static int digit_of(uint32_t c) {
    int b = (int)(c & 255) - OV_MK_B0;
    if (b < -OV_MK_TOL) return -1;
    int d = (b + OV_MK_STEP / 2) / OV_MK_STEP;
    return d >= 0 && d < OV_NTAB / OV_MK_LO ? d : -1;
}
/* the tab if the top-left marker and at least one other are where a page at ox puts them, else -1 (a pop-up may cover
 * one of the others) */
static int check_at(const uint32_t *fb, int w, int h, int pitch, int ox, int ntabs) {
    uint32_t c;
    if (!px_at(fb, w, h, pitch, ox, OV_MK_X[0] + 1, OV_MK_Y[0] + 1, &c)) return -1;
    int lo = digit_of(c);
    if (lo < 0 || lo >= OV_MK_LO) return -1;
    for (int b = 1; b < OV_MK_N; b++) {
        if (!px_at(fb, w, h, pitch, ox, OV_MK_X[b] + 1, OV_MK_Y[b] + 1, &c)) continue;
        int hi = digit_of(c), t = hi * OV_MK_LO + lo;
        if (hi < 0 || t >= ntabs) continue;
        if (block_ok(fb, w, h, pitch, ox, 0, t) && block_ok(fb, w, h, pitch, ox, b, t)) return t;
    }
    return -1;
}
int ov_find_page(const uint32_t *fb, int w, int h, int pitch, int *ox, int ntabs) {
    if (*ox >= 0) { int t = check_at(fb, w, h, pitch, *ox, ntabs); if (t >= 0) return t; }
    /* look along the display row of page pixel x = 1 for block 0's red and green */
    if (h < 2) return -1;
    const uint32_t *row = fb + (size_t)1 * pitch;
    for (int dx = 0; dx < w; dx++) {
        if (!near(row[dx] & 0xFFFF00u, OV_MK0_RG)) continue;
        for (int y = 0; y < OV_MK_SIZE; y++) {   /* which of the block's rows this pixel is */
            int cand = dx - (OV_PAGE_H - 1) + y;
            int t = check_at(fb, w, h, pitch, cand, ntabs);
            if (t >= 0) { *ox = cand; return t; }
        }
    }
    return -1;
}
/* page pixels not looked at: the markers (a blur smears them) and, when covered, the page's edge */
static int skip_px(int px, int py, int edge) {
    if (edge && (px < OV_COV_EDGE || py < OV_COV_EDGE || px >= OV_PAGE_W - OV_COV_EDGE || py >= OV_PAGE_H - OV_COV_EDGE)) return 1;
    int m = edge ? 12 : 0;   /* a blurred marker spreads a few px */
    for (int b = 0; b < OV_MK_N; b++)
        if (px >= OV_MK_X[b] - m && px < OV_MK_X[b] + OV_MK_SIZE + m && py >= OV_MK_Y[b] - m && py < OV_MK_Y[b] + OV_MK_SIZE + m) return 1;
    return 0;
}
int ov_popup_mask(const uint32_t *fb, int w, int h, int pitch, int ox, int tol, uint8_t *mask, float *share) {
    uint8_t raw[OV_TROWS * OV_TCOLS];
    static const int OFF[4][2] = { { 3, 3 }, { 11, 4 }, { 4, 11 }, { 12, 12 } };   /* 4 looks per tile */
    int edge = tol > OV_MK_TOL, looks = 0, same = 0;
    for (int ty = 0; ty < OV_TROWS; ty++)
        for (int tx = 0; tx < OV_TCOLS; tx++) {
            int hit = 0;
            for (int k = 0; k < 4; k++) {
                int px = tx * OV_TILE + OFF[k][0], py = ty * OV_TILE + OFF[k][1];
                uint32_t c;
                if (py >= OV_PAGE_H || skip_px(px, py, edge) || !px_at(fb, w, h, pitch, ox, px, py, &c)) continue;
                looks++;
                if (near_tol(c, OV_BG, tol)) same++; else hit = 1;
            }
            raw[ty * OV_TCOLS + tx] = (uint8_t)hit;
        }
    if (share) *share = looks ? (float)same / (float)looks : 0.0f;
    int n = 0;
    for (int ty = 0; ty < OV_TROWS; ty++)
        for (int tx = 0; tx < OV_TCOLS; tx++) {
            int m = 0;
            for (int dy = -1; dy <= 1 && !m; dy++)
                for (int dx = -1; dx <= 1 && !m; dx++) {
                    int y = ty + dy, x = tx + dx;
                    if (y >= 0 && y < OV_TROWS && x >= 0 && x < OV_TCOLS) m = raw[y * OV_TCOLS + x];
                }
            mask[ty * OV_TCOLS + tx] = (uint8_t)m; n += m;
        }
    return n;
}
int ov_covered(const uint32_t *fb, int w, int h, int pitch, int ox, uint8_t *mask, int *nmask, float *share) {
    *share = 0;
    if (ox < 0) return 0;
    int n = ov_popup_mask(fb, w, h, pitch, ox, OV_COV_TOL, mask, share);
    if (*share < OV_COV_MATCH) return 0;
    *nmask = n;
    return 1;
}
void ov_apply_mask(uint32_t *page, const uint8_t *mask) {
    for (int ty = 0; ty < OV_TROWS; ty++)
        for (int tx = 0; tx < OV_TCOLS; tx++) {
            if (!mask[ty * OV_TCOLS + tx]) continue;
            int y1 = (ty + 1) * OV_TILE < OV_PAGE_H ? (ty + 1) * OV_TILE : OV_PAGE_H;
            for (int y = ty * OV_TILE; y < y1; y++) memset(page + (size_t)y * OV_PAGE_W + tx * OV_TILE, 0, OV_TILE * sizeof(uint32_t));
        }
}
void ov_turn_copy(const uint32_t *page, uint32_t *dst, int dst_pitch) {
    enum { T = 32 };
    for (int by0 = 0; by0 < OV_PAGE_W; by0 += T)
        for (int bx0 = 0; bx0 < OV_PAGE_H; bx0 += T) {
            int by1 = by0 + T < OV_PAGE_W ? by0 + T : OV_PAGE_W, bx1 = bx0 + T < OV_PAGE_H ? bx0 + T : OV_PAGE_H;
            for (int by = by0; by < by1; by++) {
                uint32_t *d = dst + (size_t)by * dst_pitch;
                for (int bx = bx0; bx < bx1; bx++) d[bx] = page[(size_t)(OV_PAGE_H - 1 - bx) * OV_PAGE_W + by];
            }
        }
}
int ov_touch_to_page(int dx, int dy, int ox, int *px, int *py) {
    *px = dy; *py = (OV_PAGE_H - 1) - (dx - ox);
    return *px >= 0 && *px < OV_PAGE_W && *py >= 0 && *py < OV_PAGE_H;
}

#if defined(__linux__) && !defined(SILO_NO_OVERLAY)
/* ---------------- the thread ---------------- */
#include "silo_ui.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <linux/dma-buf.h>
#include <linux/input.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>

#define FOURCC(a, b, c, d) ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))
#define FMT_AR24 FOURCC('A', 'R', '2', '4')
#define FMT_XR24 FOURCC('X', 'R', '2', '4')
#define PLANE_TYPE_OVERLAY 0     /* the "type" property: 0 overlay, 1 primary, 2 cursor */
#define FRAME_NS 66666667L      /* 15 frames a second while shown */
#define HIDDEN_NS 150000000L    /* a look every 150 ms while hidden */
#define START_DELAY_S 1         /* MPC creates and drops instances while it scans: touch nothing for a second */
#define BUF_W 640               /* plane buffer: 628 used, 640 keeps the pitch a multiple of 64 bytes */

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_th; static int g_running; static volatile int g_quit;
static ov_hooks_t H;

static void say(const char *fmt, ...) {
    if (!H.log) return;
    char b[400]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    H.log(b);
}
static int64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec; }

typedef struct {
    int mfd;                 /* MPC's own DRM file (DRM master): the plane is set through it. Not ours to close. */
    int rfd;                 /* our own DRM file: reading MPC's picture */
    uint32_t crtc_id, crtc_idx, plane_id;
    uint32_t handle, fb_id, pitch; uint64_t size; uint32_t *map;
    int shown, shown_ox;
} drm_t;

static int ioc(int fd, unsigned long req, void *arg) {
    int r; do r = ioctl(fd, req, arg); while (r == -1 && (errno == EINTR || errno == EAGAIN));
    return r;
}

/* the active CRTC (the one scanning out a picture) */
static int find_crtc(int fd, uint32_t *id, uint32_t *idx) {
    struct drm_mode_card_res r = { 0 };
    if (ioc(fd, DRM_IOCTL_MODE_GETRESOURCES, &r)) return -1;
    uint32_t crtcs[32]; if (r.count_crtcs > 32) r.count_crtcs = 32;
    struct drm_mode_card_res r2 = { 0 }; r2.crtc_id_ptr = (uintptr_t)crtcs; r2.count_crtcs = r.count_crtcs;
    if (ioc(fd, DRM_IOCTL_MODE_GETRESOURCES, &r2)) return -1;
    for (uint32_t i = 0; i < r2.count_crtcs; i++) {
        struct drm_mode_crtc c = { 0 }; c.crtc_id = crtcs[i];
        if (!ioc(fd, DRM_IOCTL_MODE_GETCRTC, &c) && c.fb_id && c.mode_valid) { *id = crtcs[i]; *idx = i; return 0; }
    }
    return -1;
}

/* a plane property's value by name, -1 if absent */
static int64_t plane_prop(int fd, uint32_t plane, const char *name) {
    struct drm_mode_obj_get_properties gp = { 0 }; gp.obj_id = plane; gp.obj_type = DRM_MODE_OBJECT_PLANE;
    if (ioc(fd, DRM_IOCTL_MODE_OBJ_GETPROPERTIES, &gp) || !gp.count_props) return -1;
    uint32_t ids[64]; uint64_t vals[64]; if (gp.count_props > 64) gp.count_props = 64;
    gp.props_ptr = (uintptr_t)ids; gp.prop_values_ptr = (uintptr_t)vals;
    if (ioc(fd, DRM_IOCTL_MODE_OBJ_GETPROPERTIES, &gp)) return -1;
    for (uint32_t i = 0; i < gp.count_props; i++) {
        struct drm_mode_get_property p = { 0 }; p.prop_id = ids[i];
        if (!ioc(fd, DRM_IOCTL_MODE_GETPROPERTY, &p) && !strcmp(p.name, name)) return (int64_t)vals[i];
    }
    return -1;
}

/* a free overlay plane on the CRTC that takes AR24 (which: see the end) */
static uint32_t pick_plane(int fd, uint32_t crtc_idx) {
    struct drm_mode_get_plane_res pr = { 0 };
    if (ioc(fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &pr) || !pr.count_planes) return 0;
    uint32_t ids[64]; if (pr.count_planes > 64) pr.count_planes = 64;
    pr.plane_id_ptr = (uintptr_t)ids;
    if (ioc(fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &pr)) return 0;
    uint32_t ok[64]; int n = 0;
    for (uint32_t i = 0; i < pr.count_planes; i++) {
        struct drm_mode_get_plane p = { 0 }; p.plane_id = ids[i];
        if (ioc(fd, DRM_IOCTL_MODE_GETPLANE, &p)) continue;
        if (p.fb_id || p.crtc_id || !(p.possible_crtcs & (1u << crtc_idx))) continue;
        uint32_t fmts[128]; if (p.count_format_types > 128) p.count_format_types = 128;
        p.format_type_ptr = (uintptr_t)fmts;
        if (ioc(fd, DRM_IOCTL_MODE_GETPLANE, &p)) continue;
        int ar = 0; for (uint32_t f = 0; f < p.count_format_types; f++) ar |= fmts[f] == FMT_AR24;
        if (!ar || plane_prop(fd, ids[i], "type") != PLANE_TYPE_OVERLAY) continue;
        ok[n++] = ids[i];
    }
    if (!n) return 0;
    for (int i = 1; i < n; i++) for (int j = i; j > 0 && ok[j] < ok[j - 1]; j--) { uint32_t t = ok[j]; ok[j] = ok[j - 1]; ok[j - 1] = t; }
    char list[200] = ""; for (int i = 0; i < n; i++) snprintf(list + strlen(list), sizeof list - strlen(list), " %u", ok[i]);
    say("overlay: free AR24 overlay planes:%s", list);
    /* SILO: the third highest, or the lowest of fewer. On the XL the high ids are the "Esmart" windows (70 MDR Resynth, 76
     * SILO v0.15, both proven) and the low ones "Cluster" windows (40 was the plane when the screen failed, 2026-12-16) */
    return n >= 3 ? ok[n - 3] : ok[0];
}

static int set_plane(drm_t *d, int show, int ox) {
    struct drm_mode_set_plane sp = { 0 };
    sp.plane_id = d->plane_id; sp.crtc_id = d->crtc_id;
    if (show) {
        sp.fb_id = d->fb_id; sp.crtc_x = ox; sp.crtc_y = 0; sp.crtc_w = OV_PAGE_H; sp.crtc_h = OV_PAGE_W;
        sp.src_w = (uint32_t)OV_PAGE_H << 16; sp.src_h = (uint32_t)OV_PAGE_W << 16;
    }
    return ioc(d->mfd, DRM_IOCTL_MODE_SETPLANE, &sp);
}

static int drm_open(drm_t *d) {
    memset(d, 0, sizeof *d); d->mfd = d->rfd = -1;
    /* MPC's DRM file, among this process's open files */
    char path[64] = "", node[64] = "";
    int cands[8], nc = 0;
    DIR *dir = opendir("/proc/self/fd");
    if (!dir) { say("overlay: no /proc/self/fd"); return -1; }
    struct dirent *e;
    while ((e = readdir(dir)) && nc < 8) {
        if (e->d_name[0] == '.') continue;
        char l[64], t[64]; snprintf(l, sizeof l, "/proc/self/fd/%s", e->d_name);
        ssize_t n = readlink(l, t, sizeof t - 1); if (n <= 0) continue; t[n] = 0;
        if (!strncmp(t, "/dev/dri/card", 13)) { cands[nc++] = atoi(e->d_name); snprintf(node, sizeof node, "%s", t); }
    }
    closedir(dir);
    if (!nc) { say("overlay: MPC has no DRM device open: no screen of our own"); return -1; }
    snprintf(path, sizeof path, "%s", node);
    d->rfd = open(path, O_RDWR | O_CLOEXEC);
    if (d->rfd < 0) { say("overlay: open %s: %s", path, strerror(errno)); return -1; }
    if (find_crtc(d->rfd, &d->crtc_id, &d->crtc_idx)) { say("overlay: no active CRTC"); return -1; }
    for (int i = 0; i < nc && !d->plane_id; i++) {
        uint32_t pl = pick_plane(cands[i], d->crtc_idx);
        if (!pl) continue;
        d->mfd = cands[i]; d->plane_id = pl;
        if (set_plane(d, 0, 0)) { say("overlay: fd %d cannot set planes (%s)", cands[i], strerror(errno)); d->plane_id = 0; d->mfd = -1; }
    }
    if (!d->plane_id) { say("overlay: no free overlay plane: no screen of our own"); return -1; }
    struct drm_mode_create_dumb cd = { 0 }; cd.width = BUF_W; cd.height = OV_PAGE_W; cd.bpp = 32;
    if (ioc(d->mfd, DRM_IOCTL_MODE_CREATE_DUMB, &cd)) { say("overlay: buffer: %s", strerror(errno)); return -1; }
    d->handle = cd.handle; d->pitch = cd.pitch; d->size = cd.size;
    struct drm_mode_fb_cmd2 fb = { 0 };
    fb.width = OV_PAGE_H; fb.height = OV_PAGE_W; fb.pixel_format = FMT_AR24; fb.handles[0] = d->handle; fb.pitches[0] = d->pitch;
    if (ioc(d->mfd, DRM_IOCTL_MODE_ADDFB2, &fb)) { say("overlay: framebuffer: %s", strerror(errno)); return -1; }
    d->fb_id = fb.fb_id;
    struct drm_mode_map_dumb md = { 0 }; md.handle = d->handle;
    if (ioc(d->mfd, DRM_IOCTL_MODE_MAP_DUMB, &md)) { say("overlay: map: %s", strerror(errno)); return -1; }
    void *m = mmap(NULL, d->size, PROT_READ | PROT_WRITE, MAP_SHARED, d->mfd, (off_t)md.offset);
    if (m == MAP_FAILED) { say("overlay: mmap: %s", strerror(errno)); return -1; }
    d->map = m;
    memset(d->map, 0, d->size);
    say("overlay: plane %u on crtc %u (%s, MPC fd %d), buffer %ux%u pitch %u, fb %u", d->plane_id, d->crtc_id, path, d->mfd,
        BUF_W, OV_PAGE_W, d->pitch, d->fb_id);
    return 0;
}
static void drm_close(drm_t *d) {
    if (d->shown) set_plane(d, 0, 0);
    if (d->map) munmap(d->map, d->size);
    if (d->fb_id) { uint32_t id = d->fb_id; ioc(d->mfd, DRM_IOCTL_MODE_RMFB, &id); }
    if (d->handle) { struct drm_mode_destroy_dumb dd = { d->handle }; ioc(d->mfd, DRM_IOCTL_MODE_DESTROY_DUMB, &dd); }
    if (d->rfd >= 0) close(d->rfd);
    memset(d, 0, sizeof *d); d->mfd = d->rfd = -1;
}


/* diagnostics: a copy of MPC's picture, written as PPM by the overlay thread (never the audio thread) */
static uint32_t *g_shot; static int g_shot_w, g_shot_h;
static void shot_take(const uint32_t *pic, int w, int h, int pitch) {
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return;
    if (!g_shot || g_shot_w * g_shot_h < w * h) { free(g_shot); g_shot = malloc((size_t)w * h * 4); if (!g_shot) return; }
    for (int y = 0; y < h; y++) memcpy(g_shot + (size_t)y * w, pic + (size_t)y * pitch, (size_t)w * 4);
    g_shot_w = w; g_shot_h = h;
}
static void shot_save(const char *name) {
    const char *dir = H.dir ? H.dir() : NULL;
    if (!g_shot || !dir || !*dir) return;
    char p[1100]; snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", g_shot_w, g_shot_h);
    uint8_t *row = malloc((size_t)g_shot_w * 3);
    if (row) {
        for (int y = 0; y < g_shot_h; y++) {
            for (int x = 0; x < g_shot_w; x++) { uint32_t c = g_shot[(size_t)y * g_shot_w + x]; row[x * 3] = c >> 16; row[x * 3 + 1] = c >> 8; row[x * 3 + 2] = c; }
            fwrite(row, 3, (size_t)g_shot_w, f);
        }
        free(row);
    }
    fclose(f);
    say("overlay: saved MPC's picture to %s", name);
}


/* ---- touch ---- */
typedef struct { int fd, maxx, maxy, slot; int x[16], y[16], down[16]; int prim, px, py; } touch_t;
enum { T_DOWN, T_MOVE, T_UP };
static int test_bit(const unsigned long *b, int n) { return (b[n / (8 * sizeof(long))] >> (n % (8 * sizeof(long)))) & 1; }
static void touch_open(touch_t *t) {
    memset(t, 0, sizeof *t); t->fd = -1;
    for (int i = 0; i < 16 && t->fd < 0; i++) {
        char p[32]; snprintf(p, sizeof p, "/dev/input/event%d", i);
        int fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned long abs[(ABS_MAX + 1) / (8 * sizeof(long)) + 1] = { 0 };
        struct input_absinfo ax, ay;
        if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs), abs) >= 0 && test_bit(abs, ABS_MT_POSITION_X) && test_bit(abs, ABS_MT_POSITION_Y) &&
            !ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax) && !ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay) && ax.maximum > 0 && ay.maximum > 0) {
            t->fd = fd; t->maxx = ax.maximum; t->maxy = ay.maximum;
            say("overlay: touch %s, %d x %d (read only, not grabbed)", p, ax.maximum + 1, ay.maximum + 1);
        } else close(fd);
    }
    for (int s = 0; s < 16; s++) t->x[s] = t->y[s] = -1;
    t->prim = -1;
}
/* the first finger's down, moves and up, in raw coordinates, via cb (other fingers are ignored) */
static void touch_read(touch_t *t, void (*cb)(int kind, int rx, int ry, void *ctx), void *ctx) {
    if (t->fd < 0) return;
    struct input_event ev[64];
    for (;;) {
        ssize_t n = read(t->fd, ev, sizeof ev);
        if (n <= 0) break;
        for (int i = 0; i < (int)(n / (ssize_t)sizeof ev[0]); i++) {
            const struct input_event *e = &ev[i];
            if (e->type == EV_ABS) {
                if (e->code == ABS_MT_SLOT) t->slot = e->value >= 0 && e->value < 16 ? e->value : 0;
                else if (e->code == ABS_MT_TRACKING_ID) { if (e->value >= 0) t->down[t->slot] = 1; else { t->down[t->slot] = 0; t->x[t->slot] = t->y[t->slot] = -1; } }
                else if (e->code == ABS_MT_POSITION_X) t->x[t->slot] = e->value;
                else if (e->code == ABS_MT_POSITION_Y) t->y[t->slot] = e->value;
            } else if (e->type == EV_SYN && e->code == SYN_REPORT) {
                if (t->prim >= 0 && !t->down[t->prim]) { int p = t->prim; t->prim = -1; cb(T_UP, t->px, t->py, ctx); (void)p; }
                if (t->prim >= 0 && (t->x[t->prim] != t->px || t->y[t->prim] != t->py) && t->x[t->prim] >= 0 && t->y[t->prim] >= 0) {
                    t->px = t->x[t->prim]; t->py = t->y[t->prim]; cb(T_MOVE, t->px, t->py, ctx);
                }
                for (int s = 0; s < 16; s++)
                    if (t->down[s] == 1 && t->x[s] >= 0 && t->y[s] >= 0) {
                        t->down[s] = 2;
                        if (t->prim < 0) { t->prim = s; t->px = t->x[s]; t->py = t->y[s]; cb(T_DOWN, t->px, t->py, ctx); }
                    }
            }
        }
    }
}


/* read MPC's current picture (read only) and look for our page: tab or -1; *dw, *dh = the display. last: the tab shown
 * a moment ago (-1 none): with the markers gone the page may be covered (*covered = 1, mask from ov_covered).
 * want_shot: keep a copy of the picture (shot_save writes it) */
static int look(drm_t *d, int *ox, int *dw, int *dh, int *warned, uint8_t *mask, int *nmask, int last, int *covered, float *share, int want_shot) {
    struct drm_mode_crtc c = { 0 }; c.crtc_id = d->crtc_id;
    *covered = 0; *nmask = 0; *share = -1;
    if (ioc(d->rfd, DRM_IOCTL_MODE_GETCRTC, &c) || !c.fb_id) return -1;
    struct drm_mode_fb_cmd2 f = { 0 }; f.fb_id = c.fb_id;
    if (ioc(d->rfd, DRM_IOCTL_MODE_GETFB2, &f)) return -1;
    int tab = -1;
    if (!f.handles[0]) { if (!(*warned & 1)) say("overlay: MPC's picture has no readable handle"); *warned |= 1; return -1; }
    if ((f.pixel_format != FMT_XR24 && f.pixel_format != FMT_AR24) || ((f.flags & DRM_MODE_FB_MODIFIERS) && f.modifier[0])) {
        if (!(*warned & 2)) say("overlay: MPC's picture is %.4s modifier %llx: cannot read it", (char *)&f.pixel_format, (unsigned long long)f.modifier[0]);
        *warned |= 2;
    } else {
        struct drm_prime_handle p = { 0 }; p.handle = f.handles[0]; p.flags = DRM_CLOEXEC;
        if (!ioc(d->rfd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &p)) {
            size_t len = (size_t)f.pitches[0] * f.height + f.offsets[0];
            uint8_t *px = mmap(NULL, len, PROT_READ, MAP_SHARED, p.fd, 0);
            if (px != MAP_FAILED) {
                struct dma_buf_sync s = { DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ };
                ioc(p.fd, DMA_BUF_IOCTL_SYNC, &s);
                const uint32_t *pic = (const uint32_t *)(px + f.offsets[0]);
                int pw = (int)f.width, ph = (int)f.height, pp = (int)(f.pitches[0] / 4);
                tab = ov_find_page(pic, pw, ph, pp, ox, SILO_NPAGES);
                if (tab >= 0) *nmask = ov_popup_mask(pic, pw, ph, pp, *ox, OV_MK_TOL, mask, NULL);
                else if (last >= 0 && ov_covered(pic, pw, ph, pp, *ox, mask, nmask, share)) { tab = last; *covered = 1; }
                if (want_shot) shot_take(pic, pw, ph, pp);
                s.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
                ioc(p.fd, DMA_BUF_IOCTL_SYNC, &s);
                munmap(px, len);
                *dw = (int)f.width; *dh = (int)f.height;
            }
            close(p.fd);
        }
    }
    struct drm_gem_close gc = { 0 }; gc.handle = f.handles[0];
    ioc(d->rfd, DRM_IOCTL_GEM_CLOSE, &gc);   /* our own file's handle: MPC's buffer is untouched */
    return tab;
}

/* touch on the page, handed to the screen glue in page pixels. A finger that goes down while the page is covered, or
 * outside it, is not reported; one that went down on the page is followed until it lifts. */
typedef struct {
    touch_t *t; int tab, ox, dw, dh, covered; float panel;
    int held;                                  /* a finger went down on the page */
} tap_ctx_t;
static void on_touch(int kind, int rx, int ry, void *p) {
    tap_ctx_t *c = p;
    if (c->dw <= 0 || c->dh <= 0 || !H.touch) { c->held = 0; return; }
    int dx = (int)((int64_t)rx * c->dw / (c->t->maxx + 1)), dy = (int)((int64_t)ry * c->dh / (c->t->maxy + 1)), px, py;
    int in = ov_touch_to_page(dx, dy, c->ox, &px, &py);
    if (kind == T_DOWN) {
        c->held = in && c->tab >= 0 && !c->covered;
        if (c->held) H.touch(OV_T_DOWN, px, py, 1);
        return;
    }
    if (!c->held) return;
    if (kind == T_UP) c->held = 0;
    H.touch(kind == T_UP ? OV_T_UP : OV_T_MOVE, px, py, in && c->tab >= 0 && !c->covered);
}

static void *run(void *arg) {
    (void)arg;
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);   /* below MPC's own threads */
    for (int i = 0; i < START_DELAY_S * 20 && !g_quit; i++) usleep(50000);
    if (g_quit) return NULL;
    drm_t d;
    if (drm_open(&d)) { drm_close(&d); say("overlay: off (the skin underneath is blank; sound and Q-Links work)"); return NULL; }
    touch_t t; touch_open(&t);
    static silo_view_t u;
    uint32_t *canvas = malloc(sizeof(uint32_t) * OV_PAGE_W * OV_PAGE_H);
    if (!canvas) { drm_close(&d); return NULL; }
    g_canvas_t gc = { canvas, OV_PAGE_W, OV_PAGE_H, OV_PAGE_W };
    int ox = -1, dw = 0, dh = 0, warned = 0, last_tab = -2, last_mask = 0, last_cov = 0, shots_ok = 0, shots_lost = 0;
    static uint8_t mask[OV_TROWS * OV_TCOLS];
    static tap_ctx_t tc; memset(&tc, 0, sizeof tc); tc.t = &t; tc.tab = -1; tc.ox = -1; tc.held = 0;
    int64_t next = now_ns();
    while (!g_quit) {
        int64_t n = now_ns();
        if (n < next) {   /* wait for the next frame, taking touches meanwhile */
            int ms = (int)((next - n) / 1000000) + 1;
            if (t.fd >= 0) { struct pollfd pf = { t.fd, POLLIN, 0 }; poll(&pf, 1, ms); touch_read(&t, on_touch, &tc); }
            else usleep((useconds_t)ms * 1000);
            continue;
        }
        int nmask = 0, cov = 0; float share = -1;
        /* diagnostics: the first time a page is shown, and the first 3 times it is lost, keep MPC's picture */
        int tab = look(&d, &ox, &dw, &dh, &warned, mask, &nmask, last_tab, &cov, &share, shots_ok == 0 || (last_tab >= 0 && shots_lost < 3));
        u.page = tab; u.covered = cov;
        int have = tab >= 0 && H.snapshot && H.snapshot(&u);
        if (have) {
            ui_draw(&gc, &u);
            if (nmask) ov_apply_mask(canvas, mask);
            if ((nmask > 0) != (last_mask > 0) || cov != last_cov) {   /* a pop-up came or went: where, for the log */
                int x0 = OV_TCOLS, y0 = OV_TROWS, x1 = -1, y1 = -1;
                for (int i = 0; i < OV_TROWS * OV_TCOLS; i++) if (mask[i]) {
                    int x = i % OV_TCOLS, y = i / OV_TCOLS;
                    if (x < x0) x0 = x; if (y < y0) y0 = y; if (x > x1) x1 = x; if (y > y1) y1 = y;
                }
                if (nmask) say("overlay: MPC draws over the page%s (%d tiles, x %d-%d y %d-%d): left see-through", cov ? " (covered, markers gone)" : "",
                               nmask, x0 * OV_TILE, (x1 + 1) * OV_TILE, y0 * OV_TILE, (y1 + 1) * OV_TILE);
                else say(cov ? "overlay: covered, nothing drawn over the page" : "overlay: nothing over the page any more");
            }
            last_mask = nmask; last_cov = cov;
            ov_turn_copy(canvas, d.map, (int)(d.pitch / 4));
            if (!d.shown || d.shown_ox != ox) {
                if (set_plane(&d, 1, ox)) say("overlay: show failed: %s", strerror(errno));
                else { d.shown = 1; d.shown_ox = ox; }
            }
        } else if (d.shown) {
            if (set_plane(&d, 0, 0)) say("overlay: hide failed: %s", strerror(errno));
            d.shown = 0;
        }
        if ((have ? tab : -1) != last_tab) {
            int was = last_tab;
            last_tab = have ? tab : -1;
            if (last_tab >= 0) say("overlay: shown, tab %d, page at display x %d (display %dx%d)", tab, ox, dw, dh);
            else if (share >= 0) say("overlay: hidden (markers gone, %.0f%% of the page still plain: not covered)", share * 100.0f);
            else say("overlay: hidden (no page of ours on the display)");
            if (last_tab >= 0 && !shots_ok) { shot_save("silo_screen_ok.ppm"); shots_ok = 1; }
            else if (last_tab < 0 && was >= 0 && shots_lost < 3) { char nm[40]; snprintf(nm, sizeof nm, "silo_screen_lost_%d.ppm", ++shots_lost); shot_save(nm); }
        }
        tc.tab = have ? tab : -1; tc.ox = ox; tc.dw = dw; tc.dh = dh; tc.covered = cov; tc.panel = u.panel;
        touch_read(&t, on_touch, &tc);
        next = n + (have ? FRAME_NS : HIDDEN_NS);
    }
    drm_close(&d);
    if (t.fd >= 0) close(t.fd);
    free(canvas);
    say("overlay: stopped");
    free(g_shot); g_shot = NULL; g_shot_w = g_shot_h = 0;
    return NULL;
}

/* Kill switch: a file "overlay.off" in the plugin folder keeps the overlay off (no plane, no screen reads, no touch
 * thread). Checked whenever the thread would start, i.e. when the first SILO instance is created. The skin underneath
 * is blank by design, so the page then shows empty; sound, Q-Links and the data wheel work as before. */
static int overlay_off(const ov_hooks_t *h) {
    const char *dir = h->dir ? h->dir() : NULL;
    if (!dir || !*dir) return 0;
    char p[1100]; snprintf(p, sizeof p, "%s/overlay.off", dir);
    return access(p, F_OK) == 0;
}
void ov_start(const ov_hooks_t *h) {
    pthread_mutex_lock(&g_mu);
    if (!g_running) {
        H = *h; g_quit = 0;
        if (overlay_off(h)) say("overlay: off (overlay.off in the plugin folder): skin only");
        else g_running = !pthread_create(&g_th, NULL, run, NULL);
    }
    pthread_mutex_unlock(&g_mu);
}
void ov_stop(void) {
    pthread_mutex_lock(&g_mu);
    if (g_running) { g_quit = 1; pthread_join(g_th, NULL); g_running = 0; }
    pthread_mutex_unlock(&g_mu);
}
#else
void ov_start(const ov_hooks_t *h) { (void)h; }
void ov_stop(void) {}
#endif
