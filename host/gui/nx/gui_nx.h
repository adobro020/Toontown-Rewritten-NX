// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the login UI on the console (gui_nx.c): EGL and
// GLES through OunceVK, input through libounce, the system keyboard
// (ADR 0013). runtime/host/nx.c calls in.
#pragma once

#include <stddef.h>

typedef struct {
    // A line for the guest (the UI's answers and commands), with its newline:
    // into nx.c's outbound queue, written by its sender thread. secret: the
    // answer to a secret prompt.
    void (*send)(const char *line, size_t len, int secret);
    const char *version;    // "0.6.0 (<commit>)"
    const char *app_dir;    // "sdmc:/switch/" APP_NAME (Toontown-Rewritten-NX or -NX2, ADR 0032)
    // The previous session, in words, when it did not end cleanly (NULL
    // otherwise), and the report the UI offers then (ADR 0019): 0 and where
    // holds the path for the user, or -1.
    const char *last_session;
    int (*save_report)(char *where, size_t cap);
    // The loading screen (ADR 0031): Box64's code published so far (blocks
    // and bytes), whether the game asks for the screen now, and that the UI
    // has let it go (any of them may be NULL).
    void (*loading_counts)(unsigned long long *blocks, unsigned long long *bytes);
    int (*display_wanted)(void);
    void (*display_released)(void);
} gui_nx_config;

// The inbound queue, before the runtime starts.
void gui_nx_prepare(void);
// A line the guest wrote to fd 4 (the pipe reader's thread).
void gui_nx_line(const char *line);
// The guest's program ended or could not start (any thread).
void gui_nx_gone(const char *why);
// Runs the UI on a thread of its own with an 8 MB stack (Zink compiles
// shaders on the calling thread: Budgets item 5, C1) and waits for it.
// Returns 1 once the handoff was answered: the UI thread goes on drawing the
// loading screen (ADR 0031) until display_wanted() says the game asks for
// the screen, then releases its fonts, textures, GL context and window
// surface and calls display_released(). 0 when the user quit or the system
// asked the application to exit; -1 if the display could not start.
int gui_nx_run(const gui_nx_config *cfg);
// After gui_nx_run() returned 1, from the main thread (which then owns
// appletMainLoop(); the UI thread no longer calls it): -1 while the UI
// thread runs; once it has ended (its thread joined and closed, its stack
// given back), 1 if it released the screen, 0 if the user closed the app
// from the loading screen.
int gui_nx_poll_end(void);
// The game ended behind the loading screen: the UI says so and waits for a
// button (ui_game_ended).
void gui_nx_game_ended(void);
// For the runtime's 10 s heartbeat (any thread): frames since the last
// call, and a free-space question to the card that has not come back.
void gui_nx_report(void);
