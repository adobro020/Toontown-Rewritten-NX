// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the drawn login screen (ui_art.h, ADR 0031).
//
// Shapes are outlines of lines and quadratic curves, rasterised with smooth
// edges by stb_truetype's own rasteriser (the one that draws the text), then
// blended into the canvas in a solid colour or a vertical gradient. Every
// outline is turned to wind the same way before it is filled, so shapes
// added to one fill add up; holes wind the other way and cut.
//
// The scene is drawn here from shapes, in the layout of a launcher window
// (a news board on the left, a television and a login panel on the right),
// at the owner's request (ADR 0031). No picture, logo, character or font of
// anyone else's is in it: plain shapes and colours, the bundled font.
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <stdlib.h>
#include <string.h>
#include "third_party/stb/stb_truetype.h"
#include "ui_art.h"

#define VERTS 8192
#define CONTOUR 512

static tk_canvas *cv;
static float scale = 1.0f;
static stbtt_vertex verts[VERTS];
static int nverts;

// The contour being built: points and, for curves, their control points.
static struct {
    int x, y, cx, cy, curve;
} pts[CONTOUR];
static int npts, hole_next;

static uint32_t rgb(unsigned r, unsigned g, unsigned b) { return tk_rgb(r, g, b); }

static void put(unsigned char type, int x, int y, int cx, int cy)
{
    if (nverts >= VERTS)
        return;
    memset(&verts[nverts], 0, sizeof(verts[0]));
    verts[nverts].type = type;
    verts[nverts].x = (stbtt_vertex_type)x;
    verts[nverts].y = (stbtt_vertex_type)y;
    verts[nverts].cx = (stbtt_vertex_type)cx;
    verts[nverts].cy = (stbtt_vertex_type)cy;
    nverts++;
}

// Ends the contour: wound clockwise on screen (positive area with y down),
// or the other way for a hole.
static void close_contour(void)
{
    long long area = 0;
    int reverse;

    if (npts < 3) {
        npts = 0;
        hole_next = 0;
        return;
    }
    for (int i = 0; i < npts; i++) {
        int j = (i + 1) % npts;
        area += (long long)pts[i].x * pts[j].y - (long long)pts[j].x * pts[i].y;
    }
    reverse = hole_next ? area > 0 : area < 0;
    if (!reverse) {
        put(STBTT_vmove, pts[0].x, pts[0].y, 0, 0);
        for (int i = 1; i < npts; i++)
            put(pts[i].curve ? STBTT_vcurve : STBTT_vline, pts[i].x, pts[i].y, pts[i].cx, pts[i].cy);
        // Back to the start, so the closing edge is explicit.
        put(STBTT_vline, pts[0].x, pts[0].y, 0, 0);
    } else {
        // The same path backwards: segment i (from point i-1 to i, with
        // point i's control) becomes from i to i-1 with that control.
        put(STBTT_vmove, pts[npts - 1].x, pts[npts - 1].y, 0, 0);
        for (int i = npts - 1; i >= 1; i--)
            put(pts[i].curve ? STBTT_vcurve : STBTT_vline, pts[i - 1].x, pts[i - 1].y, pts[i].cx, pts[i].cy);
        put(STBTT_vline, pts[npts - 1].x, pts[npts - 1].y, 0, 0);
    }
    npts = 0;
    hole_next = 0;
}

void art_begin(tk_canvas *c, int scale_num, int scale_den)
{
    cv = c;
    scale = (float)scale_num / (float)scale_den;
    nverts = npts = hole_next = 0;
}

void art_move(int x, int y)
{
    close_contour();
    pts[0].x = x;
    pts[0].y = y;
    pts[0].curve = 0;
    npts = 1;
}

void art_line(int x, int y)
{
    if (npts >= CONTOUR)
        return;
    pts[npts].x = x;
    pts[npts].y = y;
    pts[npts].curve = 0;
    npts++;
}

void art_quad(int cx, int cy, int x, int y)
{
    if (npts >= CONTOUR)
        return;
    pts[npts].x = x;
    pts[npts].y = y;
    pts[npts].cx = cx;
    pts[npts].cy = cy;
    pts[npts].curve = 1;
    npts++;
}

void art_rrect(int x, int y, int w, int h, int r, int hole)
{
    if (r * 2 > w)
        r = w / 2;
    if (r * 2 > h)
        r = h / 2;
    art_move(x + r, y);
    hole_next = hole;
    art_line(x + w - r, y);
    art_quad(x + w, y, x + w, y + r);
    art_line(x + w, y + h - r);
    art_quad(x + w, y + h, x + w - r, y + h);
    art_line(x + r, y + h);
    art_quad(x, y + h, x, y + h - r);
    art_line(x, y + r);
    art_quad(x, y, x + r, y);
    close_contour();
}

void art_ellipse(int cx, int cy, int rx, int ry, int hole)
{
    // Sixteen quadratic arcs: within a fraction of a pixel of a circle at
    // these sizes. The control points lie on the tangents, 1/cos(pi/16) out.
    const double k = 1.0 / cos(M_PI / 16.0);

    art_move(cx + rx, cy);
    hole_next = hole;
    for (int i = 1; i <= 16; i++) {
        double a = M_PI * i / 8.0, m = M_PI * (2 * i - 1) / 16.0;
        art_quad(cx + (int)lround(rx * k * cos(m)), cy + (int)lround(ry * k * sin(m)),
                 cx + (int)lround(rx * cos(a)), cy + (int)lround(ry * sin(a)));
    }
    close_contour();
}

void art_poly(const int *xy, int n)
{
    if (n < 3)
        return;
    art_move(xy[0], xy[1]);
    for (int i = 1; i < n; i++)
        art_line(xy[2 * i], xy[2 * i + 1]);
    close_contour();
}

void art_stroke(const int *xy, int n, int w)
{
    int r = w / 2 > 0 ? w / 2 : 1;

    for (int i = 0; i + 1 < n; i++) {
        double dx = xy[2 * i + 2] - xy[2 * i], dy = xy[2 * i + 3] - xy[2 * i + 1];
        double len = sqrt(dx * dx + dy * dy);
        if (len < 0.5)
            continue;
        int nx = (int)lround(-dy / len * r), ny = (int)lround(dx / len * r);
        int q[8] = { xy[2 * i] + nx, xy[2 * i + 1] + ny, xy[2 * i + 2] + nx, xy[2 * i + 3] + ny,
                     xy[2 * i + 2] - nx, xy[2 * i + 3] - ny, xy[2 * i] - nx, xy[2 * i + 1] - ny };
        art_poly(q, 4);
    }
    for (int i = 0; i < n; i++)
        art_ellipse(xy[2 * i], xy[2 * i + 1], r, r, 0);
}

void art_gear(int cx, int cy, int r, int teeth, int hole_r)
{
    int inner = r * 4 / 5;

    art_move(cx + r, cy);
    for (int t = 0; t < teeth; t++) {
        double a0 = 2 * M_PI * t / teeth, step = 2 * M_PI / teeth;
        double a[4] = { a0 + step * 0.10, a0 + step * 0.40, a0 + step * 0.60, a0 + step * 0.90 };
        int rr[4] = { r, inner, inner, r };
        for (int k = 0; k < 4; k++) {
            int x = cx + (int)lround(rr[k] * cos(a[k])), y = cy + (int)lround(rr[k] * sin(a[k]));
            if (t == 0 && k == 0)
                art_move(x, y);
            else
                art_line(x, y);
        }
    }
    close_contour();
    if (hole_r > 0)
        art_ellipse(cx, cy, hole_r, hole_r, 1);
}

static inline uint32_t blend(uint32_t dst, uint32_t src, unsigned a)
{
    unsigned na = 255 - a;
    unsigned r = ((dst & 0xFF) * na + (src & 0xFF) * a + 127) / 255;
    unsigned g = ((dst >> 8 & 0xFF) * na + (src >> 8 & 0xFF) * a + 127) / 255;
    unsigned b = ((dst >> 16 & 0xFF) * na + (src >> 16 & 0xFF) * a + 127) / 255;

    return 0xFF000000u | b << 16 | g << 8 | r;
}

static uint32_t mix(uint32_t a, uint32_t b, unsigned t)   // t 0..256
{
    unsigned r = ((a & 0xFF) * (256 - t) + (b & 0xFF) * t) >> 8;
    unsigned g = ((a >> 8 & 0xFF) * (256 - t) + (b >> 8 & 0xFF) * t) >> 8;
    unsigned bl = ((a >> 16 & 0xFF) * (256 - t) + (b >> 16 & 0xFF) * t) >> 8;

    return 0xFF000000u | bl << 16 | g << 8 | r;
}

void art_fill(uint32_t top, uint32_t bottom, int y0, int y1, unsigned alpha)
{
    int minx = 1 << 30, miny = 1 << 30, maxx = -(1 << 30), maxy = -(1 << 30);
    int bx, by, bw, bh;
    unsigned char *mask;

    close_contour();
    if (!cv || !nverts || !alpha) {
        nverts = 0;
        return;
    }
    for (int i = 0; i < nverts; i++) {
        int xs[2] = { verts[i].x, verts[i].cx }, ys[2] = { verts[i].y, verts[i].cy };
        for (int k = 0; k < (verts[i].type == STBTT_vcurve ? 2 : 1); k++) {
            minx = xs[k] < minx ? xs[k] : minx;
            maxx = xs[k] > maxx ? xs[k] : maxx;
            miny = ys[k] < miny ? ys[k] : miny;
            maxy = ys[k] > maxy ? ys[k] : maxy;
        }
    }
    bx = (int)floorf((float)minx * scale) - 1;
    by = (int)floorf((float)miny * scale) - 1;
    bw = (int)ceilf((float)maxx * scale) + 2 - bx;
    bh = (int)ceilf((float)maxy * scale) + 2 - by;
    mask = bw > 0 && bh > 0 ? calloc((size_t)bw * (size_t)bh, 1) : NULL;
    if (!mask) {
        nverts = 0;
        return;
    }
    stbtt__bitmap bm = { bw, bh, bw, mask };
    stbtt_Rasterize(&bm, 0.35f, verts, nverts, scale, scale, 0, 0, bx, by, 0, NULL);
    int ys = by > cv->cy0 ? by : cv->cy0, ye = by + bh < cv->cy1 ? by + bh : cv->cy1;
    int xs = bx > cv->cx0 ? bx : cv->cx0, xe = bx + bw < cv->cx1 ? bx + bw : cv->cx1;
    int gy0 = (int)lroundf((float)y0 * scale), gy1 = (int)lroundf((float)y1 * scale);
    for (int y = ys; y < ye; y++) {
        unsigned t = 0;
        if (gy1 > gy0)
            t = y <= gy0 ? 0 : y >= gy1 ? 256 : (unsigned)((y - gy0) * 256 / (gy1 - gy0));
        uint32_t col = top == bottom ? top : mix(top, bottom, t);
        const unsigned char *m = mask + (size_t)(y - by) * (size_t)bw;
        uint32_t *row = cv->px + (size_t)y * (size_t)cv->w;
        for (int x = xs; x < xe; x++) {
            unsigned a = m[x - bx];
            if (!a)
                continue;
            a = a * alpha / 255;
            row[x] = a >= 255 ? col : blend(row[x], col, a);
        }
    }
    free(mask);
    nverts = 0;
}

void art_solid(uint32_t color)
{
    art_fill(color, color, 0, 0, 255);
}

// ---- the scene ------------------------------------------------------------------
static tk_canvas scene;

// Quadratic curve from a to b, bent towards c, as n+1 points for a stroke.
static int curve_pts(int *out, int ax, int ay, int cx, int cy, int bx, int by, int n)
{
    for (int i = 0; i <= n; i++) {
        double t = (double)i / n, u = 1 - t;
        out[2 * i] = (int)lround(u * u * ax + 2 * u * t * cx + t * t * bx);
        out[2 * i + 1] = (int)lround(u * u * ay + 2 * u * t * cy + t * t * by);
    }
    return n + 1;
}

static void wall(void)
{
    art_rrect(0, 0, 1920, 640, 0, 0);
    art_fill(rgb(0x3e, 0x37, 0x4f), rgb(0x2a, 0x25, 0x36), 0, 640, 255);
    // Pipes and cabinets in the dark: shapes a shade off the wall.
    art_rrect(0, 236, 1920, 30, 0, 0);
    art_rrect(0, 286, 1920, 12, 0, 0);
    art_rrect(940, 0, 34, 640, 0, 0);
    art_fill(rgb(0x33, 0x2d, 0x42), rgb(0x2c, 0x27, 0x39), 0, 640, 255);
    art_rrect(60, 330, 250, 300, 10, 0);
    art_rrect(860, 380, 170, 250, 10, 0);
    art_rrect(1820, 300, 100, 330, 10, 0);
    art_fill(rgb(0x2b, 0x26, 0x38), rgb(0x22, 0x1e, 0x2c), 330, 640, 255);
    for (int i = 0; i < 4; i++)
        art_ellipse(100 + i * 56, 380, 16, 16, 0);
    art_ellipse(945, 440, 26, 26, 0);
    art_fill(rgb(0x45, 0x3e, 0x58), rgb(0x45, 0x3e, 0x58), 0, 0, 255);
}

static void floor_tiles(void)
{
    static const int rows[] = { 620, 652, 692, 742, 806, 886, 986, 1110 };
    const int vx = 960, vy = 260, base = 1110;

    art_rrect(0, 620, 1920, 460, 0, 0);
    art_fill(rgb(0x92, 0x92, 0x9b), rgb(0x7a, 0x7a, 0x84), 620, 1080, 255);
    for (int r = 0; r + 1 < (int)(sizeof(rows) / sizeof(rows[0])); r++)
        for (int k = -9; k < 9; k++) {
            if (((r + k) & 1) == 0)
                continue;
            int xb0 = vx + k * 240, xb1 = vx + (k + 1) * 240;
            int ya = rows[r], yb = rows[r + 1];
            int q[8] = {
                vx + (xb0 - vx) * (ya - vy) / (base - vy), ya,
                vx + (xb1 - vx) * (ya - vy) / (base - vy), ya,
                vx + (xb1 - vx) * (yb - vy) / (base - vy), yb,
                vx + (xb0 - vx) * (yb - vy) / (base - vy), yb,
            };
            art_poly(q, 4);
        }
    art_fill(rgb(0x6c, 0x6c, 0x76), rgb(0x5e, 0x5e, 0x68), 620, 1080, 255);
    // Where the wall meets the floor.
    art_rrect(0, 620, 1920, 40, 0, 0);
    art_fill(rgb(0x1e, 0x1b, 0x26), rgb(0x1e, 0x1b, 0x26), 0, 0, 90);
}

static void floor_things(void)
{
    int p[64];
    int n;

    // Papers.
    static const int paper[][8] = {
        { 420, 1000, 552, 978, 568, 1036, 438, 1058 },
        { 690, 1004, 800, 1026, 786, 1072, 676, 1052 },
        { 120, 1018, 220, 1000, 236, 1046, 136, 1064 },
        { 860, 960, 930, 952, 936, 990, 866, 998 },
    };
    for (size_t i = 0; i < sizeof(paper) / sizeof(paper[0]); i++)
        art_poly(paper[i], 4);
    art_fill(rgb(0xee, 0xee, 0xf0), rgb(0xd6, 0xd6, 0xda), 950, 1070, 255);
    // Gears on the floor.
    art_gear(470, 930, 74, 10, 24);
    art_gear(585, 965, 48, 8, 14);
    art_fill(rgb(0x6a, 0x6a, 0x72), rgb(0x6a, 0x6a, 0x72), 0, 0, 255);
    art_gear(466, 924, 70, 10, 24);
    art_gear(582, 960, 45, 8, 14);
    art_fill(rgb(0xb8, 0xb8, 0xc0), rgb(0x8c, 0x8c, 0x95), 850, 1010, 255);
    // Cables across the floor, from the board to the machine.
    n = curve_pts(p, 230, 880, 60, 1060, 380, 1040, 12);
    art_stroke(p, n, 9);
    n = curve_pts(p, 380, 1040, 760, 1020, 1060, 980, 14);
    art_stroke(p, n, 9);
    n = curve_pts(p, 300, 1000, 600, 870, 980, 940, 14);
    art_stroke(p, n, 7);
    art_fill(rgb(0x14, 0x12, 0x18), rgb(0x14, 0x12, 0x18), 0, 0, 255);
}

static void board(void)
{
    int legs[][4] = { { 250, 800, 210, 1012 }, { 770, 800, 812, 1012 } };

    for (int i = 0; i < 2; i++)
        art_stroke(legs[i], 2, 24);
    int bar[4] = { 236, 930, 788, 930 };
    art_stroke(bar, 2, 14);
    art_fill(rgb(0x6e, 0x45, 0x1f), rgb(0x4a, 0x2c, 0x12), 800, 1012, 255);
    // The frame, the board, the chalk tray.
    art_rrect(146, 136, 728, 708, 16, 0);
    art_fill(rgb(0x3b, 0x22, 0x0c), rgb(0x3b, 0x22, 0x0c), 0, 0, 255);
    art_rrect(150, 140, 720, 700, 14, 0);
    art_fill(rgb(0x9a, 0x64, 0x30), rgb(0x5e, 0x38, 0x17), 140, 840, 255);
    art_rrect(176, 166, 668, 648, 6, 0);
    art_fill(rgb(0x22, 0x3a, 0x2c), rgb(0x22, 0x3a, 0x2c), 0, 0, 255);
    art_rrect(180, 170, 660, 640, 6, 0);
    art_fill(rgb(0x45, 0x70, 0x57), rgb(0x2b, 0x4a, 0x3a), 170, 810, 255);
    // Chalk dust where it was wiped.
    art_ellipse(330, 700, 140, 40, 0);
    art_ellipse(660, 300, 120, 50, 0);
    art_fill(rgb(0xff, 0xff, 0xff), rgb(0xff, 0xff, 0xff), 0, 0, 12);
    art_rrect(166, 832, 688, 24, 8, 0);
    art_fill(rgb(0x7a, 0x4c, 0x22), rgb(0x55, 0x33, 0x15), 832, 856, 255);
    art_rrect(300, 820, 46, 14, 6, 0);
    art_rrect(360, 823, 30, 11, 5, 0);
    art_fill(rgb(0xf4, 0xf4, 0xee), rgb(0xf4, 0xf4, 0xee), 0, 0, 255);
    // A note pinned to the corner, with a clip.
    int shadow[8] = { 100, 752, 220, 728, 240, 836, 120, 860 };
    art_poly(shadow, 4);
    art_fill(rgb(0, 0, 0), rgb(0, 0, 0), 0, 0, 70);
    int note[8] = { 92, 742, 212, 718, 232, 826, 112, 850 };
    art_poly(note, 4);
    art_fill(rgb(0xff, 0xf3, 0xb0), rgb(0xf4, 0xdd, 0x86), 718, 850, 255);
    int clip[12] = { 150, 760, 146, 712, 166, 708, 172, 772, 160, 774, 156, 730 };
    art_stroke(clip, 6, 6);
    art_fill(rgb(0x9c, 0xa4, 0xb0), rgb(0x9c, 0xa4, 0xb0), 0, 0, 255);
}

static void television(void)
{
    int p[64], n;

    // An arm from the set's side to a ball on a stalk.
    int arm[8] = { 1012, 230, 960, 160, 908, 214, 880, 190 };
    art_stroke(arm, 4, 12);
    art_fill(rgb(0xb4, 0xb4, 0xbc), rgb(0x8a, 0x8a, 0x92), 150, 240, 255);
    art_ellipse(876, 188, 22, 22, 0);
    art_fill(rgb(0xf0, 0xf0, 0xf4), rgb(0xa8, 0xa8, 0xb0), 166, 210, 255);
    // The cabinet.
    art_rrect(994, 114, 812, 532, 46, 0);
    art_fill(rgb(0x3a, 0x1f, 0x08), rgb(0x3a, 0x1f, 0x08), 0, 0, 255);
    art_rrect(1000, 120, 800, 520, 40, 0);
    art_fill(rgb(0xb4, 0x71, 0x33), rgb(0x70, 0x3e, 0x17), 120, 640, 255);
    art_rrect(1024, 130, 752, 26, 13, 0);
    art_fill(rgb(0xff, 0xe0, 0xb0), rgb(0xff, 0xe0, 0xb0), 0, 0, 60);
    // The bezel around the glass.
    art_rrect(1034, 154, 572, 452, 34, 0);
    art_fill(rgb(0x55, 0x55, 0x5c), rgb(0x55, 0x55, 0x5c), 0, 0, 255);
    art_rrect(1040, 160, 560, 440, 30, 0);
    art_fill(rgb(0xe6, 0xe6, 0xea), rgb(0x98, 0x98, 0xa0), 160, 600, 255);
    art_rrect(1062, 182, 516, 396, 46, 0);
    art_fill(rgb(0x2c, 0x2c, 0x32), rgb(0x2c, 0x2c, 0x32), 0, 0, 255);
    // The glass: dark green, lines across it, a glare.
    art_rrect(1068, 188, 504, 384, 42, 0);
    art_fill(rgb(0x22, 0x44, 0x1d), rgb(0x0c, 0x20, 0x0b), 188, 572, 255);
    for (int y = 214; y < 548; y += 8)
        art_rrect(1086, y, 468, 2, 0, 0);
    art_fill(rgb(0x3c, 0x78, 0x34), rgb(0x3c, 0x78, 0x34), 0, 0, 40);
    int glare[6] = { 1094, 204, 1290, 204, 1094, 360 };
    art_poly(glare, 3);
    art_fill(rgb(0xff, 0xff, 0xff), rgb(0xff, 0xff, 0xff), 0, 0, 18);
    // The side panel: a small trace screen, a speaker, two knobs, a slider.
    art_rrect(1620, 184, 152, 86, 10, 0);
    art_fill(rgb(0x16, 0x16, 0x16), rgb(0x16, 0x16, 0x16), 0, 0, 255);
    art_rrect(1628, 192, 136, 70, 5, 0);
    art_fill(rgb(0x0c, 0x34, 0x10), rgb(0x0c, 0x34, 0x10), 0, 0, 255);
    static const int trace[] = { 1636, 230, 1650, 214, 1662, 246, 1676, 204, 1690, 240, 1704, 218,
                                 1718, 236, 1732, 208, 1746, 232, 1756, 226 };
    art_stroke(trace, 10, 4);
    art_fill(rgb(0x55, 0xff, 0x62), rgb(0x55, 0xff, 0x62), 0, 0, 255);
    for (int r = 0; r < 6; r++)
        for (int k = 0; k < 3; k++)
            art_ellipse(1656 + k * 38, 304 + r * 30, 10, 10, 0);
    art_fill(rgb(0x7a, 0x14, 0x0c), rgb(0x7a, 0x14, 0x0c), 0, 0, 255);
    for (int r = 0; r < 6; r++)
        for (int k = 0; k < 3; k++)
            art_ellipse(1655 + k * 38, 302 + r * 30, 8, 8, 0);
    art_fill(rgb(0xf0, 0x40, 0x2c), rgb(0xc8, 0x26, 0x18), 290, 460, 255);
    for (int i = 0; i < 2; i++)
        art_ellipse(1670, 518 + i * 72, 28, 28, 0);
    art_fill(rgb(0x4a, 0x28, 0x0c), rgb(0x4a, 0x28, 0x0c), 0, 0, 255);
    for (int i = 0; i < 2; i++)
        art_ellipse(1667, 514 + i * 72, 26, 26, 0);
    art_fill(rgb(0xff, 0xff, 0xff), rgb(0xcc, 0xcc, 0xd2), 488, 612, 255);
    art_rrect(1730, 486, 16, 126, 8, 0);
    art_fill(rgb(0x30, 0x1c, 0x0a), rgb(0x30, 0x1c, 0x0a), 0, 0, 255);
    art_rrect(1722, 520, 32, 16, 6, 0);
    art_fill(rgb(0x2c, 0x2c, 0x30), rgb(0x2c, 0x2c, 0x30), 0, 0, 255);
    // A bulb on top.
    art_rrect(1748, 146, 64, 44, 8, 0);
    art_fill(rgb(0xb0, 0xb0, 0xb8), rgb(0x78, 0x78, 0x80), 146, 190, 255);
    for (int i = 0; i < 3; i++)
        art_rrect(1748, 154 + i * 11, 64, 3, 0, 0);
    art_fill(rgb(0x5a, 0x5a, 0x62), rgb(0x5a, 0x5a, 0x62), 0, 0, 255);
    art_ellipse(1780, 92, 66, 74, 0);
    art_fill(rgb(0xff, 0xf6, 0x9a), rgb(0xff, 0xff, 0xff), 0, 0, 60);
    art_ellipse(1780, 92, 60, 68, 0);
    art_fill(rgb(0xff, 0xfb, 0xb8), rgb(0xf0, 0xcc, 0x14), 24, 160, 255);
    int posts[2][4] = { { 1768, 146, 1768, 104 }, { 1792, 146, 1792, 104 } };
    art_stroke(posts[0], 2, 5);
    art_stroke(posts[1], 2, 5);
    n = curve_pts(p, 1768, 104, 1780, 66, 1792, 104, 10);
    art_stroke(p, n, 6);
    art_fill(rgb(0xd8, 0x96, 0x10), rgb(0xd8, 0x96, 0x10), 0, 0, 255);
    // Rivets under the glass.
    for (int i = 0; i < 3; i++)
        art_ellipse(1560 + i * 70, 624, 12, 12, 0);
    art_fill(rgb(0xee, 0xee, 0xf2), rgb(0x9a, 0x9a, 0xa2), 612, 636, 255);
}

static void machine(void)
{
    int p[64], n;

    // A gear behind the stand.
    art_gear(1490, 1000, 86, 12, 30);
    art_fill(rgb(0xc8, 0x74, 0x24), rgb(0x8c, 0x4a, 0x12), 914, 1086, 255);
    // The stand under the login panel.
    art_rrect(1080, 956, 640, 98, 12, 0);
    art_fill(rgb(0xb4, 0xb4, 0xbc), rgb(0x76, 0x76, 0x80), 956, 1054, 255);
    for (int i = 0; i < 11; i++)
        art_ellipse(1110 + i * 58, 1022, 8, 8, 0);
    art_fill(rgb(0x50, 0x50, 0x58), rgb(0x50, 0x50, 0x58), 0, 0, 255);
    art_rrect(1100, 972, 360, 30, 6, 0);
    art_fill(rgb(0x8a, 0x8a, 0x94), rgb(0x8a, 0x8a, 0x94), 0, 0, 255);
    // The panel: a slab under the set.
    int slab[8] = { 1036, 650, 1804, 650, 1790, 960, 1050, 960 };
    art_poly(slab, 4);
    art_fill(rgb(0x18, 0x19, 0x1d), rgb(0x18, 0x19, 0x1d), 0, 0, 255);
    int slab2[8] = { 1042, 656, 1798, 656, 1784, 954, 1056, 954 };
    art_poly(slab2, 4);
    art_fill(rgb(0x3e, 0x41, 0x49), rgb(0x24, 0x26, 0x2c), 656, 954, 255);
    int edge[4] = { 1046, 660, 1794, 660 };
    art_stroke(edge, 2, 4);
    art_fill(rgb(0x66, 0x6a, 0x74), rgb(0x66, 0x6a, 0x74), 0, 0, 255);
    // A paper roll coming out of the machine.
    int roll[8] = { 1560, 962, 1872, 930, 1900, 1050, 1590, 1074 };
    art_poly(roll, 4);
    art_fill(rgb(0xf6, 0xea, 0xbe), rgb(0xe4, 0xd2, 0x96), 930, 1074, 255);
    for (int i = 1; i < 6; i++) {
        int g[4] = { 1560 + i * 52, 962 - i * 5, 1590 + i * 52, 1074 - i * 4 };
        art_stroke(g, 2, 2);
    }
    for (int i = 1; i < 4; i++) {
        int g[4] = { 1564 + i * 7, 962 + i * 28, 1876 + i * 7, 930 + i * 30 };
        art_stroke(g, 2, 2);
    }
    art_fill(rgb(0xc8, 0xb0, 0x70), rgb(0xc8, 0xb0, 0x70), 0, 0, 120);
    n = 0;
    for (int i = 0; i < 12; i++) {
        p[2 * n] = 1590 + i * 24;
        p[2 * n + 1] = 1008 - i * 2 + ((i & 1) ? -22 : 18);
        n++;
    }
    art_stroke(p, n, 4);
    art_fill(rgb(0x9c, 0x7c, 0x3a), rgb(0x9c, 0x7c, 0x3a), 0, 0, 255);
    art_rrect(1548, 944, 340, 30, 15, 0);
    art_fill(rgb(0xd8, 0xd8, 0xde), rgb(0x9a, 0x9a, 0xa2), 944, 974, 255);
}

static void gold_frame(void)
{
    art_rrect(0, 0, 1920, 1080, 0, 0);
    art_rrect(34, 34, 1852, 1012, 46, 1);
    art_fill(rgb(0x5a, 0x3c, 0x06), rgb(0x5a, 0x3c, 0x06), 0, 0, 255);
    art_rrect(4, 4, 1912, 1072, 64, 0);
    art_rrect(30, 30, 1860, 1020, 50, 1);
    art_fill(rgb(0xff, 0xdc, 0x58), rgb(0xd6, 0x98, 0x1a), 0, 1080, 255);
    art_rrect(10, 10, 1900, 20, 10, 0);
    art_fill(rgb(0xff, 0xf6, 0xc8), rgb(0xff, 0xf6, 0xc8), 0, 0, 90);
}

const tk_canvas *art_scene(int w, int h)
{
    if (scene.px && scene.w == w && scene.h == h)
        return &scene;
    tk_canvas_free(&scene);
    if (tk_canvas_init(&scene, w, h))
        return NULL;
    art_begin(&scene, h, 1080);
    wall();
    floor_tiles();
    floor_things();
    board();
    machine();
    television();
    gold_frame();
    cv = NULL;
    return &scene;
}

void art_release(void)
{
    tk_canvas_free(&scene);
}
