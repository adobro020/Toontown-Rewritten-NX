// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - how many live JIT mappings kaiHEN's RO records for
// this program (C2), from what HEN says about itself at run time
// (docs/upstream-notes.md, "kaiHEN 20261201.1"; ADR 0027).
//
// Every executable mapping the process has comes from RO: gx's code mappings
// (RO MapJitCode in its image window, two per library) and the staged-JIT
// regions (jitCreate). RO keeps a record of each and refuses past its table:
//
//  - up to kaiHEN 20261128.1: 512 records per ldr:ro client session
//    (ro/source/session.h, RoMaxJit = 512, one table per RoSession);
//  - from kaiHEN 20261201: 4096 records in one table for all client
//    sessions (RoMaxJit = 4096), of which one client may hold at most
//    RoMaxJitPerClient = 4096 - 512 = 3584, so that one program cannot take
//    the whole table from the others.
//
// This program is one client (the ldr:ro session hbloader hands every NRO),
// so its share is 3584, or less if other clients hold more than 512 of the
// table: RO still refuses first (OutOfAddressSpace, 0x416), and gx turns a
// refusal into a refused mmap as before.
//
// The program cannot ask RO for its table size. It can ask HEN for its
// protocol version (henGetStatus, which the Phase 1 probe has used on the
// console since 20261117.1). The first release whose protocol version tells
// the larger table apart is 20261201.1 (protocol 14); 20261201 has the
// table but still says 13, as 20261128 and 20261128.1 (512) do, so 13 and
// below, or no answer at all, mean the old 512. Header-only so that the
// console host, the bench and the unit test share one rule.
#pragma once

#include <stdint.h>
#include <stdlib.h>

#define RO_JIT_LEGACY 512u                 // kaiHEN 20261117.1 .. 20261201: per session
#define RO_JIT_TABLE 4096u                 // kaiHEN 20261201 on: one table, every client
#define RO_JIT_PER_CLIENT (RO_JIT_TABLE - 512u)   // RoMaxJitPerClient
#define RO_JIT_TABLE_PROTOCOL 14u          // HEN protocol of 20261201.1, the first to tell

// The live JIT mappings RO lets this program hold. known: HEN answered (its
// protocol version is protocol); 0 when the session or the status failed.
static inline uint32_t ro_jit_limit(int known, uint32_t protocol)
{
	return known && protocol >= RO_JIT_TABLE_PROTOCOL ? RO_JIT_PER_CLIENT : RO_JIT_LEGACY;
}

// The bench's choice of console (GX_KAIHEN_PROTOCOL): unset, empty or not a
// number models the strictest kaiHEN the app supports (512), so whatever
// passes the nx2-like bench also runs on an older console; a number is the
// HEN protocol version of the console to model.
static inline uint32_t ro_jit_limit_from_env(const char *value)
{
	char *end;
	unsigned long v;

	if (!value || !*value)
		return RO_JIT_LEGACY;
	v = strtoul(value, &end, 10);
	if (*end || v > UINT32_MAX)
		return RO_JIT_LEGACY;
	return ro_jit_limit(1, (uint32_t)v);
}
