// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - the login UI's screens: layout and drawing
// (docs/ui.md). Each screen is laid out the same way whether or not it is
// drawn (c == NULL: layout only, for input), so what a tap or the D-pad
// reaches is always what is on show.
//
// Sizes are written for 1920x1080 and scaled (S()); body text is 32 px and
// nothing is smaller than 28 px at 1080p. Original design (rule 8): plain
// shapes, the bundled font, no artwork.
#include <stdio.h>
#include <string.h>
#include "ui_internal.h"

#define S(v) tk_s(&u->style, (v))
#define T (u->style.theme)

const char *const ui_notice_text =
    "TTR NX2 is an unofficial app made by volunteers. It is not made, approved or supported by "
    "Nintendo, Disney or the Toontown Rewritten team.\n"
    "\n"
    "What it keeps on the SD card, in /switch/ttr-nx2/: its settings, the game files it downloads, "
    "and logs that never contain passwords or codes. If you choose to save accounts, their passwords "
    "are kept there too, in a scrambled file. It is not locked with a password: anyone who has the "
    "SD card, or any homebrew app, could read them. Save accounts only if you accept that.\n"
    "\n"
    "Your console: this app runs as homebrew. Homebrew can damage a console's software, and a "
    "console used for homebrew may lose access to Nintendo's online services. Use this app only if "
    "you accept that risk.\n"
    "\n"
    "Your game account: the Toontown Rewritten team may not support playing on unofficial "
    "platforms. What happens to your account is your responsibility.\n"
    "\n"
    "Passwords and codes you type are sent only to the game's login service. They are never shown "
    "on screen or written to a log.";

const char *const ui_licences_text =
    "TTR NX2 (unofficial): GPL-2.0-only.\n"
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
    case SCR_NOTICE: return "Before you start";
    case SCR_LAST_SESSION: return "The last session";
    case SCR_STARTING: return "Starting the launcher";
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
    int px = S(TK_PX_HEAD), x = S(MARGIN);
    const char *name = "TTR NX2";
    int tw = tk_text_width(TK_BOLD, px, name, (int)strlen(name));

    tk_fill(c, 0, 0, u->w, u->h, T->bg);
    // Header: the name, always with "unofficial" (rule 8).
    tk_fill(c, 0, 0, u->w, S(112), T->surface);
    tk_text(c, TK_BOLD, px, x, S(30), name, (int)strlen(name), T->text);
    pill(u, c, x + tw + S(24), S(34), "unofficial", T->surface_hi, T->text);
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
static void notice(ui *u, tk_canvas *c)
{
    int by = buttons_y(u);

    scroll_text(u, c, S(MARGIN), S(TOP), content_w(u), by - S(40) - S(TOP), ui_notice_text);
    tk_add(&u->tk, ID_ACCEPT, TKW_BUTTON, S(MARGIN), by, S(520), S(96), TKF_PRIMARY | TKF_DEFAULT, "I understand",
           NULL);
    tk_add(&u->tk, ID_QUIT, TKW_BUTTON, S(MARGIN) + S(520) + S(40), by, S(320), S(96), 0, "Quit", NULL);
}

static void starting(ui *u, tk_canvas *c)
{
    int by = buttons_y(u);
    const char *t = u->hello ? "The launcher is loading its modules." : "Starting Python and the launcher.";

    tk_text(c, TK_REGULAR, S(TK_PX_BODY), S(MARGIN), S(TOP), t, (int)strlen(t), T->text);
    status_panel(u, c, S(MARGIN), S(TOP) + S(72), content_w(u), by - S(120) - S(TOP) - S(72), 0);
    spinner_row(u, c, by - S(84));
    tk_add(&u->tk, ID_QUIT, TKW_BUTTON, S(MARGIN), by, S(320), S(96), 0, "Quit", NULL);
}

static void account_row(ui *u, int i, char *label, size_t cap, char *detail, size_t dcap, int *id)
{
    snprintf(label, cap, "Play as %s", u->accounts[i].name);
    snprintf(detail, dcap, "Saved account %d", u->accounts[i].number);
    *id = ID_ACCOUNT + u->accounts[i].number;
}

static void home(ui *u, tk_canvas *c)
{
    int x = S(MARGIN), y = S(TOP), lw = S(1100), rx = x + lw + S(64), rw = u->w - S(MARGIN) - rx;
    int px = S(TK_PX_SMALL), ready = u->ready ? 0 : TKF_DISABLED;

    if (u->stored_accounts && u->naccounts > 0) {
        const char *h = "Saved accounts";
        tk_text(c, TK_BOLD, px, x, y, h, (int)strlen(h), T->muted);
        list(u, x, y + S(56), lw, u->naccounts, account_row, TKF_DEFAULT | ready);
        // Rows of a list that is not ready yet: the flag is set on the first
        // only, so disable them all here.
        if (ready)
            for (int i = 0; i < u->tk.n; i++)
                if (u->tk.w[i].id >= ID_ACCOUNT && u->tk.w[i].id < ID_ACCOUNT + 1000)
                    u->tk.w[i].flags |= TKF_DISABLED;
    } else {
        const char *h = u->stored_accounts ? "No saved accounts yet" : "Log in each time";
        tk_text(c, TK_BOLD, px, x, y, h, (int)strlen(h), T->muted);
        tk_add(&u->tk, ID_LOGIN, TKW_ROW, x, y + S(56), lw, S(96), TKF_DEFAULT | ready, "Log in",
               u->stored_accounts ? "Add an account first" : "Type a username and password");
    }
    tk_add(&u->tk, ID_ADD, TKW_BUTTON, rx, y + S(56), rw, S(96), ready, "Add account", NULL);
    tk_add(&u->tk, ID_SETTINGS, TKW_BUTTON, rx, y + S(56) + S(112), rw, S(96), 0, "Settings", NULL);
    tk_add(&u->tk, ID_QUIT, TKW_BUTTON, rx, y + S(56) + S(224), rw, S(96), 0, "Quit", NULL);
    if (u->note[0])
        tk_paragraph(c, TK_REGULAR, S(TK_PX_BODY), x, buttons_y(u), content_w(u), S(96) + S(40), u->note, T->text);
    else if (!u->ready)
        spinner_row(u, c, buttons_y(u));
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
                 "In /switch/ttr-nx2/ on the SD card:\n\nSettings and saved accounts (data): %s\nGame files "
                 "(game): %s\nTemporary files (cache): %s\nLogs (logs): %s",
                 d, g, k, l);
    } else {
        snprintf(text, sizeof(text), "Counting the files in /switch/ttr-nx2/ on the SD card...");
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
                 "TTR NX2 (unofficial), version %s.\nNot affiliated with Nintendo, Disney or the Toontown "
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
    const char *after = "Press Quit to go back to the HOME menu. The log is in /switch/ttr-nx2/logs/.";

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
                        "removed. It stays on this console, in /switch/ttr-nx2/logs/, until you share it.";

    y += tk_paragraph(c, TK_REGULAR, S(TK_PX_BODY), x, y, w, 0, u->last_text, T->text) + S(32);
    y += tk_paragraph(c, TK_REGULAR, S(TK_PX_BODY), x, y, w, 0, about, T->muted) + S(32);
    if (u->last_result[0])
        tk_paragraph(c, TK_BOLD, S(TK_PX_BODY), x, y, w, by - S(40) - y, u->last_result, T->text);
    tk_add(&u->tk, ID_REPORT, TKW_BUTTON, x, by, S(420), S(96),
           u->last_result[0] ? TKF_DISABLED : 0, "Save a report", NULL);
    tk_add(&u->tk, ID_OK, TKW_BUTTON, x + S(460), by, S(320), S(96), TKF_PRIMARY | TKF_DEFAULT, "Continue", NULL);
}

static void handoff(ui *u, tk_canvas *c)
{
    const char *t = "Handing over to the game. This screen closes now.";

    tk_text(c, TK_REGULAR, S(TK_PX_BODY), S(MARGIN), S(TOP), t, (int)strlen(t), T->text);
}

static void screen(ui *u, tk_canvas *c)
{
    switch (u->screen) {
    case SCR_NOTICE: notice(u, c); break;
    case SCR_LAST_SESSION: last_session(u, c); break;
    case SCR_STARTING: starting(u, c); break;
    case SCR_HOME: home(u, c); break;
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
    case SCR_HANDOFF: handoff(u, c); break;
    default: break;
    }
}

void ui_layout(ui *u, tk_canvas *c)
{
    int has_widgets;

    // Layout: the screen's widgets, then B's hint (after them, so B finds a
    // screen's own Cancel or Back button first).
    tk_begin(&u->tk);
    screen(u, NULL);
    has_widgets = u->tk.n > 0;
    frame_hint(u, has_widgets);
    tk_end(&u->tk);
    if (!c)
        return;
    // Drawing: the ground and the frame, the screen's content over them
    // (laid out again, the same way), then the widgets on top.
    frame_draw(u, c, has_widgets);
    tk_begin(&u->tk);
    screen(u, c);
    frame_hint(u, has_widgets);
    tk_end(&u->tk);
    tk_draw_widgets(c, &u->tk, &u->style);
}
