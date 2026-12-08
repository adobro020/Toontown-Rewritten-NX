// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the host's GL, audio and input services for the
// guest's shims (Phase 8; ADRs 0015-0017). Each registers its namespace with
// the bridge (bridge.h); the platform half (the bench's runtime/host/bench_av.c,
// the console's runtime/host/nx_av.c) gives each what it needs of the machine.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "../../guest/shims/nx2host.h"

// ---- gl (host/bridge/gl.c) ----
struct gl_platform {
	int surfaceless;      // 1: Mesa's EGL without a display; the window is a pbuffer (bench)
	void *(*window)(void);   // the native window (console)
	// The screen: size, refresh rate, docked, and a number that changes with
	// the mode.
	void (*mode)(uint32_t *w, uint32_t *h, uint32_t *hz, uint32_t *docked, uint32_t *serial);
	// Called once before EGL is first used: the display becomes the GL
	// service's (console: the login UI has let it go). 0 or -1.
	int (*acquire)(void);
	// The bench's live view (Phase 9, -V): whether a frame is wanted now,
	// and the window's pixels (RGBA, rows from the bottom) just before its
	// swap, pointer included. NULL on the console.
	int (*want_frame)(void);
	void (*frame)(const void *rgba, uint32_t width, uint32_t height);
};
void gl_service_init(const struct gl_platform *p);
// Lets go of EGL (the end of the process, before the host's own teardown).
void gl_service_release(void);
// EGL started (0) or not (-1); starts it on first use.
int gl_ready(void);
// A host GL function by name (eglGetProcAddress), remembered for gl_name().
void *gl_resolve(const char *name);
// The name of a function gl_resolve() gave out, or NULL (the call log).
const char *gl_name(void *fn);
uint64_t gl_frames(void);

// ---- audio (host/bridge/audio.c) ----
void audio_service_init(void);
// The device asks for frames (int16 stereo at NX2HOST_AUDIO_RATE): every open
// stream's are added; silence where there are none. From the device's thread.
void audio_service_mix(int16_t *out, size_t frames);
void audio_service_stats(struct nx2host_audio_stats *out);

// ---- input (host/bridge/input.c) ----
// The profile (ADR 0017): JSON text, or NULL for the built-in default.
// Returns 0, or -1 if the text is not a profile (the default is then used).
int input_service_init(const char *profile_json, size_t len, uint32_t width, uint32_t height);
// Events from the platform's sources (any thread). The pad goes through the
// profile; the rest is passed on as it is.
void input_service_push(const struct nx2host_input_event *ev);
// The pad's state: buttons (input.h's NX2_PAD_* bits) and the sticks
// (-32768..32767). Called at the platform's polling rate; the profile turns
// changes into key, button and pointer events, and held sticks into motion.
void input_service_pad(uint64_t buttons, int32_t lx, int32_t ly, int32_t rx, int32_t ry, uint64_t ns);
// The screen changed size (dock, undock): an NX2_EV_MODE event.
void input_service_mode(uint32_t width, uint32_t height);
// What the guest last asked for (NX2HOST_INPUT_SET): the platform's input
// thread reads it (the keyboard request is taken once).
int input_service_wants_keyboard(void);
int input_service_relative(void);
// The pointer to draw over a frame (issue #35): 1 and out filled, pixels
// (NX2HOST_CURSOR_MAX squared ARGB, premultiplied, rows from the top) holding
// the image, when the program shows a pointer, is not in relative mode, and a
// mouse, the Joy-Con 2 mouse or a stick moved it last (a touch hides it: the
// finger is the pointer); 0 otherwise. The program's image, or the host's
// arrow when it has none.
struct input_cursor {
	int32_t x, y, hot_x, hot_y;
	uint32_t width, height;
};
int input_service_cursor(struct input_cursor *out, uint32_t *pixels);
// Text typed on the software keyboard, as key presses and releases.
void input_service_text(const char *utf8);
// An X keysym by its name (guest/shims/x11/keysyms.h), or 0.
uint32_t input_keysym(const char *name);
// The polls the guest made, and the events it took.
void input_service_stats(uint64_t *polls, uint64_t *events, uint64_t *dropped);

// The pad's buttons, as the platform reports them to input_service_pad().
enum {
	NX2_PAD_A = 1 << 0, NX2_PAD_B = 1 << 1, NX2_PAD_X = 1 << 2, NX2_PAD_Y = 1 << 3,
	NX2_PAD_L = 1 << 4, NX2_PAD_R = 1 << 5, NX2_PAD_ZL = 1 << 6, NX2_PAD_ZR = 1 << 7,
	NX2_PAD_PLUS = 1 << 8, NX2_PAD_MINUS = 1 << 9, NX2_PAD_LSTICK = 1 << 10, NX2_PAD_RSTICK = 1 << 11,
	NX2_PAD_UP = 1 << 12, NX2_PAD_DOWN = 1 << 13, NX2_PAD_LEFT = 1 << 14, NX2_PAD_RIGHT = 1 << 15,
	NX2_PAD_BUTTONS = 16
};
