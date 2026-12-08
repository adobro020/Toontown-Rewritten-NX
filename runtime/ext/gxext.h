// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - what this project adds to gx, beyond the patch
// series: execve (gexec.c), the budgets the console imposes (budget.c), and
// the host functions they need. Each host layer (runtime/host/bench.c, the
// console's) implements the host_* functions declared here.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "gx.h"

// Breadcrumbs around a risky step (C1): "STAGE <name> begin" before it,
// "STAGE <name> end rc=<rc>" after, each synced to storage (host/platform/log).
void host_stage(const char *name, int begin, long rc);

// The old program is gone (execve): whatever the host holds for it through
// the bridge (GL contexts, audio streams, JIT regions in later phases) goes.
void host_on_exec(void);

// Runs the next program of a list in place of the last one (gexec.c).
// Returns only if it could not be loaded.
void gx_next_program(int argc, char **argv, char **envp);

// How long an execve waits for the other guest threads to stop (ADR 0009).
#define GX_EXEC_STOP_NS (5ULL * 1000000000ULL)

// The program the guest runs now, for a host that reports it.
extern char gx_exe_path[256];
