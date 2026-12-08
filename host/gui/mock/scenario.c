// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the login UI's headless test runner (Mac mock
// build and CI; ADR 0013, docs/ui.md "Tests").
//
//   gui-scenario --out DIR --log FILE SCENARIO.scn...
//       each scenario plays the guest's side of the protocol through the mock
//       bridge, presses buttons, taps, types into the mock keyboard, asserts
//       and writes PNGs (DIR/<name>.png), with a fresh UI and data folder;
//   gui-scenario --out DIR --log FILE --stdio SCRIPT.scn
//       the guest is real: its lines come on stdin and the UI's go to stdout
//       (tests/gui relays them to the adapter); the script only drives the
//       user's side and waits for screens ("await").
//
// Script lines (# comments):
//   config notice-accepted          (kept for old scripts: there is no notice now)
//   config last-session "<text>"    before the UI starts: the previous session
//                                   did not end cleanly (ADR 0019)
//   config report ok|fails          what "Save a report" does (default ok)
//   guest <json>                    a line from the guest
//   guest-gone <text>               the guest's pipe closed
//   press A|B|UP|DOWN|LEFT|RIGHT|PLUS|MINUS
//   tap "<label>"                   a tap on the widget with that label
//   tap-at X Y | drag X Y X2 Y2     touch, in framebuffer pixels
//   keyboard "<text>" | keyboard cancel     the next keyboard's outcome
//   wait MS | sleep MS              frames for MS / HOME or sleep for MS
//   size W H | theme dark|light | free-space N | storage D G C L
//   frame-text "<text>" | release | contrast
//   loading hold|go                 whether the game wants the screen yet
//                                   (after the handoff; default go: at once)
//   log-line "<text>"               a line of the runtime's log, for the
//                                   loading screen
//   counts BLOCKS BYTES             Box64's recompiler so far
//   snap <name>                     DIR/<name>.png
//   expect screen <name> | focus "<label>" | text "<s>" | no-text "<s>"
//   expect keyboard password|username|text | keyboard-calls N
//   expect sent <fragment>...       the next line the UI sent holds them all
//   expect nothing-sent | spinner on|off | release | quit | handoff-answered
//   expect widget "<label>" enabled|disabled|on|off
//   await screen <name> [seconds]   (--stdio) frames until that screen
//   await eof [seconds]             (--stdio) frames until the guest closes
//
// --secrets FILE: every text typed into a password-mode keyboard, one per
// line, for the leak test (tests/gui; test values only).
//
// Rule 4, enforced here for every run: a keyboard opened for a `secret`
// prompt in any mode but password fails the run, and the transcript (the
// log) never holds a secret answer: it says "[REDACTED secret answer]".
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE   // mkdtemp, usleep on macOS
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../gq.h"
#include "../json.h"
#include "../ui.h"
#include "log.h"

#define MAX_SENT 512
#define MAX_KBD 32
#define FRAME_NS 16666667ULL

static struct {
    ui *u;
    tk_canvas canvas;
    int w, h, dark;
    uint64_t clock;
    int real_clock;
    char data_dir[512], out_dir[512];
    const char *file;
    int line, failed, stdio, notice_ok, report_fails, reports;
    char last_session[512];
    struct {
        char *text;
        int secret, consumed;
    } sent[MAX_SENT];
    int nsent;
    struct {
        char text[256];
        int cancel;
    } kbd[MAX_KBD];
    int nkbd, kbd_calls;
    char kbd_mode[16];
    char prompt_kind[16];
    long long free_space, storage[4];
    int last_flags, quit, released;
    int hold_display;
    char tap[64][160];
    int ntap;
    unsigned long long blocks, bytes;
    gq inbound;
    int snaps, eof;
} R;

static FILE *secrets_out;   // --secrets: what was typed for secret prompts (tests only)

static void fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void fail(const char *fmt, ...)
{
    va_list ap;

    if (R.failed)
        return;
    R.failed = 1;
    fprintf(stderr, "FAIL %s:%d: ", R.file, R.line);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

static uint64_t mono(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static uint64_t clock_now(void) { return R.real_clock ? mono() : R.clock; }
static uint64_t host_now(void *ctx) { (void)ctx; return clock_now(); }

// ---- the mock host --------------------------------------------------------------
static void host_send(void *ctx, const char *line, size_t len, int secret)
{
    (void)ctx;
    if (R.stdio) {
        fwrite(line, 1, len, stdout);
        fputc('\n', stdout);
        fflush(stdout);
    }
    if (R.nsent == MAX_SENT) {
        fail("more than %d lines sent", MAX_SENT);
        return;
    }
    R.sent[R.nsent].text = strndup(line, len);
    R.sent[R.nsent].secret = secret;
    R.sent[R.nsent].consumed = 0;
    R.nsent++;
    if (secret)
        log_printf("mock: -> (a secret answer, not shown)\n");
    else
        log_printf("mock: -> %.*s\n", (int)len, line);
}

static int host_keyboard(void *ctx, const ui_kbd_request *req, char *out, size_t cap)
{
    const char *mode = req->mode == UI_KBD_PASSWORD ? "password" : req->mode == UI_KBD_USERNAME ? "username" : "text";

    (void)ctx;
    R.kbd_calls++;
    snprintf(R.kbd_mode, sizeof(R.kbd_mode), "%s", mode);
    log_printf("mock: keyboard opened in %s mode (purpose=%s)\n", mode, req->purpose);
    if (!strcmp(R.prompt_kind, "secret") && req->mode != UI_KBD_PASSWORD)
        fail("a secret prompt opened the keyboard in %s mode", mode);
    if (!R.nkbd) {
        fail("the keyboard opened with no scripted answer");
        return 0;
    }
    int cancel = R.kbd[0].cancel;
    if (!cancel) {
        if ((int)strlen(R.kbd[0].text) > req->max_length)
            fail("the scripted text is longer than the prompt's max_length %d", req->max_length);
        snprintf(out, cap, "%s", R.kbd[0].text);
        if (req->mode == UI_KBD_PASSWORD && secrets_out)
            fprintf(secrets_out, "%s\n", R.kbd[0].text);
    }
    gq_wipe(R.kbd[0].text, sizeof(R.kbd[0].text));
    memmove(&R.kbd[0], &R.kbd[1], sizeof(R.kbd[0]) * (size_t)(R.nkbd - 1));
    R.nkbd--;
    return cancel ? 0 : 1;
}

static long long host_free(void *ctx) { (void)ctx; return R.free_space; }
static int host_save_report(void *ctx, char *where, size_t cap)
{
    (void)ctx;
    R.reports++;
    log_printf("mock: save report (%s)\n", R.report_fails ? "fails" : "ok");
    if (R.report_fails)
        return -1;
    snprintf(where, cap, "/switch/Toontown-Rewritten-NX/logs/report-%d.txt", R.reports);
    return 0;
}
static int host_log_line(void *ctx, uint64_t *seq, char *out, size_t cap)
{
    (void)ctx;
    if (*seq >= (uint64_t)R.ntap)
        return 0;
    snprintf(out, cap, "%s", R.tap[*seq]);
    (*seq)++;
    return 1;
}
static void host_counts(void *ctx, unsigned long long *blocks, unsigned long long *bytes)
{
    (void)ctx;
    *blocks = R.blocks;
    *bytes = R.bytes;
}
static int host_display_wanted(void *ctx) { (void)ctx; return !R.hold_display; }
static void host_storage_start(void *ctx) { (void)ctx; }
static int host_storage_poll(void *ctx, long long out[4])
{
    (void)ctx;
    memcpy(out, R.storage, sizeof(R.storage));
    return 1;
}

// ---- frames -------------------------------------------------------------------------
static void note_guest(const char *line)
{
    json_doc *d = json_parse(line, strlen(line));
    const char *type = json_str(json_root(d), "type", "");

    if (!strcmp(type, "prompt"))
        snprintf(R.prompt_kind, sizeof(R.prompt_kind), "%s", json_str(json_root(d), "kind", ""));
    json_free(d);
}

static void ensure_ui(void);

static void frame(void)
{
    gq_item *it;

    ensure_ui();
    while ((it = gq_pop(&R.inbound))) {
        if (!it->len && it->flags) {
            R.eof = 1;
            ui_guest_gone(R.u, "the guest closed its end");
            gq_free(it);
            continue;
        }
        note_guest(it->text);
        log_printf("mock: <- %s\n", it->text);
        ui_guest_line(R.u, it->text, it->len);
        gq_free(it);
    }
    int flags = ui_tick(R.u);
    R.last_flags = flags;
    if (flags & UI_QUIT)
        R.quit = 1;
    if ((flags & UI_REDRAW) && R.canvas.px)
        ui_render(R.u, &R.canvas);
    if (R.real_clock)
        usleep(FRAME_NS / 1000);
    else
        R.clock += FRAME_NS;
}

static void ensure_ui(void)
{
    ui_host host = {
        .ctx = NULL, .send = host_send, .keyboard = host_keyboard, .free_space = host_free,
        .storage_start = host_storage_start, .storage_poll = host_storage_poll, .now_ns = host_now,
        .save_report = host_save_report, .log_line = host_log_line, .loading_counts = host_counts,
        .display_wanted = host_display_wanted,
    };
    ui_config cfg = {
        .width = R.w, .height = R.h, .dark = R.dark, .data_dir = R.data_dir,
        .version = "0.6.0 (mock)", .project_url = "https://github.com/adobro020/Toontown-Rewritten-NX",
        .last_session = R.last_session[0] ? R.last_session : NULL,
    };

    if (R.u)
        return;
    if (tk_canvas_init(&R.canvas, R.w, R.h)) {
        fail("no memory for the canvas");
        exit(2);
    }
    R.u = ui_create(&host, &cfg);
    if (!R.u) {
        fail("ui_create failed (fonts?)");
        exit(2);
    }
    ui_render(R.u, &R.canvas);
}

// ---- the script -----------------------------------------------------------------------
// Splits on spaces outside double quotes; quotes removed, \" and \\ kept as
// the character.
static int split(char *s, char **out, int max)
{
    int n = 0;
    char *w = s, *o = s;

    while (*w && n < max) {
        while (*w == ' ' || *w == '\t')
            w++;
        if (!*w)
            break;
        out[n++] = o;
        int quoted = 0;
        while (*w && (quoted || (*w != ' ' && *w != '\t'))) {
            if (*w == '"') {
                quoted = !quoted;
                w++;
                continue;
            }
            if (quoted && *w == '\\' && w[1]) {
                w++;
            }
            *o++ = *w++;
        }
        if (*w)
            w++;
        *o++ = 0;
    }
    return n;
}

// Splits on spaces outside double quotes, keeping the quotes (fragments of
// JSON for "expect sent", as tools/drive.py and protodrive.c read them).
static int split_raw(char *s, char **out, int max)
{
    int n = 0, quoted = 0;
    char *w = NULL;

    for (char *p = s;; p++) {
        if (!*p || ((*p == ' ' || *p == '\t') && !quoted)) {
            if (w && n < max)
                out[n++] = w;
            w = NULL;
            if (!*p)
                break;
            *p = 0;
            continue;
        }
        if (!w)
            w = p;
        if (*p == '\\' && quoted && p[1])
            p++;
        else if (*p == '"')
            quoted = !quoted;
    }
    return n;
}

static void touch(tk_input_kind kind, int x, int y)
{
    tk_input in = { .kind = kind, .x = x, .y = y };

    ensure_ui();
    ui_input(R.u, &in);
    frame();
}

static void press(const char *b)
{
    static const struct {
        const char *name;
        tk_input_kind kind;
    } keys[] = { { "A", TK_IN_A }, { "B", TK_IN_B }, { "UP", TK_IN_UP }, { "DOWN", TK_IN_DOWN },
                 { "LEFT", TK_IN_LEFT }, { "RIGHT", TK_IN_RIGHT }, { "PLUS", TK_IN_PLUS }, { "MINUS", TK_IN_MINUS } };

    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if (!strcmp(keys[i].name, b)) {
            tk_input in = { .kind = keys[i].kind };
            ensure_ui();
            ui_input(R.u, &in);
            frame();
            return;
        }
    fail("unknown button %s", b);
}

static const tk_widget *widget(const char *label)
{
    ensure_ui();
    const tk_widget *w = tk_find_label(ui_widgets(R.u), label);

    if (!w)
        fail("no widget labelled \"%s\" on screen %s", label, ui_screen_name(R.u));
    return w;
}

static void snap(const char *name)
{
    char path[1100];

    ensure_ui();
    ui_render(R.u, &R.canvas);
    snprintf(path, sizeof(path), "%s/%s.png", R.out_dir, name);
    if (tk_write_png(&R.canvas, path))
        fail("cannot write %s", path);
    R.snaps++;
}

static void expect(char **a, int n)
{
    const char *what = n > 1 ? a[1] : "";

    ensure_ui();
    if (!strcmp(what, "screen")) {
        if (n < 3 || strcmp(ui_screen_name(R.u), a[2]))
            fail("screen is %s, expected %s", ui_screen_name(R.u), n > 2 ? a[2] : "?");
    } else if (!strcmp(what, "focus")) {
        const tk_ui *t = ui_widgets(R.u);
        const tk_widget *w = tk_find(t, t->focus);
        if (n < 3 || !w || strcmp(w->label, a[2]))
            fail("focus is on \"%s\", expected \"%s\"", w ? w->label : "(nothing)", n > 2 ? a[2] : "?");
    } else if (!strcmp(what, "text") || !strcmp(what, "no-text")) {
        ui_render(R.u, &R.canvas);
        int seen = n > 2 && tk_seen(a[2]);
        if (!strcmp(what, "text") ? !seen : seen)
            fail("text \"%s\" %s on screen %s", n > 2 ? a[2] : "?", seen ? "is" : "is not", ui_screen_name(R.u));
    } else if (!strcmp(what, "keyboard")) {
        if (n < 3 || strcmp(R.kbd_mode, a[2]))
            fail("last keyboard mode %s, expected %s", R.kbd_mode[0] ? R.kbd_mode : "(none)", n > 2 ? a[2] : "?");
    } else if (!strcmp(what, "keyboard-calls")) {
        if (n < 3 || R.kbd_calls != atoi(a[2]))
            fail("%d keyboard call(s), expected %s", R.kbd_calls, n > 2 ? a[2] : "?");
    } else if (!strcmp(what, "sent")) {
        int k = 0;
        while (k < R.nsent && R.sent[k].consumed)
            k++;
        if (k == R.nsent) {
            fail("nothing sent (expected a line with %s)", n > 2 ? a[2] : "?");
            return;
        }
        R.sent[k].consumed = 1;
        for (int i = 2; i < n; i++)
            if (!strstr(R.sent[k].text, a[i])) {
                if (R.sent[k].secret)
                    fail("the secret answer does not hold an expected fragment");
                else
                    fail("sent %s, without %s", R.sent[k].text, a[i]);
            }
    } else if (!strcmp(what, "nothing-sent")) {
        for (int k = 0; k < R.nsent; k++)
            if (!R.sent[k].consumed)
                fail("sent %s", R.sent[k].secret ? "(a secret answer)" : R.sent[k].text);
    } else if (!strcmp(what, "spinner")) {
        int want = n > 2 && !strcmp(a[2], "on");
        if (ui_spinner_shown(R.u) != want)
            fail("spinner %s", want ? "not shown" : "shown");
    } else if (!strcmp(what, "release")) {
        if (!(R.last_flags & UI_RELEASE))
            fail("the UI did not ask for the GPU's release");
    } else if (!strcmp(what, "quit")) {
        if (!R.quit)
            fail("the UI did not quit");
    } else if (!strcmp(what, "handoff-answered")) {
        if (!ui_handoff_answered(R.u))
            fail("the handoff was not answered");
    } else if (!strcmp(what, "widget")) {
        const tk_widget *w = n > 3 ? widget(a[2]) : NULL;
        int disabled = w && (w->flags & TKF_DISABLED);
        int on = w && (w->flags & TKF_ON);
        if (w && (!strcmp(a[3], "on") || !strcmp(a[3], "off"))) {
            if (on != !strcmp(a[3], "on"))
                fail("toggle \"%s\" is %s", a[2], on ? "on" : "off");
        } else if (w && (!strcmp(a[3], "enabled") ? disabled : !disabled))
            fail("widget \"%s\" is %s", a[2], disabled ? "disabled" : "enabled");
    } else {
        fail("unknown expectation %s", what);
    }
}

static void await_screen(const char *name, int seconds)
{
    uint64_t until = clock_now() + (uint64_t)seconds * 1000000000ULL;

    ensure_ui();
    while (strcmp(ui_screen_name(R.u), name)) {
        if (clock_now() > until) {
            fail("screen %s did not come within %d s (now %s)", name, seconds, ui_screen_name(R.u));
            return;
        }
        frame();
    }
}

static void step(char *text)
{
    char *a[16];
    int n, quoted;

    while (*text == ' ')
        text++;
    if (!*text || *text == '#')
        return;
    if (!strncmp(text, "guest ", 6)) {
        ensure_ui();
        gq_push(&R.inbound, text + 6, strlen(text + 6), 0);
        frame();
        return;
    }
    if (!strncmp(text, "guest-gone ", 11)) {
        ensure_ui();
        ui_guest_gone(R.u, text + 11);
        frame();
        return;
    }
    quoted = strchr(text, '"') != NULL;
    if (!strncmp(text, "expect sent ", 12)) {
        n = split_raw(text, a, 16);
        expect(a, n);
        return;
    }
    n = split(text, a, 16);
    if (!n)
        return;
    if (!strcmp(a[0], "config") && n > 1 && !strcmp(a[1], "notice-accepted")) {
        if (R.u)
            fail("config after the UI started");
        R.notice_ok = 1;
    } else if (!strcmp(a[0], "config") && n > 2 && !strcmp(a[1], "last-session")) {
        if (R.u)
            fail("config after the UI started");
        snprintf(R.last_session, sizeof(R.last_session), "%s", a[2]);
    } else if (!strcmp(a[0], "config") && n > 2 && !strcmp(a[1], "report")) {
        R.report_fails = !strcmp(a[2], "fails");
    } else if (!strcmp(a[0], "press") && n > 1) {
        press(a[1]);
    } else if (!strcmp(a[0], "tap") && n > 1) {
        const tk_widget *w = widget(a[1]);
        if (w) {
            touch(TK_IN_TOUCH_DOWN, w->x + w->w / 2, w->y + w->h / 2);
            touch(TK_IN_TOUCH_UP, w->x + w->w / 2, w->y + w->h / 2);
        }
    } else if (!strcmp(a[0], "tap-at") && n > 2) {
        touch(TK_IN_TOUCH_DOWN, atoi(a[1]), atoi(a[2]));
        touch(TK_IN_TOUCH_UP, atoi(a[1]), atoi(a[2]));
    } else if (!strcmp(a[0], "drag") && n > 4) {
        int x0 = atoi(a[1]), y0 = atoi(a[2]), x1 = atoi(a[3]), y1 = atoi(a[4]);
        touch(TK_IN_TOUCH_DOWN, x0, y0);
        for (int i = 1; i <= 8; i++)
            touch(TK_IN_TOUCH_MOVE, x0 + (x1 - x0) * i / 8, y0 + (y1 - y0) * i / 8);
        touch(TK_IN_TOUCH_UP, x1, y1);
    } else if (!strcmp(a[0], "keyboard") && n > 1) {
        if (R.nkbd == MAX_KBD) {
            fail("too many keyboard answers queued");
            return;
        }
        R.kbd[R.nkbd].cancel = !strcmp(a[1], "cancel") && !quoted;
        snprintf(R.kbd[R.nkbd].text, sizeof(R.kbd[0].text), "%s", R.kbd[R.nkbd].cancel ? "" : a[1]);
        R.nkbd++;
    } else if (!strcmp(a[0], "wait") && n > 1) {
        uint64_t until = clock_now() + (uint64_t)atoi(a[1]) * 1000000ULL;
        while (clock_now() < until)
            frame();
    } else if (!strcmp(a[0], "sleep") && n > 1) {
        ensure_ui();
        uint64_t gap = (uint64_t)atoi(a[1]) * 1000000ULL;
        if (!R.real_clock)
            R.clock += gap;
        ui_resumed(R.u, gap);
        frame();
    } else if (!strcmp(a[0], "size") && n > 2) {
        R.w = atoi(a[1]);
        R.h = atoi(a[2]);
        if (R.u) {
            tk_canvas_free(&R.canvas);
            tk_canvas_init(&R.canvas, R.w, R.h);
            ui_resize(R.u, R.w, R.h);
            frame();
        }
    } else if (!strcmp(a[0], "theme") && n > 1) {
        R.dark = !strcmp(a[1], "dark");
        if (R.u) {
            ui_set_dark(R.u, R.dark);
            frame();
        }
    } else if (!strcmp(a[0], "free-space") && n > 1) {
        R.free_space = atoll(a[1]);
    } else if (!strcmp(a[0], "storage") && n > 4) {
        for (int i = 0; i < 4; i++)
            R.storage[i] = atoll(a[1 + i]);
    } else if (!strcmp(a[0], "frame-text") && n > 1) {
        ensure_ui();
        ui_set_frame_text(R.u, a[1]);
        frame();
    } else if (!strcmp(a[0], "release")) {
        ensure_ui();
        // What the console does here: fonts, textures, the GL context and
        // the window surface go (nx/gui_nx.c), then the answer.
        size_t freed = tk_text_release();
        log_printf("mock: released the GPU and %zu bytes of glyphs\n", freed);
        ui_released(R.u);
        R.released = 1;
        tk_text_init();
    } else if (!strcmp(a[0], "game-ended")) {
        ensure_ui();
        ui_game_ended(R.u);
        frame();
    } else if (!strcmp(a[0], "loading") && n > 1) {
        R.hold_display = !strcmp(a[1], "hold");
    } else if (!strcmp(a[0], "log-line") && n > 1) {
        if (R.ntap < 64)
            snprintf(R.tap[R.ntap++], sizeof(R.tap[0]), "%s", a[1]);
    } else if (!strcmp(a[0], "counts") && n > 2) {
        R.blocks = strtoull(a[1], NULL, 10);
        R.bytes = strtoull(a[2], NULL, 10);
    } else if (!strcmp(a[0], "contrast")) {
        const tk_theme *themes[] = { &tk_dark, &tk_light };
        for (int i = 0; i < 2; i++) {
            const char *which = "";
            double r = tk_theme_min_contrast(themes[i], &which);
            printf("contrast %s: lowest %.2f:1 (%s)\n", themes[i]->name, r, which);
            if (r < 4.5)
                fail("theme %s: %s is %.2f:1, below 4.5:1", themes[i]->name, which, r);
        }
    } else if (!strcmp(a[0], "snap") && n > 1) {
        snap(a[1]);
    } else if (!strcmp(a[0], "expect")) {
        expect(a, n);
    } else if (!strcmp(a[0], "await") && n > 2 && !strcmp(a[1], "screen")) {
        await_screen(a[2], n > 3 ? atoi(a[3]) : 60);
    } else if (!strcmp(a[0], "await") && n > 2 && !strcmp(a[1], "text")) {
        // The login screen shows the launcher's lines on the television:
        // waiting for a line, as for a screen.
        uint64_t until = clock_now() + (uint64_t)(n > 3 ? atoi(a[3]) : 60) * 1000000000ULL;
        for (;;) {
            frame();
            ui_render(R.u, &R.canvas);
            if (tk_seen(a[2]))
                break;
            if (clock_now() > until) {
                fail("text \"%s\" did not come (screen %s)", a[2], ui_screen_name(R.u));
                break;
            }
        }
    } else if (!strcmp(a[0], "await") && n > 1 && !strcmp(a[1], "eof")) {
        uint64_t until = clock_now() + (uint64_t)(n > 2 ? atoi(a[2]) : 60) * 1000000000ULL;
        while (!R.eof && clock_now() < until)
            frame();
        if (!R.eof)
            fail("the guest did not close its end");
    } else {
        fail("unknown step: %s", a[0]);
    }
}

static void reset(const char *file)
{
    char tmpl[480];
    const char *tmp = getenv("TMPDIR");

    if (R.u)
        ui_destroy(R.u);
    tk_canvas_free(&R.canvas);
    for (int i = 0; i < R.nsent; i++) {
        gq_wipe(R.sent[i].text, strlen(R.sent[i].text));
        free(R.sent[i].text);
    }
    gq_destroy(&R.inbound);
    memset(&R, 0, sizeof(R));
    gq_init(&R.inbound);
    R.file = file;
    R.w = 1920;
    R.h = 1080;
    R.dark = 1;
    R.clock = 1000000000ULL;
    R.free_space = 23456789012LL;
    snprintf(tmpl, sizeof(tmpl), "%s/gui-scenario-XXXXXX", tmp && *tmp ? tmp : "/tmp");
    if (!mkdtemp(tmpl)) {
        perror("mkdtemp");
        exit(2);
    }
    snprintf(R.data_dir, sizeof(R.data_dir), "%s", tmpl);
}

static void cleanup_data(void)
{
    char path[600];

    snprintf(path, sizeof(path), "%s/ui.json", R.data_dir);
    remove(path);
    rmdir(R.data_dir);
}

static int run_file(const char *path, const char *out)
{
    FILE *f = fopen(path, "r");
    char line[17000];
    int steps = 0;

    if (!f) {
        fprintf(stderr, "FAIL %s: cannot open\n", path);
        return 1;
    }
    reset(path);
    snprintf(R.out_dir, sizeof(R.out_dir), "%s", out);
    log_printf("mock: scenario %s\n", path);
    while (!R.failed && fgets(line, sizeof(line), f)) {
        size_t n = strlen(line);
        R.line++;
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
            line[--n] = 0;
        step(line);
        steps++;
    }
    fclose(f);
    if (!R.failed)
        for (int k = 0; k < R.nkbd; k++)
            fail("a scripted keyboard answer was never used");
    printf("%s %s (%d steps, %d snapshot(s))\n", R.failed ? "FAIL" : "PASS", path, steps, R.snaps);
    cleanup_data();
    return R.failed;
}

// --stdio: the guest's lines on stdin, read by a thread (as the console's
// pipe reader does) into the inbound queue.
static void *reader(void *arg)
{
    char line[17000];

    (void)arg;
    while (fgets(line, sizeof(line), stdin)) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
            line[--n] = 0;
        gq_push(&R.inbound, line, n, 0);
    }
    gq_push(&R.inbound, "", 0, 1);   // end of input
    return NULL;
}

static int run_stdio(const char *path, const char *out)
{
    FILE *f = fopen(path, "r");
    char line[17000];
    pthread_t th;
    int rc;

    if (!f) {
        fprintf(stderr, "FAIL %s: cannot open\n", path);
        return 1;
    }
    reset(path);
    R.stdio = 1;
    R.real_clock = 1;
    snprintf(R.out_dir, sizeof(R.out_dir), "%s", out);
    pthread_create(&th, NULL, reader, NULL);
    pthread_detach(th);
    while (!R.failed && fgets(line, sizeof(line), f)) {
        size_t n = strlen(line);
        R.line++;
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
            line[--n] = 0;
        step(line);
    }
    fclose(f);
    rc = R.failed;
    fprintf(stderr, "%s %s (stdio)\n", rc ? "FAIL" : "PASS", path);
    fclose(stdout);   // the host's end closes: the adapter exits
    return rc;
}

static uint64_t log_clock(void) { return clock_now() - 1000000000ULL; }

int main(int argc, char **argv)
{
    const char *out = ".", *logpath = NULL;
    int stdio = 0, failed = 0, first = 1;

    for (; first < argc && argv[first][0] == '-'; first++) {
        if (!strcmp(argv[first], "--out") && first + 1 < argc)
            out = argv[++first];
        else if (!strcmp(argv[first], "--log") && first + 1 < argc)
            logpath = argv[++first];
        else if (!strcmp(argv[first], "--stdio"))
            stdio = 1;
        else if (!strcmp(argv[first], "--secrets") && first + 1 < argc) {
            secrets_out = fopen(argv[++first], "w");
            if (!secrets_out)
                return 2;
        }
        else {
            fprintf(stderr, "usage: gui-scenario [--out DIR] [--log FILE] [--stdio] SCENARIO...\n");
            return 2;
        }
    }
    mkdir(out, 0755);
    log_init(log_clock);
    if (logpath && log_open_file(logpath)) {
        fprintf(stderr, "cannot open %s\n", logpath);
        return 2;
    }
    gq_init(&R.inbound);
    if (stdio)
        return first < argc ? run_stdio(argv[first], out) : 2;
    for (int i = first; i < argc; i++)
        failed += run_file(argv[i], out);
    printf("scenarios: %d passed, %d failed, of %d\n", argc - first - failed, failed, argc - first);
    if (secrets_out)
        fclose(secrets_out);
    log_shutdown();
    return failed ? 1 : 0;
}
