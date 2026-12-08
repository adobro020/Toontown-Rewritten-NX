// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - text for the toolkit (tk.h): the bundled fonts
// (Atkinson Hyperlegible, SIL OFL 1.1, host/gui/assets/fonts/) rasterised by
// stb_truetype (public domain / MIT, host/gui/third_party/stb/, compiled in
// tk_stb.c), glyphs cached per font, size and code point.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "third_party/stb/stb_truetype.h"
#include "tk.h"

extern const unsigned char tk_font_regular[], tk_font_bold[];
extern const unsigned int tk_font_regular_len, tk_font_bold_len;

typedef struct {
    int used;
    int font, px;
    unsigned cp;
    int w, h, xoff, yoff;
    int adv64;          // advance in 1/64 pixel
    uint8_t *bitmap;
} glyph;

#define CACHE_SLOTS 4096   // a power of two

static stbtt_fontinfo fonts[TK_FONTS];
static int ready;
static glyph *cache;
static size_t cache_bytes;   // the bitmaps', for the handover's report

// ---- what was drawn, for tests ------------------------------------------------
#define SEEN_CAP 65536
static char seen[SEEN_CAP];
static size_t seen_len;

void tk_seen_reset(void)
{
    seen_len = 0;
    seen[0] = 0;
}

static void seen_add(const char *s, int len)
{
    if (seen_len + (size_t)len + 2 >= SEEN_CAP)
        return;
    memcpy(seen + seen_len, s, (size_t)len);
    seen_len += (size_t)len;
    seen[seen_len++] = '\n';
    seen[seen_len] = 0;
}

int tk_seen(const char *fragment) { return strstr(seen, fragment) != NULL; }
const char *tk_seen_all(void) { return seen; }

// ---- fonts and the glyph cache --------------------------------------------------
int tk_text_init(void)
{
    if (ready)
        return 0;
    if (!stbtt_InitFont(&fonts[TK_REGULAR], tk_font_regular, 0) ||
        !stbtt_InitFont(&fonts[TK_BOLD], tk_font_bold, 0))
        return -1;
    cache = calloc(CACHE_SLOTS, sizeof(glyph));
    if (!cache)
        return -1;
    cache_bytes = CACHE_SLOTS * sizeof(glyph);
    ready = 1;
    return 0;
}

static void cache_clear(void)
{
    for (size_t i = 0; i < CACHE_SLOTS; i++)
        if (cache[i].used) {
            free(cache[i].bitmap);
            cache[i].used = 0;
            cache[i].bitmap = NULL;
        }
    cache_bytes = CACHE_SLOTS * sizeof(glyph);
}

size_t tk_text_release(void)
{
    size_t freed;

    if (!ready)
        return 0;
    freed = cache_bytes;
    cache_clear();
    free(cache);
    cache = NULL;
    ready = 0;
    return freed;
}

size_t tk_text_bytes(void) { return ready ? cache_bytes : 0; }

static float scale_of(int font, int px)
{
    return stbtt_ScaleForMappingEmToPixels(&fonts[font], (float)px);
}

static const glyph *get_glyph(int font, int px, unsigned cp)
{
    unsigned h = (cp * 2654435761u) ^ (unsigned)(px * 97 + font * 7919);
    glyph *g = NULL;

    for (unsigned probe = 0; probe < 32; probe++) {
        glyph *s = &cache[(h + probe) & (CACHE_SLOTS - 1)];
        if (!s->used) {
            g = s;
            break;
        }
        if (s->font == font && s->px == px && s->cp == cp)
            return s;
    }
    if (!g) {
        // A full neighbourhood: start again (rare; text changes slowly).
        cache_clear();
        g = &cache[h & (CACHE_SLOTS - 1)];
    }
    float sc = scale_of(font, px);
    int adv, lsb, x0, y0, x1, y1;
    stbtt_GetCodepointHMetrics(&fonts[font], (int)cp, &adv, &lsb);
    stbtt_GetCodepointBitmapBox(&fonts[font], (int)cp, sc, sc, &x0, &y0, &x1, &y1);
    g->font = font;
    g->px = px;
    g->cp = cp;
    g->w = x1 - x0;
    g->h = y1 - y0;
    g->xoff = x0;
    g->yoff = y0;
    g->adv64 = (int)floor((double)adv * (double)sc * 64.0 + 0.5);
    g->bitmap = NULL;
    if (g->w > 0 && g->h > 0) {
        g->bitmap = malloc((size_t)g->w * (size_t)g->h);
        if (g->bitmap) {
            stbtt_MakeCodepointBitmap(&fonts[font], g->bitmap, g->w, g->h, g->w, sc, sc, (int)cp);
            cache_bytes += (size_t)g->w * (size_t)g->h;
        } else {
            g->w = g->h = 0;
        }
    }
    g->used = 1;
    return g;
}

// One code point from UTF-8 (a bad byte reads as U+FFFD, one byte long).
static unsigned next_cp(const char *s, int len, int *i)
{
    const unsigned char *u = (const unsigned char *)s + *i;
    int left = len - *i;
    unsigned cp;
    int n;

    if (u[0] < 0x80) {
        (*i)++;
        return u[0];
    }
    if ((u[0] & 0xE0) == 0xC0) {
        cp = u[0] & 0x1F;
        n = 2;
    } else if ((u[0] & 0xF0) == 0xE0) {
        cp = u[0] & 0x0F;
        n = 3;
    } else if ((u[0] & 0xF8) == 0xF0) {
        cp = u[0] & 0x07;
        n = 4;
    } else {
        (*i)++;
        return 0xFFFD;
    }
    if (left < n) {
        (*i)++;
        return 0xFFFD;
    }
    for (int k = 1; k < n; k++) {
        if ((u[k] & 0xC0) != 0x80) {
            (*i)++;
            return 0xFFFD;
        }
        cp = cp << 6 | (u[k] & 0x3F);
    }
    *i += n;
    return cp;
}

int tk_line_height(int font, int px)
{
    int asc, desc, gap;

    stbtt_GetFontVMetrics(&fonts[font], &asc, &desc, &gap);
    return (int)floor((double)(asc - desc + gap) * (double)scale_of(font, px) + 0.5);
}

static int ascent_px(int font, int px)
{
    int asc, desc, gap;

    stbtt_GetFontVMetrics(&fonts[font], &asc, &desc, &gap);
    return (int)floor((double)asc * (double)scale_of(font, px) + 0.5);
}

int tk_text_width(int font, int px, const char *s, int len)
{
    long pen = 0;

    if (!ready)
        return 0;
    for (int i = 0; i < len;) {
        unsigned cp = next_cp(s, len, &i);
        if (cp == '\n')
            break;
        pen += get_glyph(font, px, cp)->adv64;
    }
    return (int)((pen + 32) >> 6);
}

void tk_text(tk_canvas *c, int font, int px, int x, int y, const char *s, int len, uint32_t color)
{
    long pen = (long)x << 6;
    int base = y + ascent_px(font, px);

    if (!ready)
        return;
    seen_add(s, len);
    if (!c)
        return;
    for (int i = 0; i < len;) {
        unsigned cp = next_cp(s, len, &i);
        const glyph *g;
        if (cp == '\n')
            break;
        g = get_glyph(font, px, cp);
        if (g->bitmap)
            tk_mask(c, (int)((pen + 32) >> 6) + g->xoff, base + g->yoff, g->bitmap, g->w, g->h, g->w,
                    color);
        pen += g->adv64;
    }
}

int tk_wrap(int font, int px, const char *s, int maxw, tk_line *out, int max)
{
    int len = (int)strlen(s), n = 0, i = 0;

    if (!ready)
        return 0;
    while (i <= len && n < max) {
        int start = i, brk = -1, j = i, end, next;
        long pen = 0, limit = (long)maxw << 6;

        for (;;) {
            if (j >= len || s[j] == '\n') {
                end = j;
                next = j + 1;
                break;
            }
            int k = j;
            unsigned cp = next_cp(s, len, &k);
            long w = get_glyph(font, px, cp)->adv64;
            if (pen + w > limit && j > start && cp != ' ') {
                if (brk > start) {
                    end = brk;
                    next = brk + 1;
                } else {
                    end = j;
                    next = j;
                }
                break;
            }
            if (cp == ' ')
                brk = j;
            pen += w;
            j = k;
        }
        while (end > start && s[end - 1] == ' ')
            end--;
        out[n].start = start;
        out[n].len = end - start;
        n++;
        if (next > len)
            break;
        i = next;
    }
    return n;
}

#define WRAP_MAX 256

int tk_paragraph(tk_canvas *c, int font, int px, int x, int y, int maxw, int maxh, const char *s,
                 uint32_t color)
{
    static tk_line lines[WRAP_MAX];
    int n = tk_wrap(font, px, s, maxw, lines, WRAP_MAX);
    int lh = tk_line_height(font, px), used = 0;

    // Tests look for phrases whatever the wrapping: the whole text too.
    seen_add(s, (int)strlen(s));

    for (int i = 0; i < n; i++) {
        if (maxh > 0 && used + lh > maxh)
            break;   // the screens keep long texts in scroll views
        tk_text(c, font, px, x, y + used, s + lines[i].start, lines[i].len, color);
        used += lh;
    }
    return used;
}

int tk_paragraph_height(int font, int px, int maxw, const char *s)
{
    static tk_line lines[WRAP_MAX];

    return tk_wrap(font, px, s, maxw, lines, WRAP_MAX) * tk_line_height(font, px);
}
