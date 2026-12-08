// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the inside of the guest's libGL.so.1 (ADR 0015).
#pragma once

#include <stddef.h>
#include <stdint.h>

#define NX2GL_HIDDEN __attribute__((visibility("hidden")))

// thunks.c: whether the slots were filled (under gx), how many functions and
// how many the host lacks; a GL function by name (stub, spare stub or the
// shim's own), or NULL.
NX2GL_HIDDEN int nx2gl_bound(size_t *functions, size_t *missing);
NX2GL_HIDDEN void *nx2gl_lookup(const char *name);
// The names the host had no function for, space-separated (cut at 400 bytes).
NX2GL_HIDDEN const char *nx2gl_missing_names(void);

// capture.c: at each swap of the window, a PNG of the frame if asked for
// (NX2_GL_CAPTURE=<path prefix>, NX2_GL_CAPTURE_FRAMES=<n>,<n>,...).
NX2GL_HIDDEN void nx2gl_capture(uint64_t frame, int width, int height);
// png.c: an RGBA image (rows top to bottom) as a PNG file. 0 or -1.
NX2GL_HIDDEN int nx2gl_write_png(const char *path, const uint8_t *rgba, int width, int height);

// glx.c: the window's size now.
NX2GL_HIDDEN void nx2gl_window_size(int *w, int *h);
// The shim's messages, once each where they could repeat, to the host log.
NX2GL_HIDDEN void nx2gl_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
