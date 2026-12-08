// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: setjmp/longjmp and sigsetjmp. Box64
// wraps these specially (the jump buffer holds the emulated registers), and
// glibc mangles the saved stack and return addresses with the pointer guard
// from AT_RANDOM. Jumps out of nested calls, through a recursion, with
// locals that are volatile, and the signal-mask variant (no signal involved).
#include <setjmp.h>
#include <signal.h>
#include <string.h>
#include "x64test.h"

static jmp_buf env;
static sigjmp_buf senv;
static int depth_reached;

static void dive(int depth)
{
	char pad[256];
	memset(pad, depth, sizeof(pad));
	depth_reached = depth;
	if (depth >= 50)
		longjmp(env, depth);
	if (depth < 100)
		dive(depth + 1);
	if (pad[0] != (char)depth)   /* not reached */
		printf("pad changed\n");
}

static int thrower(int v)
{
	siglongjmp(senv, v);
	return 0;
}

int main(void)
{
	volatile int count = 0;
	int r = setjmp(env);

	if (r == 0) {
		count++;
		dive(1);
		CHECK(0, "longjmp returned");
	}
	CHECK(r == 50 && depth_reached == 50 && count == 1, "longjmp out of 50 calls: r %d, count %d", r, count);

	/* Many rounds: the buffer stays good, the stack does not grow. */
	volatile int rounds = 0;
	if (setjmp(env) < 1000) {
		rounds++;
		if (rounds < 1000)
			longjmp(env, rounds);
	}
	CHECK(rounds == 1000, "1000 setjmp/longjmp rounds: %d", rounds);

	sigset_t blocked, now;
	sigemptyset(&blocked);
	sigaddset(&blocked, SIGUSR1);
	int s = sigsetjmp(senv, 1);
	if (s == 0) {
		sigprocmask(SIG_BLOCK, &blocked, NULL);
		thrower(7);
	}
	CHECK(s == 7, "siglongjmp value %d", s);
	sigemptyset(&now);
	sigprocmask(SIG_BLOCK, NULL, &now);
	printf("jmp: 50-deep longjmp, 1000 rounds, sigsetjmp (mask restored: %s)\n",
	       sigismember(&now, SIGUSR1) ? "no" : "yes");
	return x64_done();
}
