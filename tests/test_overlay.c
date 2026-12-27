/* SILO S4: the screen's page finding, pop-ups and touch geometry (src/silo_overlay.c pure functions, src/silo_ui.c layout),
 * on display pictures built in memory like the XL's (800 x 1280 portrait: MPC's 1280-wide screen turned, our page at
 * display x 86): MPC's frame, our plain page with its three markers, then pop-ups, MPC's blur and other screens.
 * Pass: every tab (14, and high ones up to the code's last) is found with its place; a pop-up over one marker still
 * finds the page and only the pop-up's tiles (and their neighbours) are see-through; under a blur the markers are lost
 * but the page counts as covered, its pop-up see-through; another screen counts as nothing; touch and drawing agree on
 * where a page pixel is; the cards and lanes are where taps find them, and no card covers a marker.
 *   test_overlay-aarch64      exit 0 = all of that */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "silo_overlay.h"
#include "silo_ui.h"

#define FW 800
#define FH 1280
#define OX 86
static uint32_t fb[FW * FH], tmp[FW * FH];
static int fails;
static void check(const char *what, int ok) { printf("%-84s %s\n", what, ok ? "ok" : "FAIL"); fails += !ok; }
static void put(int px, int py, uint32_t c) {   /* page pixel -> display */
    int dx = OX + (OV_PAGE_H - 1) - py, dy = px;
    if (dx >= 0 && dx < FW && dy >= 0 && dy < FH) fb[dy * FW + dx] = c;
}
static void page(int tab) {
    for (int i = 0; i < FW * FH; i++) fb[i] = 0x141414;
    for (int y = 0; y < OV_PAGE_H; y++) for (int x = 0; x < OV_PAGE_W; x++) put(x, y, OV_BG);
    for (int b = 0; b < OV_MK_N; b++)
        for (int k = 0; k < OV_MK_SIZE * OV_MK_SIZE; k++) put(OV_MK_X[b] + k % OV_MK_SIZE, OV_MK_Y[b] + k / OV_MK_SIZE, ov_marker_colour(b, tab));
}
static void popup(int x0, int y0, int w, int h) {   /* an MPC pop-up drawn over the page */
    for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) put(x, y, (x + y) % 7 ? 0x30343A : 0xE0E0E0);
}
static void blur(int r) {   /* a box blur, two passes, as MPC's under some pop-ups */
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < FH; y++) for (int x = 0; x < FW; x++) {
            int s[3] = { 0 }, n = 0;
            for (int d = -r; d <= r; d++) { int xx = x + d; if (xx < 0 || xx >= FW) continue; uint32_t c = fb[y * FW + xx]; s[0] += c >> 16 & 255; s[1] += c >> 8 & 255; s[2] += c & 255; n++; }
            tmp[y * FW + x] = (uint32_t)(s[0] / n) << 16 | (uint32_t)(s[1] / n) << 8 | (uint32_t)(s[2] / n);
        }
        for (int y = 0; y < FH; y++) for (int x = 0; x < FW; x++) {
            int s[3] = { 0 }, n = 0;
            for (int d = -r; d <= r; d++) { int yy = y + d; if (yy < 0 || yy >= FH) continue; uint32_t c = tmp[yy * FW + x]; s[0] += c >> 16 & 255; s[1] += c >> 8 & 255; s[2] += c & 255; n++; }
            fb[y * FW + x] = (uint32_t)(s[0] / n) << 16 | (uint32_t)(s[1] / n) << 8 | (uint32_t)(s[2] / n);
        }
    }
}
/* the mask covers the pop-up's tiles, and nothing further than one tile from it */
static int mask_fits(const uint8_t *m, int x0, int y0, int w, int h) {
    int tx0 = x0 / OV_TILE, ty0 = y0 / OV_TILE, tx1 = (x0 + w - 1) / OV_TILE, ty1 = (y0 + h - 1) / OV_TILE;
    for (int ty = 0; ty < OV_TROWS; ty++) for (int tx = 0; tx < OV_TCOLS; tx++) {
        int in = tx >= tx0 && tx <= tx1 && ty >= ty0 && ty <= ty1, near_ = tx >= tx0 - 1 && tx <= tx1 + 1 && ty >= ty0 - 1 && ty <= ty1 + 1;
        if (in && !m[ty * OV_TCOLS + tx]) return 0;
        if (!near_ && m[ty * OV_TCOLS + tx]) return 0;
    }
    return 1;
}

int main(void) {
    static uint8_t mask[OV_TROWS * OV_TCOLS];
    char what[160];
    int ox, ok = 1;
    for (int t = 0; t < SILO_NPAGES; t++) { page(t); ox = -1; ok &= ov_find_page(fb, FW, FH, FW, &ox, SILO_NPAGES) == t && ox == OX; }
    check("each of the 14 tabs is found, at its place (no place known)", ok);
    ok = 1;
    static const int HI[] = { 14, 15, 16, 31, 100, 200, OV_NTAB - 1 };
    for (int i = 0; i < 7; i++) { page(HI[i]); ox = -1; ok &= ov_find_page(fb, FW, FH, FW, &ox, OV_NTAB) == HI[i] && ox == OX; }
    snprintf(what, sizeof what, "tabs past 14 (up to %d) are found too: no 14-tab ceiling", OV_NTAB - 1);
    check(what, ok);
    page(3); ox = OX;
    check("a tab past the plugin's count is not taken", (page(20), ox = -1, ov_find_page(fb, FW, FH, FW, &ox, SILO_NPAGES)) == -1);
    page(5); ox = -1;
    int t = ov_find_page(fb, FW, FH, FW, &ox, SILO_NPAGES);
    int n = ov_popup_mask(fb, FW, FH, FW, ox, OV_MK_TOL, mask, NULL);
    check("the plain page: nothing over it (no tile see-through)", t == 5 && n == 0);
    popup(560, 300, 300, 120);   /* covers the middle marker */
    ox = -1; t = ov_find_page(fb, FW, FH, FW, &ox, SILO_NPAGES);
    n = ov_popup_mask(fb, FW, FH, FW, ox, OV_MK_TOL, mask, NULL);
    check("a pop-up over the middle marker: the page is still found (two markers)", t == 5 && ox == OX);
    check("  its tiles are see-through, nothing further than a tile from it", n > 0 && mask_fits(mask, 560, 300, 300, 120));
    int cn = 0; float sh;
    page(5); blur(3); ox = OX;
    t = ov_find_page(fb, FW, FH, FW, &ox, SILO_NPAGES);
    int cov = ov_covered(fb, FW, FH, FW, OX, mask, &cn, &sh);
    check("MPC's blur: the markers are lost", t == -1);
    check("  but the page counts as covered, with nothing see-through", cov && cn == 0);
    page(5); popup(400, 200, 420, 200); blur(3);
    cov = ov_covered(fb, FW, FH, FW, OX, mask, &cn, &sh);
    check("blur and a pop-up: covered, the pop-up's tiles see-through and no others", cov && cn > 0 && mask_fits(mask, 396, 196, 428, 208));
    page(5); popup(0, 0, 1280, 628);
    check("a full-screen MPC page over ours: not covered", !ov_covered(fb, FW, FH, FW, OX, mask, &cn, &sh));
    ok = 1;
    for (int g = 0; g <= 255 && ok; g++) {   /* MPC's screens are greys: none, from black to white, passes for our page */
        for (int i = 0; i < FW * FH; i++) fb[i] = (uint32_t)g * 0x010101u;
        ox = -1; ok &= ov_find_page(fb, FW, FH, FW, &ox, SILO_NPAGES) == -1 && !ov_covered(fb, FW, FH, FW, OX, mask, &cn, &sh);
    }
    check("another MPC screen (any plain grey): no page, not covered", ok);

    /* touch and drawing agree: a page pixel turned onto the plane buffer, then touched there, is the same pixel */
    static uint32_t pg[OV_PAGE_W * OV_PAGE_H], pl[OV_PAGE_W * 640];
    for (int i = 0; i < OV_PAGE_W * OV_PAGE_H; i++) pg[i] = (uint32_t)i;
    ov_turn_copy(pg, pl, 640);
    ok = 1;
    static const int PTS[][2] = { { 0, 0 }, { 1279, 0 }, { 0, 627 }, { 1279, 627 }, { 640, 300 }, { 17, 555 } };
    for (int i = 0; i < 6; i++) {
        int px = PTS[i][0], py = PTS[i][1], bx = -1, by = -1;
        for (int y = 0; y < OV_PAGE_W && bx < 0; y++) for (int x = 0; x < OV_PAGE_H; x++) if (pl[y * 640 + x] == (uint32_t)(py * OV_PAGE_W + px)) { bx = x; by = y; break; }
        int qx, qy;   /* the plane shows at display x OX: buffer pixel (bx, by) is display (OX + bx, by) */
        ok &= bx >= 0 && ov_touch_to_page(OX + bx, by, OX, &qx, &qy) && qx == px && qy == py;
    }
    check("a page pixel drawn and the touch on it are the same pixel (corners, middle)", ok);

    /* layout: cards and lanes where taps find them; no card over a marker */
    ok = 1; int over = 0;
    for (int pgi = 0; pgi < SILO_NPAGES; pgi++) {
        ui_card_t c[16]; int nc = ui_cards(pgi, c);
        for (int i = 0; i < nc; i++) {
            ok &= ui_card_hit(pgi, c[i].x + c[i].w / 2, c[i].y + c[i].h / 2, 1.0f) == c[i].param && ui_card_hit(pgi, c[i].x + 2, c[i].y + 2, 0.5f) == -1;
            for (int b = 0; b < OV_MK_N; b++) over |= OV_MK_X[b] < c[i].x + c[i].w && c[i].x < OV_MK_X[b] + OV_MK_SIZE && OV_MK_Y[b] < c[i].y + c[i].h && c[i].y < OV_MK_Y[b] + OV_MK_SIZE;
        }
    }
    check("a tap in a card finds its parameter when the panel is up, none while it slides", ok);
    check("no card covers a marker", !over);
    float pos; int L;
    ok = 1;
    for (int k = 0; k < 4; k++) {
        int x, y, w, h; ui_lane_rect(k, 0.0f, &x, &y, &w, &h);
        L = ui_lane_hit(x + w / 4, y + h / 2, 0.0f, &pos); ok &= L == k && pos > 0.24f && pos < 0.26f;
        ui_lane_rect(k, 1.0f, &x, &y, &w, &h);
        L = ui_lane_hit(x + w - 1, y + 1, 1.0f, &pos); ok &= L == k && pos > 0.999f && y + h <= 316;
    }
    check("lanes: a tap gives its lane and the position under the finger (panel down and up)", ok);
    check("  the open panel's cards are below the lanes", ui_lane_hit(200, 400, 1.0f, &pos) == -1 && ui_card_hit(0, 200, 400, 1.0f) >= 0);
    printf("%s\n", fails ? "SOME CHECKS FAILED" : "all checks pass");
    return fails ? 1 : 0;
}
