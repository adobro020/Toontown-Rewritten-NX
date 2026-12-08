// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the console's display, audio and input (nx_av.c).
#pragma once

#include <stdint.h>

// At start, after bridge_init(): the card's display and controller settings,
// the gl, audio and input namespaces.
void nx_av_init(void);
// The guest's audio and input threads, and its screen: now (ui_has_screen
// 0: no login UI), or, with the loading screen up (ADR 0031), when the
// game's first GL call asks for it and the UI has let it go. 0.
int nx_av_start(uint64_t cores, int ui_has_screen);
// The loading screen's side of that (gui_nx_config): whether the game asks
// for the screen, and that the UI has released it.
int nx_av_display_wanted(void);
void nx_av_display_released(void);
// On the main thread, every few frames: a dock or undock (with "auto").
void nx_av_poll_mode(void);
// At each program's end: frames, audio and its underruns, input.
void nx_av_report(void);
// From the heartbeat (every 10 s): frames shown, in all and since the last
// call, so a long run's log gives the frame rate scene by scene (Phase 10).
void nx_av_heartbeat(void);
