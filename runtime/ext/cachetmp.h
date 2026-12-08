// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - empties the guest's TMPDIR on the SD card at start
// (cachetmp.c, issue #21).
#pragma once

// Removes everything inside dir (a guest path), not dir itself. Counts what
// went. Returns 0, or a negative error if dir could not be read.
int cachetmp_empty(const char *dir, unsigned long *files, unsigned long long *bytes);
