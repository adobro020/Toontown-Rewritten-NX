// SPDX-License-Identifier: GPL-2.0-only
// Toontown-Rewritten-NX (unofficial) - a small aarch64 shared library: its code segment is
// what jitcount.c maps again and again (one console code mapping each).
int jitprobe_answer(void);
int jitprobe_answer(void) { return 42; }
