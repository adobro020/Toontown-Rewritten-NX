// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - the bench's display, audio and input (bench_av.c).
#pragma once

// One of -D WxH, -A <file>, -K <script>, -k <profile>, -G at argv[*arg]:
// taken (and *arg moved past its value): 1; not one of these: 0.
int bench_av_option(int argc, char **argv, int *arg);
// After bridge_init(): the services and their threads. 0 or -1.
int bench_av_start(void);
// At exit: frames shown, audio played and underruns, input taken.
void bench_av_report(void);
// The call log (-G): one host GL call, by name.
void bench_av_trace(void *fn);
