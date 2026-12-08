// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - widgets, focus navigation and touch (tk.h).
//
// Every screen is reachable three ways (docs/ui.md): the D-pad moves focus to
// the nearest widget in that direction and A activates it; a tap activates
// the widget it went down and came up on; B activates the screen's TKF_BACK
// widget (a "Back" or "Cancel" button, or the footer's tappable hint).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tk.h"

#define DRAG_SLOP 24   // pixels a touch may move and still be a tap

void tk_ui_reset(tk_ui *ui)
{
    memset(ui, 0, sizeof(*ui));
    ui->focus = -1;
    ui->pressed = -1;
}

void tk_begin(tk_ui *ui)
{
    ui->n = 0;
}

tk_widget *tk_add(tk_ui *ui, int id, tk_kind kind, int x, int y, int w, int h, int flags,
                  const char *label, const char *detail)
{
    tk_widget *wd;

    if (ui->n >= TK_WIDGETS)
        return NULL;
    wd = &ui->w[ui->n++];
    wd->id = id;
    wd->kind = kind;
    wd->x = x;
    wd->y = y;
    wd->w = w;
    wd->h = h;
    wd->flags = flags;
    snprintf(wd->label, sizeof(wd->label), "%s", label ? label : "");
    snprintf(wd->detail, sizeof(wd->detail), "%s", detail ? detail : "");
    return wd;
}

const tk_widget *tk_find(const tk_ui *ui, int id)
{
    for (int i = 0; i < ui->n; i++)
        if (ui->w[i].id == id)
            return &ui->w[i];
    return NULL;
}

const tk_widget *tk_find_label(const tk_ui *ui, const char *label)
{
    for (int i = 0; i < ui->n; i++)
        if (!strcmp(ui->w[i].label, label))
            return &ui->w[i];
    return NULL;
}

static int focusable(const tk_widget *w)
{
    return w->kind != TKW_HINT && !(w->flags & TKF_DISABLED);
}

void tk_end(tk_ui *ui)
{
    const tk_widget *f = tk_find(ui, ui->focus);

    if (f && focusable(f))
        return;
    ui->focus = -1;
    for (int i = 0; i < ui->n; i++)
        if (focusable(&ui->w[i]) && (ui->w[i].flags & TKF_DEFAULT)) {
            ui->focus = ui->w[i].id;
            return;
        }
    for (int i = 0; i < ui->n; i++)
        if (focusable(&ui->w[i])) {
            ui->focus = ui->w[i].id;
            return;
        }
}

// The nearest focusable widget from f in a direction (dx, dy each -1, 0 or
// 1): the one whose centre is furthest along that way the least, with
// sideways distance counted double.
static const tk_widget *nearest(const tk_ui *ui, const tk_widget *f, int dx, int dy)
{
    const tk_widget *best = NULL;
    long best_score = 0;
    int fcx = f->x + f->w / 2, fcy = f->y + f->h / 2;

    for (int i = 0; i < ui->n; i++) {
        const tk_widget *w = &ui->w[i];
        int cx = w->x + w->w / 2, cy = w->y + w->h / 2;
        long along, side;
        if (w == f || !focusable(w))
            continue;
        if (dy) {
            // Below: its top under f's middle; above: its bottom over it.
            if (dy > 0 ? w->y < fcy : w->y + w->h > fcy)
                continue;
            along = labs((long)cy - fcy);
            // Sideways: zero when the two overlap horizontally.
            side = cx < f->x ? f->x - cx : cx > f->x + f->w ? cx - (f->x + f->w) : 0;
        } else {
            if (dx > 0 ? w->x < fcx : w->x + w->w > fcx)
                continue;
            along = labs((long)cx - fcx);
            side = cy < f->y ? f->y - cy : cy > f->y + f->h ? cy - (f->y + f->h) : 0;
        }
        long score = along + 2 * side;
        if (!best || score < best_score) {
            best = w;
            best_score = score;
        }
    }
    return best;
}

static const tk_widget *at(const tk_ui *ui, int x, int y)
{
    for (int i = ui->n - 1; i >= 0; i--) {
        const tk_widget *w = &ui->w[i];
        if (x >= w->x && x < w->x + w->w && y >= w->y && y < w->y + w->h)
            return w;
    }
    return NULL;
}

int tk_input_apply(tk_ui *ui, const tk_input *in)
{
    const tk_widget *f = tk_find(ui, ui->focus), *w;

    switch (in->kind) {
    case TK_IN_UP:
    case TK_IN_DOWN:
    case TK_IN_LEFT:
    case TK_IN_RIGHT: {
        int dx = in->kind == TK_IN_LEFT ? -1 : in->kind == TK_IN_RIGHT ? 1 : 0;
        int dy = in->kind == TK_IN_UP ? -1 : in->kind == TK_IN_DOWN ? 1 : 0;
        if (!f) {
            tk_end(ui);
            return -1;
        }
        if (f->kind == TKW_SCROLL && dy) {
            // A scroll view takes up and down while it can still move.
            if ((dy < 0 && (f->flags & TKF_MORE_UP)) || (dy > 0 && (f->flags & TKF_MORE_DOWN))) {
                ui->scroll_delta += dy * (f->h / 3);
                return -1;
            }
        }
        w = nearest(ui, f, dx, dy);
        if (w)
            ui->focus = w->id;
        return -1;
    }
    case TK_IN_A:
        if (f && focusable(f) && f->kind != TKW_SCROLL)
            return f->id;
        return -1;
    case TK_IN_B:
        for (int i = 0; i < ui->n; i++)
            if ((ui->w[i].flags & TKF_BACK) && !(ui->w[i].flags & TKF_DISABLED))
                return ui->w[i].id;
        return -1;
    case TK_IN_TOUCH_DOWN:
        w = at(ui, in->x, in->y);
        ui->pressed = w && !(w->flags & TKF_DISABLED) ? w->id : -1;
        ui->touch_x = in->x;
        ui->touch_y = ui->touch_y0 = in->y;
        ui->dragging = 0;
        return -1;
    case TK_IN_TOUCH_MOVE:
        w = tk_find(ui, ui->pressed);
        if (w && w->kind == TKW_SCROLL) {
            ui->scroll_delta += ui->touch_y - in->y;
            if (abs(in->y - ui->touch_y0) > DRAG_SLOP)
                ui->dragging = 1;
        } else if (w && (abs(in->y - ui->touch_y0) > DRAG_SLOP || in->x < w->x || in->x >= w->x + w->w ||
                         in->y < w->y || in->y >= w->y + w->h)) {
            ui->pressed = -1;   // slid off: not a tap
        }
        ui->touch_x = in->x;
        ui->touch_y = in->y;
        return -1;
    case TK_IN_TOUCH_UP: {
        int id = -1;
        w = tk_find(ui, ui->pressed);
        if (w && !ui->dragging && w->kind != TKW_SCROLL && in->x >= w->x && in->x < w->x + w->w &&
            in->y >= w->y && in->y < w->y + w->h) {
            id = w->id;
            if (focusable(w))
                ui->focus = w->id;
        }
        ui->pressed = -1;
        ui->dragging = 0;
        return id;
    }
    default:
        return -1;
    }
}

// ---- drawing ------------------------------------------------------------------
static void label_in(tk_canvas *c, const tk_style *st, const tk_widget *w, int font, int px, uint32_t color,
                     int centred)
{
    int lh = tk_line_height(font, px);
    int pad = tk_s(st, 32);
    int maxw = w->w - 2 * pad;
    int len = (int)strlen(w->label);

    // Too long for the widget: cut it to fit (labels come from upstream).
    while (len > 0 && tk_text_width(font, px, w->label, len) > maxw)
        len--;
    int tw = tk_text_width(font, px, w->label, len);
    int x = centred ? w->x + (w->w - tw) / 2 : w->x + pad;
    tk_text(c, font, px, x, w->y + (w->h - lh) / 2, w->label, len, color);
}

void tk_draw_widgets(tk_canvas *c, const tk_ui *ui, const tk_style *st)
{
    const tk_theme *t = st->theme;

    if (!c)
        return;
    int radius = tk_s(st, 18), ring = tk_s(st, 5), gap = tk_s(st, 5);

    for (int i = 0; i < ui->n; i++) {
        const tk_widget *w = &ui->w[i];
        int focused = w->id == ui->focus && focusable(w);
        int pressed = w->id == ui->pressed;
        int disabled = (w->flags & TKF_DISABLED) != 0;
        int danger = (w->flags & TKF_DANGER) != 0;
        uint32_t bg = t->surface, fg = t->text;

        if (w->flags & TKF_CUSTOM)
            continue;

        if (w->kind == TKW_HINT || w->kind == TKW_SCROLL) {
            if (w->kind == TKW_HINT) {
                char letter[8];
                const char *sp = strchr(w->label, ' ');
                int n = sp ? (int)(sp - w->label) : 0;
                snprintf(letter, sizeof(letter), "%.*s", n, w->label);
                tk_hint(c, st, w->x, w->y + (w->h - tk_s(st, 48)) / 2, letter, sp ? sp + 1 : w->label);
            }
            if (focused)
                tk_round_frame(c, w->x - gap - ring, w->y - gap - ring, w->w + 2 * (gap + ring),
                               w->h + 2 * (gap + ring), radius + gap + ring, ring, t->focus);
            continue;
        }
        if (disabled) {
            fg = t->muted;
        } else if (focused) {
            bg = danger ? t->danger : t->accent;
            fg = danger ? t->on_danger : t->on_accent;
        } else if (pressed) {
            bg = t->surface_hi;
        } else if (danger) {
            fg = t->danger;
        }
        tk_round_rect(c, w->x, w->y, w->w, w->h, radius, bg);
        if ((w->flags & TKF_PRIMARY) && !focused && !disabled)
            tk_round_frame(c, w->x, w->y, w->w, w->h, radius, tk_s(st, 3), t->accent);
        if (focused)
            tk_round_frame(c, w->x - gap - ring, w->y - gap - ring, w->w + 2 * (gap + ring),
                           w->h + 2 * (gap + ring), radius + gap + ring, ring, t->focus);
        int px = tk_s(st, TK_PX_BODY);
        if (w->kind == TKW_BUTTON) {
            label_in(c, st, w, TK_BOLD, px, fg, 1);
            continue;
        }
        label_in(c, st, w, TK_BOLD, px, fg, 0);
        int pad = tk_s(st, 32), lh = tk_line_height(TK_REGULAR, px);
        if (w->kind == TKW_TOGGLE) {
            int on = (w->flags & TKF_ON) != 0;
            const char *s = on ? "On" : "Off";
            int pw = tk_s(st, 110), ph = tk_s(st, 52);
            int px0 = w->x + w->w - pad - pw, py0 = w->y + (w->h - ph) / 2;
            uint32_t pill = on ? (focused ? t->on_accent : t->accent) : t->surface_hi;
            uint32_t ptext = on ? (focused ? t->accent : t->on_accent) : t->text;
            tk_round_rect(c, px0, py0, pw, ph, ph / 2, pill);
            int tw = tk_text_width(TK_BOLD, px, s, (int)strlen(s));
            tk_text(c, TK_BOLD, px, px0 + (pw - tw) / 2, py0 + (ph - lh) / 2, s, (int)strlen(s), ptext);
        } else if (w->detail[0]) {
            int dl = (int)strlen(w->detail);
            int tw = tk_text_width(TK_REGULAR, px, w->detail, dl);
            tk_text(c, TK_REGULAR, px, w->x + w->w - pad - tw, w->y + (w->h - lh) / 2, w->detail, dl,
                    focused ? fg : t->muted);
        }
    }
}

void tk_progress(tk_canvas *c, const tk_style *st, int x, int y, int w, int h, double value, double total)
{
    const tk_theme *t = st->theme;
    int fw = 0;

    if (!c)
        return;
    tk_round_rect(c, x, y, w, h, h / 2, t->track);
    if (total > 0 && value > 0) {
        double f = value >= total ? 1.0 : value / total;
        fw = (int)(f * w);
        if (fw < h)
            fw = h;   // keep the ends round
        tk_round_rect(c, x, y, fw, h, h / 2, t->fill);
    }
}

void tk_spinner(tk_canvas *c, const tk_style *st, int cx, int cy, int r, int phase)
{
    // Unit circle at eight angles, in thousandths: no libm in pixels.
    static const int dir[8][2] = { { 0, -1000 }, { 707, -707 }, { 1000, 0 }, { 707, 707 },
                                   { 0, 1000 }, { -707, 707 }, { -1000, 0 }, { -707, -707 } };
    const tk_theme *t = st->theme;
    int dot = r / 4 > 2 ? r / 4 : 2;

    for (int i = 0; i < 8; i++) {
        int age = (phase - i + 8) % 8;   // 0: the bright one
        uint32_t col = age == 0 ? t->accent : age < 3 ? t->muted : t->line;
        tk_disc(c, cx + dir[i][0] * r / 1000, cy + dir[i][1] * r / 1000, age == 0 ? dot + 1 : dot, col);
    }
}

int tk_hint_width(const tk_style *st, const char *letter, const char *text)
{
    int px = tk_s(st, TK_PX_SMALL);

    return tk_s(st, 48) + tk_s(st, 14) + tk_text_width(TK_REGULAR, px, text, (int)strlen(text));
}

int tk_hint(tk_canvas *c, const tk_style *st, int x, int y, const char *letter, const char *text)
{
    const tk_theme *t = st->theme;
    int d = tk_s(st, 48), px = tk_s(st, TK_PX_SMALL);
    int lh = tk_line_height(TK_BOLD, px);
    int lw = tk_text_width(TK_BOLD, px, letter, (int)strlen(letter));

    // A plain circle with the button's letter: no console artwork (rule 8).
    tk_disc(c, x + d / 2, y + d / 2, d / 2, t->text);
    tk_text(c, TK_BOLD, px, x + (d - lw) / 2, y + (d - lh) / 2, letter, (int)strlen(letter), t->bg);
    tk_text(c, TK_REGULAR, px, x + d + tk_s(st, 14), y + (d - lh) / 2, text, (int)strlen(text), t->text);
    return tk_hint_width(st, letter, text);
}
