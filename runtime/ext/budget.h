// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the console's budgets, modelled on a host that does
// not have them (the PC bench), so the nx2-like mode can enforce them
// (ADR 0010):
//
//  - kernel memory blocks (C6): Horizon keeps one record per run of pages
//    mapped alike, and one per unmapped gap between them, out of the
//    process's 2 MB system resource (Phase 1: refused at about 10,460). The
//    model: every page of the arena has a host state (unmapped, or mapped with
//    a protection, in the data or the image window); the blocks are the runs
//    of equal state, gaps included. Adjacent mappings of the same state merge,
//    as svcMapPhysicalMemory's did in the probe.
//  - code mappings (C2): what the console host asks RO's MapJitCode for. One
//    per executable run made in the image window; making part of one
//    writable unmaps it and maps what is left again (Chromium NX host_nx.c,
//    jit_map()/jit_unmap()), which can make two of one.
//  - committed memory per window (C5): the image pool and the guest's data.
#pragma once

#include <stdint.h>

enum budget_window { BUDGET_DATA, BUDGET_IMAGES };

struct budget_peaks {
	unsigned long blocks, blocks_peak;
	unsigned long code, code_peak;
	uint64_t data, data_peak;       // bytes committed in the data window
	uint64_t images, images_peak;   // bytes committed in the image window (the pool)
};

// The arena and the image window inside it. Returns 0, or -1 if the page
// table could not be reserved.
int budget_init(uint64_t arena, uint64_t size, uint64_t image_lo, uint64_t image_hi);
enum budget_window budget_window_of(uint64_t addr);
// [addr, addr+len) is now mapped with prot (GX_PROT_*), or unmapped (mapped 0).
void budget_mapped(uint64_t addr, uint64_t len, int mapped, int prot);
// Whether any page of [addr, addr+len) is executable for the host now.
int budget_any_exec(uint64_t addr, uint64_t len);
void budget_get(struct budget_peaks *out);
// A staged-JIT region was made (+1) or let go (-1) (Phase 10): one of RO's
// code mappings each, shared with the images' (C2), and its mappings'
// kernel blocks (C6: the execute view, the staging buffer, RO's backing).
void budget_jit_regions(int delta);
