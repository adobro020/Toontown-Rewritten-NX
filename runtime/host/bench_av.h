// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the bench's display, audio and input (bench_av.c).
#pragma once

#include <stdint.h>

// One of -D WxH, -A <file>, -K <script>, -k <profile>, -G, -V <port> at argv[*arg]:
// taken (and *arg moved past its value): 1; not one of these: 0.
int bench_av_option(int argc, char **argv, int *arg);
// After bridge_init(): the services and their threads. 0 or -1.
int bench_av_start(void);
// At exit: frames shown, audio played and underruns, input taken.
void bench_av_report(void);
// The call log (-G): one host GL call, by name.
void bench_av_trace(void *fn);

// The live view (bench_view.c, -V <port>): the server, and the GL service's
// frame hook (struct gl_platform's want_frame and frame).
int bench_view_start(int port);
int bench_view_want(void);
void bench_view_frame(const void *rgba, uint32_t width, uint32_t height);
void bench_view_report(void);
