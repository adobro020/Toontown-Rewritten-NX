// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - the engine's logs/ folder in memory (enginelogs.c;
// Phase 9, ADR 0018).
#pragma once

// The size of the folder's file system: the engine's log over a long
// session, with room to spare; it comes out of the kernel's memory.
#define ENGINELOGS_SIZE "16m"

// Mounts a tmpfs on <game>/logs (a guest path), making the folder first.
// Returns 0, 1 if <game> is not there (no game folder in this run), or a
// negative error.
int enginelogs_mount(const char *game);
