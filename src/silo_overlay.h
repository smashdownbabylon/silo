/* SILO: its own screen on the MPC XL, drawn on a spare DRM overlay plane above MPC's picture. From MDR Resynth 0.7.1's
 * overlay (helmz.stu), with a tab code that has room for many tabs, the
 * "covered" state of SILO v0.15.1 and touch on the lanes. Copyright (c) 2026 helmz.stu, MIT License.
 *
 * How it works:
 * - The skin underneath draws nothing but a plain background (OV_BG) and small marker blocks (tools/skin_post.py);
 *   its controls are invisible touch areas under the cards. Every frame the overlay thread reads MPC's scanout picture
 *   back (read only): the top-left marker and at least one other tell it that one of our pages is on the display, which
 *   tab and where. Anything MPC draws over the page (a pop-up) is whatever differs from the plain background: those
 *   tiles are left transparent, so MPC's pop-up shows through.
 * - Covered: under some pop-ups MPC blurs its whole screen, which smears the markers. A page shown a moment ago then
 *   still counts as ours while most of the page area is still the plain background (a blur keeps a plain area plain);
 *   the tiles where MPC draws something are see-through, and touch rests.
 * - The tab: block 0's blue carries tab % 16, blocks 1 and 2's blue carry tab / 16 (OV_NTAB tabs).
 * - The page is drawn (silo_ui.c) into a private canvas, then copied, turned to the display's orientation, into the
 *   plane's own buffer. The plane is committed only when it is shown, moved or hidden.
 * - Touch is read from the touchscreen's event device without grabbing it (MPC still gets every touch) and handed to the
 *   screen glue (silo_screen.c) in page pixels: lanes, cards, lists, the MOTION editor, the keyboard.
 * One overlay per process: with several SILO instances it shows the one last created or edited.
 *
 * The functions above the thread are pure (no device access) so they are tested offline (tests/test_overlay.c). */
#pragma once
#include <stdint.h>

#define OV_PAGE_W 1280
#define OV_PAGE_H 628

/* the marker blocks (skin_post.py writes the same values, from build/ui_cards.json) */
#define OV_MK_SIZE 4
#define OV_MK_N 3
static const int OV_MK_X[OV_MK_N] = { 0, 1276, 638 };
static const int OV_MK_Y[OV_MK_N] = { 0, 624, 342 };
#define OV_MK0_RG 0xC42E00u
#define OV_MK1_RG 0x1EC400u
#define OV_MK2_RG 0x9A1E00u
#define OV_MK_B0 0x40       /* blue of digit 0 */
#define OV_MK_STEP 8        /* blue per digit step: wider than twice the tolerance */
#define OV_MK_LO 16         /* tabs per low digit */
#define OV_NTAB (OV_MK_LO * 23)   /* 0x40 + 22 * 8 = 0xF0 */
#define OV_MK_TOL 3
#define OV_BG 0x182838u     /* the skin's page colour: a dark blue whose red and blue differ by more than 2 x OV_COV_TOL, so no grey
                             * (MPC's own screens) is ever taken for it, even when covered */
/* the pop-up mask: tiles of OV_TILE px over the page */
#define OV_TILE 16
#define OV_TCOLS (OV_PAGE_W / OV_TILE)
#define OV_TROWS ((OV_PAGE_H + OV_TILE - 1) / OV_TILE)
/* covered (under MPC's blur) */
#define OV_COV_TOL 14       /* per channel: a blur of a plain area stays within this */
_Static_assert(((OV_BG & 255) - (OV_BG >> 16)) > 2 * OV_COV_TOL, "no grey is near the page colour");
#define OV_COV_MATCH 0.70f  /* share of the looks that must still be the plain background */
#define OV_COV_EDGE 10      /* px of the page's edge not looked at (MPC's border blurs into it) */

/* The display: MPC's 1280-wide landscape screen turned 90 degrees clockwise onto a portrait display (MPC XL). Page pixel
 * (px, py) is display pixel (ox + 627 - py, px): ox = the display column of the page's bottom edge. */

uint32_t ov_marker_colour(int block, int tab);
/* the tab shown in a display picture (XRGB, pitch in pixels), -1 if none. *ox: last known position, updated when the
 * page is found elsewhere (pass -1 when unknown). */
int ov_find_page(const uint32_t *fb, int w, int h, int pitch, int *ox, int ntabs);
/* the tiles where MPC draws something over our page, widened by one tile; mask[OV_TROWS * OV_TCOLS]. tol: per channel
 * (OV_MK_TOL with the markers showing, OV_COV_TOL when covered). Returns the number of tiles set; *share (if not NULL)
 * gets the share of the looks that were the plain background. */
int ov_popup_mask(const uint32_t *fb, int w, int h, int pitch, int ox, int tol, uint8_t *mask, float *share);
/* 1: with the markers gone, the page at ox is still there under a blur (ov_popup_mask with OV_COV_TOL fills mask);
 * *share: the share of the page still plain (for the log) */
int ov_covered(const uint32_t *fb, int w, int h, int pitch, int ox, uint8_t *mask, int *nmask, float *share);
/* clear the masked tiles of a page canvas to transparent */
void ov_apply_mask(uint32_t *page, const uint8_t *mask);
/* copy the page (OV_PAGE_W x OV_PAGE_H, row-major) into the plane buffer (OV_PAGE_H wide, OV_PAGE_W tall), turned */
void ov_turn_copy(const uint32_t *page, uint32_t *dst, int dst_pitch);
/* a touch, already scaled to display pixels, to page pixels; returns 1 inside the page */
int ov_touch_to_page(int dx, int dy, int ox, int *px, int *py);

/* ---- the thread (Linux only; elsewhere these do nothing) ---- */
enum { OV_T_DOWN, OV_T_MOVE, OV_T_UP };
typedef struct {
    /* fill the screen's view (a silo_view_t) from the instance to show; 0 = nothing to show */
    int (*snapshot)(void *view);
    /* the first finger, in page pixels: kind OV_T_DOWN / MOVE / UP; in = inside the page (a finger going down
     * outside it, or while MPC covers the page, is not reported) */
    void (*touch)(int kind, int x, int y, int in);
    void (*log)(const char *msg);
    /* the plugin's folder (overlay.off, diagnostic pictures), or NULL */
    const char *(*dir)(void);
} ov_hooks_t;
void ov_start(const ov_hooks_t *h);   /* idempotent */
void ov_stop(void);
