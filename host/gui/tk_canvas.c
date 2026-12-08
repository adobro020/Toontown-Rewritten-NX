// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the toolkit's canvas, shapes and themes (tk.h).
//
// Integer arithmetic wherever a pixel's value is decided, and the build
// turns off floating-point contraction (-ffp-contract=off): the same
// screen must give the same bytes on the console (GCC, AArch64), on the Mac
// (Clang, arm64) and in CI (GCC, x86-64), or golden images could not be
// compared across them.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "tk.h"

int tk_canvas_init(tk_canvas *c, int w, int h)
{
    c->w = w;
    c->h = h;
    c->px = calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    tk_unclip(c);
    return c->px ? 0 : -1;
}

void tk_clip(tk_canvas *c, int x, int y, int w, int h)
{
    if (!c)
        return;
    c->cx0 = x < 0 ? 0 : x;
    c->cy0 = y < 0 ? 0 : y;
    c->cx1 = x + w > c->w ? c->w : x + w;
    c->cy1 = y + h > c->h ? c->h : y + h;
}

void tk_unclip(tk_canvas *c)
{
    if (!c)
        return;
    c->cx0 = c->cy0 = 0;
    c->cx1 = c->w;
    c->cy1 = c->h;
}

void tk_canvas_free(tk_canvas *c)
{
    free(c->px);
    c->px = NULL;
    c->w = c->h = 0;
}

static inline uint32_t blend(uint32_t dst, uint32_t src, unsigned a)
{
    unsigned na = 255 - a;
    unsigned r = ((dst & 0xFF) * na + (src & 0xFF) * a + 127) / 255;
    unsigned g = ((dst >> 8 & 0xFF) * na + (src >> 8 & 0xFF) * a + 127) / 255;
    unsigned b = ((dst >> 16 & 0xFF) * na + (src >> 16 & 0xFF) * a + 127) / 255;

    return 0xFF000000u | b << 16 | g << 8 | r;
}

static inline void plot(tk_canvas *c, int x, int y, uint32_t color, unsigned a)
{
    uint32_t *p;

    if (x < c->cx0 || y < c->cy0 || x >= c->cx1 || y >= c->cy1 || !a)
        return;
    p = &c->px[(size_t)y * (size_t)c->w + (size_t)x];
    *p = a >= 255 ? color : blend(*p, color, a);
}

void tk_fill(tk_canvas *c, int x, int y, int w, int h, uint32_t color)
{
    if (!c)
        return;
    int x0 = x < c->cx0 ? c->cx0 : x, y0 = y < c->cy0 ? c->cy0 : y;
    int x1 = x + w > c->cx1 ? c->cx1 : x + w, y1 = y + h > c->cy1 ? c->cy1 : y + h;

    for (int j = y0; j < y1; j++) {
        uint32_t *row = &c->px[(size_t)j * (size_t)c->w];
        for (int i = x0; i < x1; i++)
            row[i] = color;
    }
}

// Coverage (0..255) of the pixel (px, py) by a disc of radius r (in 1/16
// pixels) centred at (cx, cy) (1/16 pixels): 4x4 samples, integers only.
static unsigned disc_cover(int px, int py, int cx16, int cy16, int r16)
{
    unsigned hits = 0;
    long rr = (long)r16 * r16;

    for (int sy = 0; sy < 4; sy++)
        for (int sx = 0; sx < 4; sx++) {
            long dx = (long)px * 16 + sx * 4 + 2 - cx16;
            long dy = (long)py * 16 + sy * 4 + 2 - cy16;
            if (dx * dx + dy * dy <= rr)
                hits++;
        }
    return hits * 255 / 16;
}

void tk_round_rect(tk_canvas *c, int x, int y, int w, int h, int r, uint32_t color)
{
    if (!c)
        return;
    if (w <= 0 || h <= 0)
        return;
    if (r * 2 > w)
        r = w / 2;
    if (r * 2 > h)
        r = h / 2;
    tk_fill(c, x + r, y, w - 2 * r, h, color);
    tk_fill(c, x, y + r, r, h - 2 * r, color);
    tk_fill(c, x + w - r, y + r, r, h - 2 * r, color);
    // The four corners: a quarter disc each.
    for (int j = 0; j < r; j++)
        for (int i = 0; i < r; i++) {
            int cx16 = r * 16, cy16 = r * 16;
            unsigned a = disc_cover(i, j, cx16, cy16, r * 16);
            plot(c, x + i, y + j, color, a);
            plot(c, x + w - 1 - i, y + j, color, a);
            plot(c, x + i, y + h - 1 - j, color, a);
            plot(c, x + w - 1 - i, y + h - 1 - j, color, a);
        }
}

void tk_round_frame(tk_canvas *c, int x, int y, int w, int h, int r, int t, uint32_t color)
{
    if (!c)
        return;
    if (w <= 0 || h <= 0 || t <= 0)
        return;
    if (r * 2 > w)
        r = w / 2;
    if (r * 2 > h)
        r = h / 2;
    tk_fill(c, x + r, y, w - 2 * r, t, color);
    tk_fill(c, x + r, y + h - t, w - 2 * r, t, color);
    tk_fill(c, x, y + r, t, h - 2 * r, color);
    tk_fill(c, x + w - t, y + r, t, h - 2 * r, color);
    for (int j = 0; j < r; j++)
        for (int i = 0; i < r; i++) {
            int outer = (int)disc_cover(i, j, r * 16, r * 16, r * 16);
            int inner = r > t ? (int)disc_cover(i, j, r * 16, r * 16, (r - t) * 16) : 0;
            unsigned a = (unsigned)(outer > inner ? outer - inner : 0);
            plot(c, x + i, y + j, color, a);
            plot(c, x + w - 1 - i, y + j, color, a);
            plot(c, x + i, y + h - 1 - j, color, a);
            plot(c, x + w - 1 - i, y + h - 1 - j, color, a);
        }
}

void tk_disc(tk_canvas *c, int cx, int cy, int r, uint32_t color)
{
    if (!c)
        return;
    for (int j = -r - 1; j <= r; j++)
        for (int i = -r - 1; i <= r; i++)
            plot(c, cx + i, cy + j, color, disc_cover(cx + i, cy + j, cx * 16, cy * 16, r * 16));
}

void tk_mask(tk_canvas *c, int x, int y, const uint8_t *mask, int mw, int mh, int stride, uint32_t color)
{
    if (!c)
        return;
    for (int j = 0; j < mh; j++) {
        int yy = y + j;
        if (yy < c->cy0 || yy >= c->cy1)
            continue;
        for (int i = 0; i < mw; i++)
            plot(c, x + i, yy, color, mask[j * stride + i]);
    }
}

void tk_diff_rows(const tk_canvas *c, const tk_canvas *prev, int *first, int *last)
{
    size_t row = (size_t)c->w * sizeof(uint32_t);

    *first = *last = -1;
    if (!prev->px || prev->w != c->w || prev->h != c->h) {
        *first = 0;
        *last = c->h - 1;
        return;
    }
    for (int y = 0; y < c->h; y++)
        if (memcmp(c->px + (size_t)y * (size_t)c->w, prev->px + (size_t)y * (size_t)c->w, row)) {
            *first = y;
            break;
        }
    if (*first < 0)
        return;
    for (int y = c->h - 1; y >= *first; y--)
        if (memcmp(c->px + (size_t)y * (size_t)c->w, prev->px + (size_t)y * (size_t)c->w, row)) {
            *last = y;
            break;
        }
}

// ---- themes -------------------------------------------------------------------
// Original colours (rule 8): a slate ground with a teal accent and an amber
// focus ring. Every text pair is checked for 4.5:1 (tk_theme_min_contrast,
// make gui-test).
const tk_theme tk_dark = {
    .name = "dark",
    .bg = 0xFF1C1612, .surface = 0xFF30251E, .surface_hi = 0xFF423228, .line = 0xFF5B473A,
    .text = 0xFFF8F5F2, .muted = 0xFFC9BCAF, .accent = 0xFFAFC24F, .on_accent = 0xFF1A1A0B,
    .focus = 0xFF66D1FF,
    .danger = 0xFF8F9BFF, .on_danger = 0xFF080B2A, .warn = 0xFF6BC2F5, .ok = 0xFF8FD87B,
    .track = 0xFF46382E, .fill = 0xFFAFC24F,
};

const tk_theme tk_light = {
    .name = "light",
    .bg = 0xFFF8F6F4, .surface = 0xFFFFFFFF, .surface_hi = 0xFFF0EBE6, .line = 0xFFD8CEC5,
    .text = 0xFF1F1914, .muted = 0xFF5C5047, .accent = 0xFF696E0B, .on_accent = 0xFFFFFFFF,
    .focus = 0xFF005CB3,
    .danger = 0xFF1E26B3, .on_danger = 0xFFFFFFFF, .warn = 0xFF005A80, .ok = 0xFF3A6B1E,
    .track = 0xFFE3DCD5, .fill = 0xFF696E0B,
};

static double channel(unsigned v)
{
    double s = v / 255.0;

    return s <= 0.04045 ? s / 12.92 : pow((s + 0.055) / 1.055, 2.4);
}

static double luminance(uint32_t c)
{
    return 0.2126 * channel(c & 0xFF) + 0.7152 * channel(c >> 8 & 0xFF) + 0.0722 * channel(c >> 16 & 0xFF);
}

double tk_contrast(uint32_t a, uint32_t b)
{
    double la = luminance(a), lb = luminance(b);

    return la > lb ? (la + 0.05) / (lb + 0.05) : (lb + 0.05) / (la + 0.05);
}

double tk_theme_min_contrast(const tk_theme *t, const char **which)
{
    const struct {
        const char *name;
        uint32_t fg, bg;
    } pairs[] = {
        { "text/bg", t->text, t->bg },
        { "text/surface", t->text, t->surface },
        { "text/surface_hi", t->text, t->surface_hi },
        { "muted/bg", t->muted, t->bg },
        { "muted/surface", t->muted, t->surface },
        { "muted/surface_hi", t->muted, t->surface_hi },
        { "on_accent/accent", t->on_accent, t->accent },
        { "on_danger/danger", t->on_danger, t->danger },
        { "danger/bg", t->danger, t->bg },
        { "danger/surface", t->danger, t->surface },
        { "warn/surface", t->warn, t->surface },
        { "ok/surface", t->ok, t->surface },
        { "accent/surface", t->accent, t->surface },
        { "accent/bg", t->accent, t->bg },
    };
    double low = 99;

    for (size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++) {
        double r = tk_contrast(pairs[i].fg, pairs[i].bg);
        if (r < low) {
            low = r;
            if (which)
                *which = pairs[i].name;
        }
    }
    return low;
}
