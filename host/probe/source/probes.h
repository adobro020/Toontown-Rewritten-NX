// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) probe - the probe sets and the helpers they share.
#pragma once

#include <stdbool.h>
#include <switch.h>

#include "log.h"
#include "report.h"

// Every probe id appears once as PROBE_ID("...") so that
// tools/probe_report.py can check the report covers all of them
// (tests/unit/test_probe_report.py reads the ids from these sources).
#define PROBE_ID(id) id

// The screen and the log at once.
void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
// Shows the console's pending output.
void screen_update(void);
// Waits for one of the buttons (returns it), or 0 after timeout_ms (0: none).
u64 wait_buttons(u64 buttons, u64 timeout_ms);
// The pad, configured by main().
PadState *probe_pad(void);
// Whether the console text screen is up (graphics takes it down).
void screen_off(void);
void screen_on(void);

// Probe sets (each one runs its probes in order and records every result).
void probe_identity(void);
void probe_memory(bool giveback);
void probe_records(void);       // memory variant only
void probe_cpu(void);
void probe_jit(void);
void probe_graphics(void);
void probe_audio(void);
void probe_input(void);
void probe_network(void);
void probe_storage(void);
void probe_lifecycle(void);
void probe_destructive_menu(void);

// Counts the kernel's memory blocks of this process (svcQueryMemory over the
// whole address space; mapped blocks only, as Chromium NX counts them).
u64 count_memory_blocks(u64 *all_blocks);
