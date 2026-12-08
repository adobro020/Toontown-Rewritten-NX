// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the bench's staged-JIT model (bench_jit.c).
#pragma once

// Registers the jit namespace over the bench's model. In nx2-like mode a
// broken rule calls on_violation, which ends the run.
void bench_jit_start(int nx2like, void (*on_violation)(void));
