// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the UI toolkit: a software canvas, text, widgets
// with focus navigation and touch, progress bars, a QR code, themes.
//
// Everything is drawn by this code into a 32-bit framebuffer that the
// platform shows as one texture (ADR 0013). The same bytes come out on the
// console and on the Mac, which is what makes golden-image tests of the
// console's screens possible on the Mac and in CI.
#pragma once

#include <stddef.h>
#include <stdint.h>

// ---- canvas -------------------------------------------------------------------
// Pixels are 0xAABBGGRR: R, G, B, A in memory order on a little-endian CPU,
// which is GL_RGBA / GL_UNSIGNED_BYTE and SDL's ABGR8888.
typedef struct {
    int w, h;
    uint32_t *px;
    int cx0, cy0, cx1, cy1;   // the clip rectangle (x1, y1 exclusive)
} tk_canvas;

static inline uint32_t tk_rgb(unsigned r, unsigned g, unsigned b)
{
    return 0xFF000000u | (b & 0xFF) << 16 | (g & 0xFF) << 8 | (r & 0xFF);
}

// Every drawing call accepts c == NULL and draws nothing (a layout pass).
int tk_canvas_init(tk_canvas *c, int w, int h);
void tk_canvas_free(tk_canvas *c);
// Drawing outside the rectangle is dropped until tk_unclip().
void tk_clip(tk_canvas *c, int x, int y, int w, int h);
void tk_unclip(tk_canvas *c);
void tk_fill(tk_canvas *c, int x, int y, int w, int h, uint32_t color);
// Filled rectangle with round corners (anti-aliased).
void tk_round_rect(tk_canvas *c, int x, int y, int w, int h, int r, uint32_t color);
// Its outline, thick pixels wide, drawn inside the rectangle.
void tk_round_frame(tk_canvas *c, int x, int y, int w, int h, int r, int thick, uint32_t color);
void tk_disc(tk_canvas *c, int cx, int cy, int r, uint32_t color);
// An 8-bit coverage mask blended in color.
void tk_mask(tk_canvas *c, int x, int y, const uint8_t *mask, int mw, int mh, int stride, uint32_t color);
// Rows that differ from prev (same size): first and last, or -1 if none.
void tk_diff_rows(const tk_canvas *c, const tk_canvas *prev, int *first, int *last);
// Writes an RGB PNG (mock builds only: tk_png.c).
int tk_write_png(const tk_canvas *c, const char *path);

// ---- theme --------------------------------------------------------------------
typedef struct {
    const char *name;
    uint32_t bg, surface, surface_hi, line;
    uint32_t text, muted, accent, on_accent, focus;
    uint32_t danger, on_danger, warn, ok;
    uint32_t track, fill;
} tk_theme;

extern const tk_theme tk_dark, tk_light;
// WCAG 2 contrast ratio of two opaque colours (1..21).
double tk_contrast(uint32_t a, uint32_t b);
// Every text-on-background pair the screens use: the lowest ratio, and the
// pair's names in *which.
double tk_theme_min_contrast(const tk_theme *t, const char **which);

// ---- text ---------------------------------------------------------------------
enum { TK_REGULAR, TK_BOLD, TK_FONTS };

// Loads the bundled fonts (font_data.c). Returns 0 or -1.
int tk_text_init(void);
// Frees the fonts' glyph caches; returns the bytes freed.
size_t tk_text_release(void);
size_t tk_text_bytes(void);
int tk_text_width(int font, int px, const char *s, int len);
int tk_line_height(int font, int px);
// Draws one line (no wrapping) with its top at y.
void tk_text(tk_canvas *c, int font, int px, int x, int y, const char *s, int len, uint32_t color);

typedef struct {
    int start, len;
} tk_line;
// Breaks s into lines no wider than maxw (at spaces, at '\n', or inside a
// word too long for a line). Returns the number of lines (at most max).
int tk_wrap(int font, int px, const char *s, int maxw, tk_line *out, int max);
// Draws wrapped text; returns the height used. maxh <= 0: no limit; lines
// past maxh are not drawn.
int tk_paragraph(tk_canvas *c, int font, int px, int x, int y, int maxw, int maxh, const char *s,
                 uint32_t color);
int tk_paragraph_height(int font, int px, int maxw, const char *s);

// What was drawn: every string, for tests ("expect text"). Cleared by the
// caller before a frame.
void tk_seen_reset(void);
int tk_seen(const char *fragment);
const char *tk_seen_all(void);

// ---- QR code ------------------------------------------------------------------
// Draws text as a QR code (dark modules on white, with its quiet zone) in a
// square of side size at x, y. Returns 0, or -1 if it does not fit a code.
int tk_qr(tk_canvas *c, int x, int y, int size, const char *text);

// ---- widgets ------------------------------------------------------------------
typedef enum { TKW_BUTTON, TKW_ROW, TKW_TOGGLE, TKW_SCROLL, TKW_HINT } tk_kind;

#define TKF_PRIMARY 1
#define TKF_DANGER 2
#define TKF_DISABLED 4
#define TKF_ON 8        // a toggle that is on
#define TKF_BACK 16     // what B does on this screen
#define TKF_DEFAULT 32  // focused when the screen opens
#define TKF_MORE_UP 64  // a scroll view that can still move up
#define TKF_MORE_DOWN 128   // ... or down
#define TKF_CUSTOM 256  // the screen draws it (and its focus) itself

#define TK_LABEL_MAX 160

typedef struct {
    int id;
    tk_kind kind;
    int x, y, w, h;
    int flags;
    char label[TK_LABEL_MAX];
    char detail[TK_LABEL_MAX];
} tk_widget;

#define TK_WIDGETS 48

typedef enum {
    TK_IN_NONE,
    TK_IN_UP, TK_IN_DOWN, TK_IN_LEFT, TK_IN_RIGHT,
    TK_IN_A, TK_IN_B, TK_IN_PLUS, TK_IN_MINUS,
    TK_IN_TOUCH_DOWN, TK_IN_TOUCH_MOVE, TK_IN_TOUCH_UP,
} tk_input_kind;

typedef struct {
    tk_input_kind kind;
    int x, y;   // touch, in framebuffer pixels
} tk_input;

// The widgets of the screen now on show, rebuilt every time it is laid out.
typedef struct {
    tk_widget w[TK_WIDGETS];
    int n;
    int focus;          // id of the focused widget, -1: none yet
    int pressed;        // id under a touch that went down, -1: none
    int touch_x, touch_y, touch_y0, dragging;
    int scroll_delta;   // pixels a drag or the D-pad asked a scroll view to move
} tk_ui;

void tk_ui_reset(tk_ui *ui);   // a new screen: focus and touch forgotten
void tk_begin(tk_ui *ui);      // before laying out: no widgets
tk_widget *tk_add(tk_ui *ui, int id, tk_kind kind, int x, int y, int w, int h, int flags,
                  const char *label, const char *detail);
const tk_widget *tk_find(const tk_ui *ui, int id);
const tk_widget *tk_find_label(const tk_ui *ui, const char *label);
// After laying out: a focus that is gone moves to the default (or first)
// widget.
void tk_end(tk_ui *ui);
// Applies one input. Returns the id of the widget activated (A on the
// focused one, a tap released over the one it went down on, B: the
// TKF_BACK widget), or -1. Scroll views take the D-pad and drags into
// ui->scroll_delta.
int tk_input_apply(tk_ui *ui, const tk_input *in);

typedef struct {
    const tk_theme *theme;
    int scale_num, scale_den;   // 1080p: 1/1; 720p: 2/3
} tk_style;

static inline int tk_s(const tk_style *st, int v) { return v * st->scale_num / st->scale_den; }

// Draws every widget of ui (focus ring, pressed state).
void tk_draw_widgets(tk_canvas *c, const tk_ui *ui, const tk_style *st);
// A progress bar, value of total (total <= 0: empty).
void tk_progress(tk_canvas *c, const tk_style *st, int x, int y, int w, int h, double value,
                 double total);
// A spinner of eight dots; phase 0..7 is the bright one.
void tk_spinner(tk_canvas *c, const tk_style *st, int cx, int cy, int r, int phase);
// A button hint: a circle with a letter, then text. Returns its width.
int tk_hint(tk_canvas *c, const tk_style *st, int x, int y, const char *letter, const char *text);
int tk_hint_width(const tk_style *st, const char *letter, const char *text);

// Type sizes at 1080p (the style scales them).
#define TK_PX_TITLE 56
#define TK_PX_HEAD 40
#define TK_PX_BODY 32
#define TK_PX_SMALL 28
#define TK_PX_HUGE 112
