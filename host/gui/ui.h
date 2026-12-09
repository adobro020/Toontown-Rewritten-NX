// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the login UI: the host side of the launcher
// protocol (docs/protocol.md), screens in docs/ui.md, decisions in ADR 0013.
//
// The UI is plain state in memory driven from one thread (the main thread on
// the console): guest lines from the inbound queue, inputs, and a tick per
// frame. It never blocks on the guest; everything it sends goes through the
// host's send() into the outbound queue. The platform (nx/gui_nx.c on the
// console, mock/ on the Mac) owns the window, the input devices, the system
// keyboard and the clock, and calls in here.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "tk.h"

typedef struct ui ui;

typedef enum { UI_KBD_TEXT, UI_KBD_USERNAME, UI_KBD_PASSWORD } ui_kbd_mode;

typedef struct {
    ui_kbd_mode mode;      // UI_KBD_PASSWORD for every `secret` prompt
    const char *purpose;
    const char *header;    // the keyboard's title ("Type your password")
    const char *guide;     // upstream's label
    int max_length;
} ui_kbd_request;

typedef struct {
    void *ctx;
    // One line to the guest, without its newline. secret: it is the answer
    // to a secret prompt (the queue wipes it once written). The UI wipes its
    // own copy when this returns.
    void (*send)(void *ctx, const char *line, size_t len, int secret);
    // The system keyboard; blocks until it closes. 1: the text is in out
    // (NUL-terminated); 0: the user cancelled; -1: no keyboard.
    int (*keyboard)(void *ctx, const ui_kbd_request *req, char *out, size_t cap);
    // Free bytes on the SD card, -1 if unknown.
    long long (*free_space)(void *ctx);
    // Counting what the app's folders hold (data, game, cache, logs) in the
    // background: start, then poll (1 when out[] is filled).
    void (*storage_start)(void *ctx);
    int (*storage_poll)(void *ctx, long long out[4]);
    uint64_t (*now_ns)(void *ctx);
    // Saves the report on the previous session (the "last session" screen,
    // ADR 0019): 0 and where holds the path to tell the user, or -1.
    int (*save_report)(void *ctx, char *where, size_t cap);
    // The loading screen (ADR 0031), all optional. The next line of the
    // runtime's log after *seq (redacted, as the log file has it): 1 with
    // the line in out, 0 when there is none yet.
    int (*log_line)(void *ctx, uint64_t *seq, char *out, size_t cap);
    // Box64's recompiler so far: blocks of code translated, and their bytes.
    void (*loading_counts)(void *ctx, unsigned long long *blocks, unsigned long long *bytes);
    // 1 once the game wants the screen: the UI then asks for the release.
    // NULL: at once.
    int (*display_wanted)(void *ctx);
} ui_host;

typedef struct {
    int width, height;        // the framebuffer: 1920x1080 or 1280x720
    int dark;                 // the console's colour setting
    const char *data_dir;     // ui.json lives here (sdmc:/switch/<app>/data: Toontown-Rewritten-NX or -NX2, ADR 0032)
    const char *version;      // shown in About
    const char *project_url;  // shown in About, with a QR code
    // How the previous session ended, in words, when it did not end
    // cleanly (it stopped silently, or the system closed it); NULL
    // otherwise. The UI then opens on the "last session" screen.
    const char *last_session;
} ui_config;

ui *ui_create(const ui_host *host, const ui_config *cfg);
void ui_destroy(ui *u);

// A line the guest wrote (from the inbound queue).
void ui_guest_line(ui *u, const char *line, size_t len);
// The guest's end of the protocol is gone (EOF, or the runtime failed).
void ui_guest_gone(ui *u, const char *why);
void ui_input(ui *u, const tk_input *in);

#define UI_REDRAW 1    // the screen changed: render a frame
#define UI_RELEASE 2   // the game wants the screen: release the GPU, then ui_released()
#define UI_QUIT 4      // the user asked to quit

int ui_tick(ui *u);
// Draws the whole screen into c (the size given to ui_create/ui_resize).
void ui_render(ui *u, tk_canvas *c);
// The platform released fonts, textures, the GL context and the window
// surface. The handoff was answered before (the loading screen stays up
// while the game starts, ADR 0031). Nothing in the UI runs again after this.
void ui_released(ui *u);
// The game ended before it asked for the screen (it stopped while loading):
// the loading screen keeps its last lines and says so; a button or a touch
// then quits (UI_QUIT). ADR 0031.
void ui_game_ended(ui *u);

// Lifecycle (docs/ui.md): a new framebuffer size (dock and undock on the
// Mac mock), a resume after HOME or sleep (gap: how long the process was
// stopped), the colour setting.
void ui_resize(ui *u, int width, int height);
void ui_resumed(ui *u, uint64_t gap_ns);
void ui_set_dark(ui *u, int dark);
// The frame-time counter's text, drawn top right when shown (MINUS).
void ui_set_frame_text(ui *u, const char *text);

// For tests.
const char *ui_screen_name(const ui *u);
const tk_ui *ui_widgets(const ui *u);
int ui_spinner_shown(const ui *u);
int ui_handoff_answered(const ui *u);
