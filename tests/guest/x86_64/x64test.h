// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the x86-64 tests' checks (Phase 7). Each test
// prints one line per check that fails ("FAIL ...") and, at the end,
// "PASS" if none did: the bench and the console's list judge a program by
// its exit status and that last line (tests/bench/box64.sh, runlist.c).
#ifndef X64TEST_H
#define X64TEST_H

#include <stdio.h>
#include <stdlib.h>

static int x64_failed;

#define CHECK(cond, ...)                                    \
	do {                                                \
		if (!(cond)) {                              \
			x64_failed++;                       \
			printf("FAIL %s:%d: ", __FILE__, __LINE__); \
			printf(__VA_ARGS__);                \
			printf("\n");                       \
			fflush(stdout);                     \
		}                                           \
	} while (0)

static inline int x64_done(void)
{
	if (x64_failed) {
		printf("%d check(s) failed\n", x64_failed);
		return 1;
	}
	printf("PASS\n");
	return 0;
}

#endif
