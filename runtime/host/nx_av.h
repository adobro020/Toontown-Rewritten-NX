// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - the console's display, audio and input (nx_av.c).
#pragma once

#include <stdint.h>

// At start, after bridge_init(): the card's display and controller settings,
// the gl, audio and input namespaces.
void nx_av_init(void);
// The screen is the guest's from now on (no login UI, or the UI has handed
// over): the window's size, the audio and input threads. 0.
int nx_av_start(uint64_t cores);
// On the main thread, every few frames: a dock or undock (with "auto").
void nx_av_poll_mode(void);
// At each program's end: frames, audio and its underruns, input.
void nx_av_report(void);
// From the heartbeat (every 10 s): frames shown, in all and since the last
// call, so a long run's log gives the frame rate scene by scene (Phase 10).
void nx_av_heartbeat(void);
