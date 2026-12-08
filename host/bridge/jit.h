// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the jit namespace of the bridge (Phase 10, ADR 0025,
// docs/jit-design.md): staged JIT regions for Box64's recompiler. The rules
// (epoch, journal, the checks) are here, the same on both hosts; the platform
// half makes regions and copies bytes into them: kaiHEN's Jit API and
// kaihenJitPublishRanges on the console (runtime/host/nx_jit.c), a model of
// them on the bench (runtime/host/bench_jit.c).
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "../../guest/shims/nx2host.h"

struct jit_platform {
	uint32_t host;          // 1: bench, 2: Switch 2, 3: Switch 1 (nx2host_jit_info.host)
	uint32_t check;         // 1: the guest checks every entry (bench, nx2-like)
	uint64_t latency_ns;    // a 4 KB publish on this host (informative)
	// A region of len bytes (a multiple of 64 KB): *s the staging buffer,
	// *x the execute mapping, *cookie the platform's own. 0, or -1.
	int (*create)(uint64_t len, void **s, void **x, void **cookie);
	// Copies each range from S to X and makes it current for the calling
	// thread's instruction fetch. 0, or -1 (nothing is published then).
	int (*publish)(void *cookie, void *s, void *x, const struct nx2host_jit_range *r, uint32_t n);
	// Invalidates [x, x+len) in the calling thread's instruction cache.
	void (*invalidate)(void *x, uint64_t len);
	// Lets the region go (the program is replaced: execve, a list's next).
	void (*destroy)(void *cookie, void *s, void *x, uint64_t len);
	// A rule was broken: what = a line for the log. The bench in nx2-like
	// mode ends the run (C1/C2); may return (plain bench, console).
	void (*violation)(const char *what);
};

// Registers the namespace with the bridge (after bridge_init()).
void jit_service_init(const struct jit_platform *p);
// One line of statistics to the log ("at exit", "after the program", ...).
void jit_service_report(const char *when);
void jit_service_stats(struct nx2host_jit_stats *out);
// Whether addr is in a region's execute mapping (async-signal-safe: the
// bench's fault handler names a write to X).
int jit_service_owns_x(uint64_t addr);
