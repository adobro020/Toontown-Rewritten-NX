// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the login UI's screens: layout and drawing
// (docs/ui.md). Each screen is laid out the same way whether or not it is
// drawn (c == NULL: layout only, for input), so what a tap or the D-pad
// reaches is always what is on show.
//
// Sizes are written for 1920x1080 and scaled (S()); body text is 32 px and
// nothing is smaller than 28 px at 1080p, except on the drawn home and
// loading screens (ADR 0031), whose television and board are as small as the
// launcher window they follow. Plain shapes and the bundled font elsewhere.
#include <stdio.h>
#include <string.h>
#include "ui_art.h"
#include "ui_internal.h"

// The app's folder on the SD card, as the screens name it: the console
// build sets APP_NAME (runtime/build-nx.sh: Toontown-Rewritten-NX on the
// Switch 1, Toontown-Rewritten-NX2 on the Switch 2); the Mac's mock and its
// goldens use the Switch 1's.
#ifndef APP_NAME
#define APP_NAME "Toontown-Rewritten-NX"
#endif

#define S(v) tk_s(&u->style, (v))
#define T (u->style.theme)

const char *const ui_licences_text =
    "Toontown-Rewritten-NX (unofficial): GPL-2.0-only.\n"
    "\n"
    "In this app:\n"
    "Chromium NX (gx and its Linux glue): GPL-2.0.\n"
    "Linux, as a library (LKL): GPL-2.0.\n"
    "libounce: ISC. OunceVK: MIT, with Mesa's licences. libkaihen: ISC.\n"
    "Atkinson Hyperlegible font: SIL Open Font License 1.1, copyright 2020 Braille Institute of "
    "America, Inc.\n"
    "stb_truetype: public domain (or MIT).\n"
    "QR Code generator (Project Nayuki): MIT.\n"
    "\n"
    "In the launcher's system image (rootfs.ext4):\n"
    "Simple TTR Launcher 4.0, unmodified: MIT.\n"
    "CPython 3.12: PSF-2.0, with the licences of the libraries built into it.\n"
    "requests: Apache-2.0. urllib3: MIT. certifi: MPL-2.0. idna: BSD-3-Clause. "
    "charset-normalizer: MIT.\n"
    "cryptography: Apache-2.0 or BSD-3-Clause (with OpenSSL: Apache-2.0). cffi: MIT-0. "
    "pycparser: BSD-3-Clause.\n"
    "bsdiff4: BSD. tqdm: MPL-2.0 and MIT. keyring, jaraco.classes, jaraco.context, "
    "jaraco.functools, more-itertools, jeepney, pwinput: MIT. SecretStorage: BSD-3-Clause.\n"
    "Debian 12: glibc (LGPL-2.1 or later), OpenSSL (Apache-2.0), zlib (Zlib), bzip2 (BSD-style), "
    "ca-certificates (MPL-2.0), libgcc (GPL-3 with the runtime exception), debconf (BSD-2-Clause).\n"
    "\n"
    "The full texts of these licences come with the app's source code (THIRD_PARTY.md).";

void ui_format_bytes(long long n, char *out, size_t cap)
{
    if (n < 0)
        snprintf(out, cap, "unknown");
    else if (n < 1000)
        snprintf(out, cap, "%lld bytes", n);
    else if (n < 1000000)
        snprintf(out, cap, "%.1f KB", (double)n / 1e3);
    else if (n < 1000000000)
        snprintf(out, cap, "%.1f MB", (double)n / 1e6);
    else
        snprintf(out, cap, "%.1f GB", (double)n / 1e9);
}

static const char *command_title(const char *cmd)
{
    if (!strcmp(cmd, "play"))
        return "Logging in";
    if (!strcmp(cmd, "add_account"))
        return "Adding an account";
    if (!strcmp(cmd, "change_password"))
        return "Changing a password";
    if (!strcmp(cmd, "remove_account"))
        return "Removing an account";
    if (!strcmp(cmd, "set_setting"))
        return "Changing a setting";
    return "Working";
}

static const char *prompt_title(const ui *u)
{
    const char *p = u->purpose;

    if (!strcmp(p, "username"))
        return "Log in";
    if (!strcmp(p, "password"))
        return "Password";
    if (!strcmp(p, "new_password"))
        return "New password";
    if (!strcmp(p, "token"))
        return "Security code";
    if (!strcmp(p, "master_password"))
        return "Master password";
    if (!strcmp(p, "new_master_password"))
        return "Create a master password";
    if (!strcmp(p, "install_path"))
        return "Game folder";
    if (!strcmp(p, "account"))
        return "Choose an account";
    if (!strcmp(p, "confirm_create_dir"))
        return "Create the game folder?";
    if (!strcmp(p, "confirm_remove_encryption"))
        return "Remove encryption?";
    if (!strcmp(p, "confirm_keyring"))
        return "Use the system keyring?";
    return u->label[0] ? u->label : "Please answer";
}

static void prompt_text(const ui *u, char *out, size_t cap)
{
    const char *p = u->purpose;

    if (!strcmp(p, "username"))
        snprintf(out, cap, "Type the username of your game account.");
    else if (!strcmp(p, "password") && u->typed_user[0])
        snprintf(out, cap, "Type the password for %s.", u->typed_user);
    else if (!strcmp(p, "password"))
        snprintf(out, cap, "Type the password of your game account.");
    else if (!strcmp(p, "new_password"))
        snprintf(out, cap, "Type the new password for this account.");
    else if (!strcmp(p, "token"))
        snprintf(out, cap, "Your account asked for a security code. Type the code to continue.");
    else if (!strcmp(p, "master_password"))
        snprintf(out, cap, "Type your master password one last time. Saved accounts no longer need one: they "
                           "move to the app's account file.");
    else if (!strcmp(p, "new_master_password"))
        snprintf(out, cap, "Your saved accounts are encrypted on the SD card with this password. Choose one "
                           "you can remember: it cannot be recovered.");
    else if (!strcmp(p, "install_path"))
        snprintf(out, cap, "Type the folder for the game files.");
    else
        snprintf(out, cap, "%s", u->label);
}

static const char *type_button(const ui *u)
{
    const char *p = u->purpose;

    if (!strcmp(p, "username"))
        return "Type username";
    if (!strcmp(p, "password") || !strcmp(p, "new_password"))
        return "Type password";
    if (!strcmp(p, "token"))
        return "Type code";
    if (!strcmp(p, "master_password") || !strcmp(p, "new_master_password"))
        return "Type master password";
    if (!strcmp(p, "install_path"))
        return "Type folder";
    return "Type answer";
}

const char *ui_screen_title(const ui *u)
{
    switch (u->screen) {
    case SCR_LAST_SESSION: return "The last session";
    case SCR_HOME: return "Play";
    case SCR_PROMPT:
    case SCR_CHOICE:
    case SCR_CONFIRM: return prompt_title(u);
    case SCR_BUSY: return command_title(u->command);
    case SCR_QUEUE: return "Waiting in the queue";
    case SCR_UPDATE: return "Updating the game";
    case SCR_SETTINGS: return "Settings";
    case SCR_INFO: return u->info == INFO_SAVED ? "Saved passwords" : "Storage used";
    case SCR_LICENCES: return "Licences";
    case SCR_LINK: return !strcmp(u->link_url, u->url) && u->back_to == SCR_SETTINGS ? "About this app"
                                                                                       : "Open this page";
    case SCR_ERROR: return "That did not work";
    case SCR_FATAL: return "The launcher stopped";
    case SCR_HANDOFF: return "Starting the game";
    default: return "";
    }
}

// What B does on this screen (0: nothing). B never quits where there is
// anything else to do: a process that quit cannot go back to hbmenu (C9), so
// quitting is a button of its own there.
int ui_back_action(const ui *u)
{
    switch (u->screen) {
    case SCR_FATAL: return ID_QUIT;
    case SCR_PROMPT:
    case SCR_CHOICE:
    case SCR_CONFIRM: return ID_CANCEL;
    case SCR_SETTINGS:
    case SCR_INFO:
    case SCR_LICENCES:
    case SCR_LINK: return ID_BACK;
    case SCR_ERROR:
    case SCR_LAST_SESSION: return ID_OK;
    default: return 0;
    }
}

static const char *back_word(const ui *u)
{
    switch (ui_back_action(u)) {
    case ID_QUIT: return "Quit";
    case ID_CANCEL: return "Cancel";
    case ID_OK: return "OK";
    case ID_BACK: return "Back";
    default: return NULL;
    }
}

// ---- the frame every screen shares ------------------------------------------------
#define MARGIN 96
#define TOP 248        // content starts here (1080p)
#define FOOT 112       // footer height

static int content_w(const ui *u) { return u->w - 2 * S(MARGIN); }
static int foot_y(const ui *u) { return u->h - S(FOOT); }
// Where a screen's buttons sit: one row above the footer.
static int buttons_y(const ui *u) { return foot_y(u) - S(40) - S(96); }

static int pill_width(ui *u, const char *text)
{
    return tk_text_width(TK_BOLD, S(TK_PX_SMALL), text, (int)strlen(text)) + S(36);
}

static void pill(ui *u, tk_canvas *c, int x, int y, const char *text, uint32_t bg, uint32_t fg)
{
    int px = S(TK_PX_SMALL), lh = tk_line_height(TK_BOLD, px);
    int tw = tk_text_width(TK_BOLD, px, text, (int)strlen(text));

    tk_round_rect(c, x, y, tw + S(36), lh + S(12), (lh + S(12)) / 2, bg);
    tk_text(c, TK_BOLD, px, x + S(18), y + S(6), text, (int)strlen(text), fg);
}

static void frame_draw(ui *u, tk_canvas *c, int has_widgets)
{
    int x = S(MARGIN);

    tk_fill(c, 0, 0, u->w, u->h, T->bg);
    // Header: no name in the corner (the owner's request, 2026-12-07); the
    // name, with "unofficial", is in About and the system's title for the app.
    tk_fill(c, 0, 0, u->w, S(112), T->surface);
    if (u->test_redirect)
        pill(u, c, u->w - S(MARGIN) - pill_width(u, "Test server"), S(34), "Test server", T->warn, T->bg);
    if (u->show_frame && u->frame_text[0]) {
        int fpx = S(TK_PX_SMALL);
        int fw = tk_text_width(TK_REGULAR, fpx, u->frame_text, (int)strlen(u->frame_text));
        tk_text(c, TK_REGULAR, fpx, u->w - S(MARGIN) - fw, S(120), u->frame_text, (int)strlen(u->frame_text),
                T->muted);
    }
    // Title.
    const char *title = ui_screen_title(u);
    uint32_t tcol = u->screen == SCR_ERROR || u->screen == SCR_FATAL ? T->danger : T->text;
    tk_text(c, TK_BOLD, S(TK_PX_TITLE), x, S(144), title, (int)strlen(title), tcol);
    // Footer: the hints (B's is a widget: frame_hint()).
    int fy = foot_y(u);
    tk_fill(c, 0, fy, u->w, u->h - fy, T->surface);
    int hy = fy + (S(FOOT) - S(48)) / 2;
    if (has_widgets) {
        tk_hint(c, &u->style, x, hy, "A", "Select");
    } else if (u->screen != SCR_HANDOFF) {
        const char *wait = "Please wait. HOME still works.";
        int spx = S(TK_PX_SMALL);
        tk_text(c, TK_REGULAR, spx, x, fy + (S(FOOT) - tk_line_height(TK_REGULAR, spx)) / 2, wait,
                (int)strlen(wait), T->text);
    }
}

// B's hint in the footer: a touch target that does what B does.
static void frame_hint(ui *u, int has_widgets)
{
    const char *back = back_word(u);
    int hx = S(MARGIN), fy = foot_y(u);
    char label[32];

    if (!back)
        return;
    if (has_widgets)
        hx += tk_hint_width(&u->style, "A", "Select") + S(48);
    snprintf(label, sizeof(label), "B %s", back);
    tk_add(&u->tk, ID_HINT_BACK, TKW_HINT, hx, fy, tk_hint_width(&u->style, "B", back), S(FOOT), TKF_BACK, label,
           NULL);
}

// Status lines, newest at the bottom, as many as fit (wrapped).
static void status_panel(ui *u, tk_canvas *c, int x, int y, int w, int h, int first)
{
    int px = S(TK_PX_BODY), pad = S(28), used = 0, from = u->nstatus;

    tk_round_rect(c, x, y, w, h, S(18), T->surface);
    if (first < 0)
        first = 0;
    while (from > first) {
        int lh = tk_paragraph_height(TK_REGULAR, px, w - 2 * pad, u->status[from - 1].text);
        if (used + lh > h - 2 * pad)
            break;
        used += lh;
        from--;
    }
    int yy = y + pad;
    for (int i = from; i < u->nstatus; i++) {
        const ui_status *s = &u->status[i];
        uint32_t col = !strcmp(s->severity, "error") ? T->danger : !strcmp(s->severity, "warn") ? T->warn : T->text;
        yy += tk_paragraph(c, TK_REGULAR, px, x + pad, yy, w - 2 * pad, 0, s->text, col);
    }
    if (from == u->nstatus) {
        const char *none = "Nothing yet.";
        tk_text(c, TK_REGULAR, px, x + pad, y + pad, none, (int)strlen(none), T->muted);
    }
}

// The spinner and the last status line, after 300 ms without a message.
static void spinner_row(ui *u, tk_canvas *c, int y)
{
    int px = S(TK_PX_BODY), r = S(22), x = S(MARGIN);
    const char *last = u->nstatus ? u->status[u->nstatus - 1].text : "Working...";
    char line[TK_LABEL_MAX];
    int len;

    if (!ui_spinner_shown(u))
        return;
    tk_spinner(c, &u->style, x + r, y + r, r, u->spinner_phase);
    snprintf(line, sizeof(line), "%s", last);
    len = (int)strlen(line);
    while (len > 0 && tk_text_width(TK_REGULAR, px, line, len) > content_w(u) - 3 * r)
        len--;
    tk_text(c, TK_REGULAR, px, x + 3 * r, y + r - tk_line_height(TK_REGULAR, px) / 2, line, len, T->text);
}

// A text in a scroll view (notice, licences): D-pad and drags scroll it.
static void scroll_text(ui *u, tk_canvas *c, int x, int y, int w, int h, const char *text)
{
    int px = S(TK_PX_BODY), pad = S(28);
    int total = tk_paragraph_height(TK_REGULAR, px, w - 2 * pad, text) + 2 * pad;
    int max = total > h ? total - h : 0;
    int *off = &u->scroll[u->screen];
    int flags = 0;

    u->scroll_max[u->screen] = max;
    if (*off > max)
        *off = max;
    if (*off > 0)
        flags |= TKF_MORE_UP;
    if (*off < max)
        flags |= TKF_MORE_DOWN;
    if (max > 0)
        tk_add(&u->tk, ID_SCROLL, TKW_SCROLL, x, y, w, h, flags, "", NULL);
    tk_round_rect(c, x, y, w, h, S(18), T->surface);
    tk_clip(c, x, y + S(6), w, h - S(12));
    tk_paragraph(c, TK_REGULAR, px, x + pad, y + pad - *off, w - 2 * pad, 0, text, T->text);
    tk_unclip(c);
    if (max > 0 && c) {
        // Where in the text the view is: a thin bar at the right.
        int bh = h * h / total, by = y + (h - bh) * *off / max;
        tk_round_rect(c, x + w - S(14), by, S(8), bh, S(4), T->muted);
    }
}

// A list of rows, LIST_ROWS at a time, with buttons to show the others.
typedef void (*row_fn)(ui *u, int index, char *label, size_t cap, char *detail, size_t dcap, int *id);

static int list(ui *u, int x, int y, int w, int count, row_fn fn, int first_flags)
{
    int rh = S(96), gap = S(16), *first = &u->list_first[u->screen];
    int yy = y;

    if (*first > count - 1)
        *first = count - 1;
    if (*first < 0)
        *first = 0;
    if (*first > 0) {
        tk_add(&u->tk, ID_MORE_UP, TKW_BUTTON, x, yy, w, S(72), 0, "Show previous", NULL);
        yy += S(72) + gap;
    }
    for (int i = *first; i < count && i < *first + LIST_ROWS; i++) {
        char label[TK_LABEL_MAX], detail[TK_LABEL_MAX];
        int id = 0;
        fn(u, i, label, sizeof(label), detail, sizeof(detail), &id);
        tk_add(&u->tk, id, TKW_ROW, x, yy, w, rh, i == *first ? first_flags : 0, label, detail);
        yy += rh + gap;
    }
    if (*first + LIST_ROWS < count) {
        tk_add(&u->tk, ID_MORE_DOWN, TKW_BUTTON, x, yy, w, S(72), 0, "Show more", NULL);
        yy += S(72) + gap;
    }
    return yy - y;
}

// ---- screens --------------------------------------------------------------------------

// ---- the drawn home and loading screens (ADR 0031) ------------------------------------
// Design units (1920x1080) for the art (ui_art.c), S() for the toolkit.
#define WHITE tk_rgb(0xff, 0xff, 0xff)
#define TV_GREEN tk_rgb(0x8d, 0xff, 0x7a)
#define TV_DIM tk_rgb(0x5c, 0xb0, 0x50)
#define TV_AMBER tk_rgb(0xff, 0xd8, 0x5c)
#define TV_RED tk_rgb(0xff, 0x86, 0x74)
#define CHALK tk_rgb(0xf4, 0xf8, 0xf0)
#define CHALK_DIM tk_rgb(0xc4, 0xdc, 0xcb)
#define BULLETS "\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2"

static int is_focused(const ui *u, int id) { return u->tk.focus == id; }

// A focus ring around a box (design units).
static void ring_box(ui *u, int x, int y, int w, int h, int r)
{
    art_rrect(x - 11, y - 11, w + 22, h + 22, r + 11, 0);
    art_rrect(x - 4, y - 4, w + 8, h + 8, r + 4, 1);
    art_solid(T->focus);
}

static void ring_disc(ui *u, int cx, int cy, int r)
{
    art_ellipse(cx, cy, r + 11, r + 11, 0);
    art_ellipse(cx, cy, r + 4, r + 4, 1);
    art_solid(T->focus);
}

// The round buttons top left: X quits, - opens the settings.
static void disc_button(ui *u, tk_canvas *c, int id, int cx, int cy, int quit, int flags)
{
    const int r = 40;
    int glyph[4];

    tk_add(&u->tk, id, TKW_BUTTON, S(cx - r - 8), S(cy - r - 8), S(2 * r + 16), S(2 * r + 16), TKF_CUSTOM | flags,
           quit ? "Quit" : "Settings", NULL);
    if (!c)
        return;
    if (is_focused(u, id))
        ring_disc(u, cx, cy, r);
    art_ellipse(cx, cy + 3, r + 4, r + 4, 0);
    art_solid(quit ? tk_rgb(0x14, 0x2c, 0x66) : tk_rgb(0x6e, 0x2c, 0x06));
    art_ellipse(cx, cy, r, r, 0);
    if (quit)
        art_fill(tk_rgb(0x7c, 0xbc, 0xff), tk_rgb(0x24, 0x62, 0xd2), cy - r, cy + r, 255);
    else
        art_fill(tk_rgb(0xff, 0xb4, 0x5c), tk_rgb(0xe0, 0x5c, 0x14), cy - r, cy + r, 255);
    art_ellipse(cx, cy - r / 2, r * 2 / 3, r / 3, 0);
    art_fill(WHITE, WHITE, 0, 0, 70);
    if (quit) {
        int a[4] = { cx - 14, cy - 14, cx + 14, cy + 14 }, b[4] = { cx + 14, cy - 14, cx - 14, cy + 14 };
        art_stroke(a, 2, 11);
        art_stroke(b, 2, 11);
    } else {
        glyph[0] = cx - 16, glyph[1] = cy, glyph[2] = cx + 16, glyph[3] = cy;
        art_stroke(glyph, 2, 11);
    }
    art_solid(tk_rgb(0xf4, 0xf8, 0xff));
}

static void title_bar(ui *u, tk_canvas *c, int loading)
{
    int dis = loading ? TKF_DISABLED : 0;

    disc_button(u, c, ID_QUIT, 112, 98, 1, loading ? TKF_DISABLED : 0);
    disc_button(u, c, ID_SETTINGS, 214, 98, 0, dis | (u->command[0] || u->nsteps ? TKF_DISABLED : 0));
    if (!c)
        return;
    // No name in the corner (the owner's request, 2026-12-07): the
    // project's name, with "unofficial", is in About and the system's own
    // title for the app.
    if (u->test_redirect)
        pill(u, c, S(286), S(78), "Test server", T->warn, T->bg);
    if (u->show_frame && u->frame_text[0])
        tk_text(c, TK_REGULAR, S(24), S(560), S(84), u->frame_text, (int)strlen(u->frame_text), WHITE);
}

// The board: the game's latest news, scrolled with the D-pad or a drag.
static void news_board(ui *u, tk_canvas *c)
{
    int x = S(ART_BOARD_X), y = S(ART_BOARD_Y), w = S(ART_BOARD_W), h = S(ART_BOARD_H);
    const char *title = u->have_news ? u->news_title : "News";
    const char *body = u->have_news ? u->news_body : "The game's latest news shows here once its website answers.";
    int tpx = S(40), mpx = S(24), bpx = S(28);
    int tlh = tk_line_height(TK_BOLD, tpx);
    tk_line lines[6];
    int nl = tk_wrap(TK_BOLD, tpx, title, w, lines, 6);
    int mh = u->have_news && u->news_meta[0] ? tk_paragraph_height(TK_REGULAR, mpx, w, u->news_meta) + S(10) : 0;
    int total = nl * tlh + S(14) + mh + tk_paragraph_height(TK_REGULAR, bpx, w, body) + S(16);
    int max = total > h ? total - h : 0, *off = &u->scroll[SCR_HOME], flags = TKF_CUSTOM;

    u->scroll_max[u->screen] = max;
    u->scroll_max[SCR_HOME] = max;
    if (*off > max)
        *off = max;
    if (*off > 0)
        flags |= TKF_MORE_UP;
    if (*off < max)
        flags |= TKF_MORE_DOWN;
    if (max > 0)
        tk_add(&u->tk, ID_SCROLL, TKW_SCROLL, x, y, w, h, flags, "News", NULL);
    if (!c)
        return;
    const char *note = "NEWS";
    tk_text(c, TK_BOLD, S(26), S(124), S(764), note, (int)strlen(note), tk_rgb(0xb2, 0x3c, 0x22));
    if (is_focused(u, ID_SCROLL) && max > 0)
        ring_box(u, ART_BOARD_X - 12, ART_BOARD_Y - 12, ART_BOARD_W + 24, ART_BOARD_H + 24, 8);
    tk_clip(c, x - S(6), y, w + S(12), h);
    int yy = y - *off;
    for (int i = 0; i < nl; i++) {
        int lw = tk_text_width(TK_BOLD, tpx, title + lines[i].start, lines[i].len);
        tk_text(c, TK_BOLD, tpx, x, yy, title + lines[i].start, lines[i].len, CHALK);
        if (u->have_news)
            tk_fill(c, x, yy + tlh - S(5), lw, S(3), CHALK);
        yy += tlh;
    }
    yy += S(14);
    if (mh) {
        tk_paragraph(c, TK_REGULAR, mpx, x, yy, w, 0, u->news_meta, CHALK_DIM);
        yy += mh;
    }
    tk_paragraph(c, TK_REGULAR, bpx, x, yy, w, 0, body, u->have_news ? CHALK : CHALK_DIM);
    tk_unclip(c);
    if (max > 0) {
        int bh = h * h / total, by = y + (h - bh) * *off / max;
        tk_round_rect(c, x + w + S(14), by, S(6), bh, S(3), CHALK_DIM);
    }
}

typedef struct {
    const char *text;
    uint32_t color;
} tv_line;

// Lines on the television, newest at the bottom, wrapped, as many as fit.
static void tv_text(ui *u, tk_canvas *c, int x, int y, int w, int h, const tv_line *src, int n)
{
    int px = S(26), lh = tk_line_height(TK_REGULAR, px), yy = y + h;

    tk_clip(c, x, y, w, h);
    for (int i = n - 1; i >= 0 && yy > y; i--) {
        tk_line l[4];
        int k = tk_wrap(TK_REGULAR, px, src[i].text, w, l, 4);
        for (int j = k - 1; j >= 0 && yy > y; j--) {
            yy -= lh;
            tk_text(c, TK_REGULAR, px, x, yy, src[i].text + l[j].start, l[j].len, src[i].color);
        }
    }
    tk_unclip(c);
}

// A log line that reports a failure: drawn red on the loading screen.
static int loading_bad(const char *line)
{
    static const char *const marks[] = { "rror", "fail", "Fail", "FAIL", "Traceback", "Exception", "fault" };

    for (size_t i = 0; i < sizeof(marks) / sizeof(marks[0]); i++)
        if (strstr(line, marks[i]))
            return 1;
    return 0;
}

static void tv_screen(ui *u, tk_canvas *c, int loading)
{
    int x = S(ART_TV_X), y = S(ART_TV_Y), w = S(ART_TV_W), h = S(ART_TV_H);
    tv_line lines[UI_LOG + UI_STATUS + 2];
    char state[200], a[48];
    int n = 0, bar = 0;
    long long done = 0, total = 0;

    if (!c)
        return;
    if (loading) {
        for (int i = 0; i < u->nlog; i++)
            lines[n++] = (tv_line){ u->log[i], !strncmp(u->log[i], "Box64:", 6) ? TV_AMBER
                                               : loading_bad(u->log[i]) ? TV_RED : TV_GREEN };
    } else {
        for (int i = 0; i < u->nstatus; i++) {
            const ui_status *st = &u->status[i];
            lines[n++] = (tv_line){ st->text, !strcmp(st->severity, "error") ? TV_RED
                                              : !strcmp(st->severity, "warn") ? TV_AMBER : TV_GREEN };
        }
        state[0] = 0;
        if (u->gone)
            snprintf(state, sizeof(state), "The launcher has stopped.");
        else if (!u->ready && !u->command[0])
            snprintf(state, sizeof(state), u->hello ? "Loading the launcher..."
                                                    : "Starting the launcher...");
        else if (u->command[0] && u->queue_pos >= 0)
            snprintf(state, sizeof(state), "In the queue: %ld ahead of you", u->queue_pos);
        else if (u->command[0] && u->stage[0]) {
            int got = 0;
            for (int i = 0; i < u->nfiles; i++)
                if (!u->files[i].unpack) {
                    done += u->files[i].done;
                    total += u->files[i].total;
                    got += u->files[i].finished;
                }
            ui_format_bytes((long long)u->speed, a, sizeof(a));
            if (u->plan_files > 0)
                snprintf(state, sizeof(state), "Updating: %d of %d files%s%s%s", got, u->plan_files,
                         u->speed > 0 ? ", " : "", u->speed > 0 ? a : "", u->speed > 0 ? "/s" : "");
            else
                snprintf(state, sizeof(state), "Updating: %s", u->file);
            bar = total > 0;
        } else if (!u->command[0] && !u->nsteps)
            snprintf(state, sizeof(state), "Ready.");
        if (state[0])
            lines[n++] = (tv_line){ state, TV_DIM };
    }
    int reserve = bar ? S(28) : 0, sp = ui_spinner_shown(u) || (loading && !u->game_ended) ? S(34) : 0;
    tv_text(u, c, x, y, w - sp, h - reserve, lines, n);
    if (bar) {
        tk_fill(c, x, y + h - S(16), w, S(16), TV_DIM);
        tk_fill(c, x + S(2), y + h - S(14), w - S(4), S(12), tk_rgb(0x0c, 0x20, 0x0b));
        tk_fill(c, x + S(2), y + h - S(14), (int)((long long)(w - S(4)) * done / total), S(12), TV_GREEN);
    }
    if (sp) {
        // The spinner, in the glass's own green.
        int r = S(12), cx = x + w - r, cy = y + S(4) + r;
        for (int k = 0; k < 8; k++) {
            static const int dx[8] = { 0, 7, 10, 7, 0, -7, -10, -7 }, dy[8] = { -10, -7, 0, 7, 10, 7, 0, -7 };
            int on = k == u->spinner_phase;
            tk_disc(c, cx + dx[k] * r / 10, cy + dy[k] * r / 10, S(3), on ? TV_GREEN : TV_DIM);
        }
    }
}

// A field of the form: a dark box with its text, or its name greyed.
static void field(ui *u, tk_canvas *c, int id, int x, int y, int w, int h, const char *text, const char *empty,
                  int flags, const char *label)
{
    tk_add(&u->tk, id, TKW_BUTTON, S(x), S(y), S(w), S(h), TKF_CUSTOM | flags, label, NULL);
    if (!c)
        return;
    if (is_focused(u, id) && !(flags & TKF_DISABLED))
        ring_box(u, x, y, w, h, 10);
    art_rrect(x, y, w, h, 10, 0);
    art_solid(tk_rgb(0x70, 0x74, 0x7e));
    art_rrect(x + 3, y + 3, w - 6, h - 6, 8, 0);
    art_solid(tk_rgb(0x15, 0x16, 0x1a));
    int px = S(34), lh = tk_line_height(TK_REGULAR, px);
    tk_clip(c, S(x + 6), S(y), S(w - 12), S(h));
    if (text[0])
        tk_text(c, TK_REGULAR, px, S(x + 22), S(y) + (S(h) - lh) / 2, text, (int)strlen(text), WHITE);
    else
        tk_text(c, TK_REGULAR, px, S(x + 22), S(y) + (S(h) - lh) / 2, empty, (int)strlen(empty),
                tk_rgb(0x8c, 0x90, 0x9a));
    tk_unclip(c);
}

static void form(ui *u, tk_canvas *c, int loading)
{
    int busy = loading || u->command[0] || u->nsteps;
    int dis = busy ? TKF_DISABLED : 0;
    int complete = u->f_user[0] && u->pass_state != PASS_NONE;
    char dots[64];

    // The password: dots only (rule 4), as many as typed, eight for a saved one.
    dots[0] = 0;
    if (u->pass_state == PASS_SAVED) {
        snprintf(dots, sizeof(dots), "%s", BULLETS);
    } else if (u->pass_state == PASS_TYPED) {
        size_t n = strlen(u->f_pass);
        for (size_t i = 0; i < n && i < 16; i++)
            memcpy(dots + 3 * i, "\xe2\x80\xa2", 4);
    }
    field(u, c, ID_USER, 1080, 684, u->naccounts ? 400 : 470, 80, u->f_user, "Username",
          dis | (!complete && !u->f_user[0] ? TKF_DEFAULT : 0), "Username");
    if (u->naccounts) {
        tk_add(&u->tk, ID_USER_NEXT, TKW_BUTTON, S(1484), S(684), S(66), S(80), TKF_CUSTOM | dis,
               "Next saved account", NULL);
        if (c) {
            if (is_focused(u, ID_USER_NEXT) && !busy)
                ring_box(u, 1490, 694, 54, 60, 8);
            art_rrect(1490, 694, 54, 60, 8, 0);
            art_fill(tk_rgb(0x5c, 0x60, 0x6a), tk_rgb(0x3e, 0x41, 0x49), 694, 754, 255);
            int chev[6] = { 1503, 715, 1531, 715, 1517, 735 };
            art_poly(chev, 3);
            art_solid(WHITE);
        }
    }
    field(u, c, ID_PASS, 1080, 786, 470, 80, dots, "Password",
          dis | (!complete && u->f_user[0] ? TKF_DEFAULT : 0), "Password");
    tk_add(&u->tk, ID_REMEMBER, TKW_TOGGLE, S(1080), S(884), S(320), S(56),
           TKF_CUSTOM | dis | (u->remember ? TKF_ON : 0), "Remember Me", NULL);
    tk_add(&u->tk, ID_LOGIN, TKW_BUTTON, S(1566), S(690), S(222), S(222), TKF_CUSTOM | dis | (complete ? TKF_DEFAULT : 0),
           "GO", NULL);
    if (!c)
        return;
    // Remember Me.
    if (is_focused(u, ID_REMEMBER) && !busy)
        ring_box(u, 1082, 886, 316, 52, 10);
    art_rrect(1090, 890, 42, 42, 8, 0);
    art_solid(u->remember ? tk_rgb(0x2f, 0x7f, 0xe6) : tk_rgb(0x8a, 0x8e, 0x98));
    if (!u->remember) {
        art_rrect(1094, 894, 34, 34, 6, 0);
        art_solid(tk_rgb(0x15, 0x16, 0x1a));
    } else {
        int tick[6] = { 1099, 911, 1108, 921, 1124, 900 };
        art_stroke(tick, 3, 7);
        art_solid(WHITE);
    }
    const char *rm = "Remember Me";
    int rpx = S(32);
    tk_text(c, TK_REGULAR, rpx, S(1150), S(911) - tk_line_height(TK_REGULAR, rpx) / 2, rm, (int)strlen(rm), WHITE);
    // GO: a red button in a gold ring.
    const int cx = 1677, cy = 801;
    if (is_focused(u, ID_LOGIN) && !busy)
        ring_disc(u, cx, cy, 116);
    art_ellipse(cx, cy + 4, 118, 118, 0);
    art_solid(tk_rgb(0x5a, 0x3c, 0x06));
    art_ellipse(cx, cy, 112, 112, 0);
    art_fill(tk_rgb(0xff, 0xe0, 0x62), tk_rgb(0xc4, 0x86, 0x16), cy - 112, cy + 112, 255);
    art_ellipse(cx, cy, 92, 92, 0);
    art_solid(tk_rgb(0x7a, 0x10, 0x08));
    art_ellipse(cx, cy, 88, 88, 0);
    if (busy)
        art_fill(tk_rgb(0xb0, 0x6a, 0x62), tk_rgb(0x7a, 0x3a, 0x34), cy - 88, cy + 88, 255);
    else
        art_fill(tk_rgb(0xff, 0x5a, 0x46), tk_rgb(0xb4, 0x14, 0x0c), cy - 88, cy + 88, 255);
    art_ellipse(cx, cy - 46, 58, 26, 0);
    art_fill(WHITE, WHITE, 0, 0, 60);
    const char *go = "GO";
    int gpx = S(100), gw = tk_text_width(TK_BOLD, gpx, go, 2), gh = tk_line_height(TK_BOLD, gpx);
    int gx = S(cx) - gw / 2, gy = S(cy) - gh / 2 + S(4);
    tk_text(c, TK_BOLD, gpx, gx - S(2), gy - S(2), go, 2, busy ? tk_rgb(0xb8, 0x7e, 0x78) : tk_rgb(0xff, 0x74, 0x62));
    tk_text(c, TK_BOLD, gpx, gx, gy, go, 2, busy ? tk_rgb(0x6a, 0x30, 0x2a) : tk_rgb(0x8c, 0x0e, 0x06));
}

static void drawn(ui *u, tk_canvas *c, int loading)
{
    if (c) {
        const tk_canvas *bg = art_scene(u->w, u->h);
        if (bg)
            memcpy(c->px, bg->px, (size_t)u->w * (size_t)u->h * sizeof(c->px[0]));
        else
            tk_fill(c, 0, 0, u->w, u->h, T->bg);
    }
    art_begin(c, u->h, 1080);
    title_bar(u, c, loading);
    news_board(u, c);
    tv_screen(u, c, loading);
    form(u, c, loading);
}

static void prompt(ui *u, tk_canvas *c)
{
    char text[600];
    int x = S(MARGIN), y = S(TOP), w = content_w(u), by = buttons_y(u);
    int px = S(TK_PX_BODY);

    prompt_text(u, text, sizeof(text));
    y += tk_paragraph(c, TK_REGULAR, px, x, y, S(1400), 0, text, T->text) + S(24);
    if (u->context[0]) {
        const char *from = "From the launcher";
        int pad = S(28);
        int ch = tk_paragraph_height(TK_REGULAR, px, w - 2 * pad, u->context) + 2 * pad + S(44);
        int room = by - S(40) - y - (u->perror[0] ? S(64) : 0);
        if (ch > room)
            ch = room;
        tk_round_rect(c, x, y, w, ch, S(18), T->surface);
        tk_text(c, TK_BOLD, S(TK_PX_SMALL), x + pad, y + S(18), from, (int)strlen(from), T->muted);
        // The launcher's lines, the API's banner among them, verbatim
        // (docs/ui.md, screen 6).
        tk_paragraph(c, TK_REGULAR, px, x + pad, y + S(18) + S(44), w - 2 * pad, ch - S(62) - pad, u->context,
                     T->text);
        y += ch + S(24);
    }
    if (u->perror[0])
        tk_paragraph(c, TK_BOLD, px, x, y, w, S(60), u->perror, T->danger);
    tk_add(&u->tk, ID_TYPE, TKW_BUTTON, x, by, S(560), S(96), TKF_PRIMARY | TKF_DEFAULT, type_button(u), NULL);
    tk_add(&u->tk, ID_CANCEL, TKW_BUTTON, x + S(560) + S(40), by, S(320), S(96), 0, "Cancel", NULL);
}

static void option_row(ui *u, int i, char *label, size_t cap, char *detail, size_t dcap, int *id)
{
    if (u->noptions)
        snprintf(label, cap, "%s", u->options[i].label);
    else
        snprintf(label, cap, "%ld", u->min + i);
    detail[0] = 0;
    (void)dcap;
    *id = ID_OPTION + i;
}

static void choice(ui *u, tk_canvas *c)
{
    int x = S(MARGIN), y = S(TOP), w = content_w(u), by = buttons_y(u);
    int count = u->noptions ? u->noptions : (int)(u->max - u->min + 1);

    if (count < 0)
        count = 0;
    y += tk_paragraph(c, TK_REGULAR, S(TK_PX_BODY), x, y, w, 0, u->label, T->text) + S(24);
    if (u->perror[0])
        y += tk_paragraph(c, TK_BOLD, S(TK_PX_BODY), x, y, w, 0, u->perror, T->danger) + S(16);
    list(u, x, y, S(1100), count, option_row, TKF_DEFAULT);
    tk_add(&u->tk, ID_CANCEL, TKW_BUTTON, x + S(1100) + S(64), y, S(320), S(96), 0, "Cancel", NULL);
    (void)by;
}

static void confirm(ui *u, tk_canvas *c)
{
    int x = S(MARGIN), y = S(TOP), w = content_w(u), by = buttons_y(u);

    y += tk_paragraph(c, TK_REGULAR, S(TK_PX_BODY), x, y, w, 0, u->label, T->text) + S(24);
    if (u->context[0])
        tk_paragraph(c, TK_REGULAR, S(TK_PX_BODY), x, y, w, by - S(40) - y, u->context, T->text);
    tk_add(&u->tk, ID_YES, TKW_BUTTON, x, by, S(320), S(96), TKF_PRIMARY | TKF_DEFAULT, "Yes", NULL);
    tk_add(&u->tk, ID_NO, TKW_BUTTON, x + S(360), by, S(320), S(96), 0, "No", NULL);
}

static void busy(ui *u, tk_canvas *c)
{
    int by = buttons_y(u);

    status_panel(u, c, S(MARGIN), S(TOP), content_w(u), by - S(TOP), u->cmd_first_status);
    spinner_row(u, c, by + S(24));
}

static void queue(ui *u, tk_canvas *c)
{
    char num[32], eta[96];
    int x = S(MARGIN), y = S(TOP), by = buttons_y(u);

    snprintf(num, sizeof(num), u->queue_pos >= 0 ? "%ld" : "...", u->queue_pos);
    if (u->queue_eta < 0)
        snprintf(eta, sizeof(eta), "Estimated wait: not known yet");
    else if (u->queue_eta < 60)
        snprintf(eta, sizeof(eta), "Estimated wait: about %ld second%s", u->queue_eta < 1 ? 1 : u->queue_eta,
                 u->queue_eta <= 1 ? "" : "s");
    else
        snprintf(eta, sizeof(eta), "Estimated wait: about %ld minutes", (u->queue_eta + 59) / 60);
    const char *cap = "Your place in the queue";
    tk_text(c, TK_REGULAR, S(TK_PX_BODY), x, y, cap, (int)strlen(cap), T->muted);
    tk_text(c, TK_BOLD, S(TK_PX_HUGE), x, y + S(40), num, (int)strlen(num), T->accent);
    tk_text(c, TK_REGULAR, S(TK_PX_BODY), x, y + S(190), eta, (int)strlen(eta), T->text);
    status_panel(u, c, x, y + S(264), content_w(u), by - (y + S(264)), u->cmd_first_status);
    spinner_row(u, c, by + S(24));
}

static void update(ui *u, tk_canvas *c)
{
    char a[64], b[64], line[256];
    int x = S(MARGIN), y = S(TOP), w = content_w(u), px = S(TK_PX_BODY), bh = S(32);
    int downloaded = 0, unpack = !strcmp(u->stage, "decompress");

    for (int i = 0; i < u->nfiles; i++)
        downloaded += !u->files[i].unpack && u->files[i].finished;
    snprintf(line, sizeof(line), "%s %s", unpack ? "Unpacking" : "Downloading", u->file);
    tk_text(c, TK_BOLD, px, x, y, line, (int)strlen(line), T->text);
    ui_format_bytes(u->done, a, sizeof(a));
    if (unpack) {
        // Upstream gives no end for unpacking (its total is the compressed
        // size): the bytes so far, and no bar.
        snprintf(line, sizeof(line), "%s unpacked so far", a);
    } else {
        tk_progress(c, &u->style, x, y + S(56), w, bh, (double)u->done, (double)u->total);
        ui_format_bytes(u->total, b, sizeof(b));
        snprintf(line, sizeof(line), "%s of %s", a, b);
    }
    tk_text(c, TK_REGULAR, px, x, y + S(104), line, (int)strlen(line), T->text);

    y += S(200);
    if (u->plan_files > 0)
        snprintf(line, sizeof(line), "All files: %d of %d downloaded", downloaded, u->plan_files);
    else
        snprintf(line, sizeof(line), "Files downloaded so far: %d", downloaded);
    tk_text(c, TK_BOLD, px, x, y, line, (int)strlen(line), T->text);
    tk_progress(c, &u->style, x, y + S(56), w, bh, (double)downloaded, (double)u->plan_files);

    y += S(152);
    if (u->speed > 0) {
        ui_format_bytes((long long)u->speed, a, sizeof(a));
        snprintf(line, sizeof(line), "Download speed: %s per second", a);
    } else {
        snprintf(line, sizeof(line), "Download speed: measuring");
    }
    tk_text(c, TK_REGULAR, px, x, y, line, (int)strlen(line), T->text);
    ui_format_bytes(u->free_space, a, sizeof(a));
    snprintf(line, sizeof(line), "Free space on the SD card: %s", a);
    tk_text(c, TK_REGULAR, px, x, y + S(52), line, (int)strlen(line), T->text);
    spinner_row(u, c, buttons_y(u) + S(24));
}

static void settings(ui *u, tk_canvas *c)
{
    char n[64], store[64];
    int x = S(MARGIN), y = S(TOP) - S(8), w = content_w(u), rh = S(80), gap = S(8);
    int ready = u->ready ? 0 : TKF_DISABLED, none = u->naccounts ? 0 : TKF_DISABLED;

    snprintf(n, sizeof(n), "%d saved", u->naccounts);
    tk_add(&u->tk, ID_STORE, TKW_TOGGLE, x, y, w, rh,
           TKF_DEFAULT | (u->stored_accounts ? TKF_ON : 0) | (u->store_writable ? ready : TKF_DISABLED),
           "Save accounts on this console", NULL);
    y += rh + gap;
    tk_add(&u->tk, ID_CHANGE_PW, TKW_ROW, x, y, w, rh, ready | none, "Change a saved account's password", n);
    y += rh + gap;
    tk_add(&u->tk, ID_REMOVE, TKW_ROW, x, y, w, rh, ready | none, "Remove a saved account", n);
    y += rh + gap;
    tk_add(&u->tk, ID_SAVED, TKW_ROW, x, y, w, rh, 0, "How saved passwords are kept", "Scrambled");
    y += rh + gap;
    tk_add(&u->tk, ID_GAMELOG, TKW_TOGGLE, x, y, w, rh, u->game_log ? TKF_ON : 0, "Keep the game's log", NULL);
    y += rh + gap;
    if (u->storage_state == 2) {
        long long sum = 0;
        for (int i = 0; i < 4; i++)
            sum += u->storage[i] > 0 ? u->storage[i] : 0;
        ui_format_bytes(sum, store, sizeof(store));
    } else {
        snprintf(store, sizeof(store), u->storage_state == 1 ? "Counting..." : "Show");
    }
    tk_add(&u->tk, ID_STORAGE, TKW_ROW, x, y, w, rh, 0, "Storage used", store);
    y += rh + gap;
    tk_add(&u->tk, ID_LICENCES, TKW_ROW, x, y, w, rh, 0, "Licences", NULL);
    y += rh + gap;
    tk_add(&u->tk, ID_ABOUT, TKW_ROW, x, y, w, rh, 0, "About this app", u->version);
    if (u->note[0] && c) {
        // The last change's outcome, over the footer's right side.
        int fpx = S(TK_PX_SMALL), len = (int)strlen(u->note);
        while (len > 0 && tk_text_width(TK_REGULAR, fpx, u->note, len) > S(900))
            len--;
        int tw = tk_text_width(TK_REGULAR, fpx, u->note, len);
        tk_text(c, TK_REGULAR, fpx, u->w - S(MARGIN) - tw,
                foot_y(u) + (S(FOOT) - tk_line_height(TK_REGULAR, fpx)) / 2, u->note, len, T->text);
    }
}

static void info(ui *u, tk_canvas *c)
{
    char text[1024];

    if (u->info == INFO_SAVED) {
        snprintf(text, sizeof(text),
                 "Saved passwords are kept on the SD card in a scrambled file (data/launcher/accounts.nx2), "
                 "with its key beside it. No master password is needed to log in.\n\nThe scrambling keeps "
                 "passwords out of the settings file, the logs and reports, but it is not a lock: anyone who "
                 "has the SD card, or any homebrew app, could read them. To keep no password on the card, turn "
                 "off \"Save accounts on this console\" and remove your saved accounts.");
    } else if (u->storage_state == 2) {
        char d[32], g[32], k[32], l[32];
        ui_format_bytes(u->storage[0], d, sizeof(d));
        ui_format_bytes(u->storage[1], g, sizeof(g));
        ui_format_bytes(u->storage[2], k, sizeof(k));
        ui_format_bytes(u->storage[3], l, sizeof(l));
        snprintf(text, sizeof(text),
                 "In /switch/" APP_NAME "/ on the SD card:\n\nSettings and saved accounts (data): %s\nGame files "
                 "(game): %s\nTemporary files (cache): %s\nLogs (logs): %s",
                 d, g, k, l);
    } else {
        snprintf(text, sizeof(text), "Counting the files in /switch/" APP_NAME "/ on the SD card...");
    }
    tk_paragraph(c, TK_REGULAR, S(TK_PX_BODY), S(MARGIN), S(TOP), S(1500), 0, text, T->text);
    tk_add(&u->tk, ID_BACK, TKW_BUTTON, S(MARGIN), buttons_y(u), S(320), S(96), TKF_DEFAULT, "Back", NULL);
}

static void licences(ui *u, tk_canvas *c)
{
    int by = buttons_y(u);

    scroll_text(u, c, S(MARGIN), S(TOP), content_w(u), by - S(40) - S(TOP), ui_licences_text);
    tk_add(&u->tk, ID_BACK, TKW_BUTTON, S(MARGIN), by, S(320), S(96), 0, "Back", NULL);
}

static void link(ui *u, tk_canvas *c)
{
    char text[1024];
    int x = S(MARGIN), y = S(TOP), qs = S(456), qx = u->w - S(MARGIN) - qs;
    int about = !strcmp(u->link_url, u->url) && u->back_to == SCR_SETTINGS;
    int px = S(TK_PX_BODY), tw = qx - S(64) - x;

    if (about)
        snprintf(text, sizeof(text),
                 "Toontown-Rewritten-NX (unofficial), version %s.\nNot affiliated with Nintendo, Disney or the Toontown "
                 "Rewritten team.\n\nThe source code and the licences are at:",
                 u->version);
    else
        snprintf(text, sizeof(text), "The launcher wants to show this page. There is no web browser here: "
                                     "scan the code with a phone, or type the address on another device.");
    y += tk_paragraph(c, TK_REGULAR, px, x, y, tw, 0, text, T->text) + S(24);
    tk_paragraph(c, TK_BOLD, px, x, y, tw, 0, u->link_url[0] ? u->link_url : "(no address)", T->accent);
    if (u->link_url[0] && c)
        tk_qr(c, qx, S(TOP), qs, u->link_url);
    tk_add(&u->tk, ID_BACK, TKW_BUTTON, x, buttons_y(u), S(320), S(96), TKF_DEFAULT, "Back", NULL);
}

static void error_screen(ui *u, tk_canvas *c)
{
    int x = S(MARGIN), y = S(TOP), w = content_w(u), by = buttons_y(u), pad = S(28);
    const char *said = "The launcher said:";

    tk_text(c, TK_REGULAR, S(TK_PX_BODY), x, y, said, (int)strlen(said), T->text);
    y += S(56);
    tk_round_rect(c, x, y, w, by - S(40) - y, S(18), T->surface);
    tk_paragraph(c, TK_REGULAR, S(TK_PX_BODY), x + pad, y + pad, w - 2 * pad, by - S(40) - y - 2 * pad,
                 u->error_text, T->text);
    tk_add(&u->tk, ID_OK, TKW_BUTTON, x, by, S(320), S(96), TKF_PRIMARY | TKF_DEFAULT, "OK", NULL);
}

static void fatal(ui *u, tk_canvas *c)
{
    int x = S(MARGIN), y = S(TOP), w = content_w(u), by = buttons_y(u);
    const char *after = "Press Quit to go back to the HOME menu. The log is in /switch/" APP_NAME "/logs/.";

    y += tk_paragraph(c, TK_REGULAR, S(TK_PX_BODY), x, y, w, by - S(200) - y,
                      u->fatal_text[0] ? u->fatal_text : "The launcher stopped without a message.", T->text) +
         S(32);
    tk_paragraph(c, TK_REGULAR, S(TK_PX_BODY), x, y, w, 0, after, T->muted);
    tk_add(&u->tk, ID_QUIT, TKW_BUTTON, x, by, S(320), S(96), TKF_DEFAULT, "Quit", NULL);
}

// How the previous session ended, and a report to keep (ADR 0019). The
// report stays on the card until the user shares it: the screen says what
// is in it and what is not.
static void last_session(ui *u, tk_canvas *c)
{
    int x = S(MARGIN), y = S(TOP), w = content_w(u), by = buttons_y(u);
    const char *about = "A report holds that session's log, with passwords, tokens and the play cookie "
                        "removed. It stays on this console, in /switch/" APP_NAME "/logs/, until you share it.";

    y += tk_paragraph(c, TK_REGULAR, S(TK_PX_BODY), x, y, w, 0, u->last_text, T->text) + S(32);
    y += tk_paragraph(c, TK_REGULAR, S(TK_PX_BODY), x, y, w, 0, about, T->muted) + S(32);
    if (u->last_result[0])
        tk_paragraph(c, TK_BOLD, S(TK_PX_BODY), x, y, w, by - S(40) - y, u->last_result, T->text);
    tk_add(&u->tk, ID_REPORT, TKW_BUTTON, x, by, S(420), S(96),
           u->last_result[0] ? TKF_DISABLED : 0, "Save a report", NULL);
    tk_add(&u->tk, ID_OK, TKW_BUTTON, x + S(460), by, S(320), S(96), TKF_PRIMARY | TKF_DEFAULT, "Continue", NULL);
}


static void screen(ui *u, tk_canvas *c)
{
    switch (u->screen) {
    case SCR_LAST_SESSION: last_session(u, c); break;
    case SCR_HOME: drawn(u, c, 0); break;
    case SCR_PROMPT: prompt(u, c); break;
    case SCR_CHOICE: choice(u, c); break;
    case SCR_CONFIRM: confirm(u, c); break;
    case SCR_BUSY: busy(u, c); break;
    case SCR_QUEUE: queue(u, c); break;
    case SCR_UPDATE: update(u, c); break;
    case SCR_SETTINGS: settings(u, c); break;
    case SCR_INFO: info(u, c); break;
    case SCR_LICENCES: licences(u, c); break;
    case SCR_LINK: link(u, c); break;
    case SCR_ERROR: error_screen(u, c); break;
    case SCR_FATAL: fatal(u, c); break;
    case SCR_HANDOFF: drawn(u, c, 1); break;
    default: break;
    }
}

void ui_layout(ui *u, tk_canvas *c)
{
    int has_widgets;

    // The drawn screens (ADR 0031) have no header, title or footer.
    int plain = u->screen != SCR_HOME && u->screen != SCR_HANDOFF;

    // Layout: the screen's widgets, then B's hint (after them, so B finds a
    // screen's own Cancel or Back button first).
    tk_begin(&u->tk);
    screen(u, NULL);
    has_widgets = u->tk.n > 0;
    if (plain)
        frame_hint(u, has_widgets);
    tk_end(&u->tk);
    if (!c)
        return;
    // Drawing: the ground and the frame, the screen's content over them
    // (laid out again, the same way), then the widgets on top.
    if (plain)
        frame_draw(u, c, has_widgets);
    tk_begin(&u->tk);
    screen(u, c);
    if (plain)
        frame_hint(u, has_widgets);
    tk_end(&u->tk);
    tk_draw_widgets(c, &u->tk, &u->style);
}
