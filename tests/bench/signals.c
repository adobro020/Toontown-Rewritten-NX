// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - sigaction, sigprocmask and sigaltstack give back
// what was set, as Linux does, although gx never delivers a signal (C9).
// gx used to answer 0 and write nothing: the caller then read its own
// uninitialised buffer as "the old action". Box64 hands that buffer to the
// x86 program, and TTR's engine (its Python) found a garbage handler and
// panicked at its first download (Phase 11, docs/hardware/phase-11-*).
// The buffers here start full of 0xA5 so that "nothing written" fails.
//
//   signals          the checks, then execve of itself with "after"
//   signals after    what execve kept: SIGUSR1's handler is back to the
//                    default, SIGUSR2 stays ignored, the mask stays
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int failures;

#define CHECK(cond, ...)                                       \
	do {                                                   \
		if (cond) {                                    \
			printf("ok   " __VA_ARGS__);           \
		} else {                                       \
			printf("FAIL " __VA_ARGS__);           \
			failures++;                            \
		}                                              \
		printf("\n");                                  \
	} while (0)

static void handler(int sig)
{
	(void)sig;
}

static void *thread_main(void *arg)
{
	sigset_t cur;

	memset(&cur, 0xA5, sizeof(cur));
	pthread_sigmask(SIG_BLOCK, NULL, &cur);
	*(int *)arg = sigismember(&cur, SIGUSR1) == 1;
	return NULL;
}

static int after_exec(void)
{
	struct sigaction old;
	sigset_t cur;

	memset(&old, 0xA5, sizeof(old));
	CHECK(sigaction(SIGUSR1, NULL, &old) == 0 && old.sa_handler == SIG_DFL,
	      "after execve: SIGUSR1's handler is back to the default");
	memset(&old, 0xA5, sizeof(old));
	CHECK(sigaction(SIGUSR2, NULL, &old) == 0 && old.sa_handler == SIG_IGN,
	      "after execve: SIGUSR2 is still ignored");
	memset(&cur, 0xA5, sizeof(cur));
	CHECK(sigprocmask(SIG_BLOCK, NULL, &cur) == 0 && sigismember(&cur, SIGTERM) == 1,
	      "after execve: the blocked mask is kept");
	if (failures)
		return 1;
	printf("PASS\n");
	return 0;
}

int main(int argc, char **argv)
{
	struct sigaction sa, old;
	sigset_t set, cur;
	stack_t ss, oss;
	static char altstack[64 << 10];
	pthread_t t;
	int child_has = 0;

	if (argc > 1 && !strcmp(argv[1], "after"))
		return after_exec();

	memset(&old, 0xA5, sizeof(old));
	CHECK(sigaction(SIGUSR2, NULL, &old) == 0 && old.sa_handler == SIG_DFL && !(old.sa_flags & SA_RESTART),
	      "a signal never set reads as the default action");

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = handler;
	sa.sa_flags = SA_RESTART;
	sigemptyset(&sa.sa_mask);
	sigaddset(&sa.sa_mask, SIGUSR2);
	CHECK(sigaction(SIGUSR1, &sa, NULL) == 0, "sigaction(SIGUSR1) set");
	memset(&old, 0xA5, sizeof(old));
	CHECK(sigaction(SIGUSR1, NULL, &old) == 0 && old.sa_handler == handler &&
		      (old.sa_flags & SA_RESTART) && sigismember(&old.sa_mask, SIGUSR2) == 1 &&
		      sigismember(&old.sa_mask, SIGINT) == 0,
	      "the old action is the one set: handler, SA_RESTART, mask {SIGUSR2}");

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = SIG_IGN;
	memset(&old, 0xA5, sizeof(old));
	CHECK(sigaction(SIGUSR1, &sa, &old) == 0 && old.sa_handler == handler,
	      "replacing an action returns the previous one");
	memset(&old, 0xA5, sizeof(old));
	CHECK(sigaction(SIGUSR1, NULL, &old) == 0 && old.sa_handler == SIG_IGN, "SIG_IGN reads back");
	CHECK(sigaction(SIGKILL, &sa, NULL) == -1, "SIGKILL's action cannot be changed");

	sigemptyset(&set);
	sigaddset(&set, SIGUSR1);
	memset(&cur, 0xA5, sizeof(cur));
	CHECK(sigprocmask(SIG_BLOCK, &set, &cur) == 0 && sigismember(&cur, SIGUSR1) == 0,
	      "sigprocmask gives the old mask (SIGUSR1 not yet blocked)");
	memset(&cur, 0xA5, sizeof(cur));
	CHECK(sigprocmask(SIG_BLOCK, NULL, &cur) == 0 && sigismember(&cur, SIGUSR1) == 1 &&
		      sigismember(&cur, SIGUSR2) == 0,
	      "the mask now has SIGUSR1 and not SIGUSR2");
	CHECK(pthread_create(&t, NULL, thread_main, &child_has) == 0 && pthread_join(t, NULL) == 0 && child_has,
	      "a new thread starts with its creator's mask");
	memset(&cur, 0xA5, sizeof(cur));
	CHECK(sigprocmask(SIG_UNBLOCK, &set, NULL) == 0 && sigprocmask(SIG_BLOCK, NULL, &cur) == 0 &&
		      sigismember(&cur, SIGUSR1) == 0,
	      "SIG_UNBLOCK takes it out again");

	memset(&oss, 0xA5, sizeof(oss));
	CHECK(sigaltstack(NULL, &oss) == 0 && (oss.ss_flags & SS_DISABLE), "no alternate stack at first");
	ss.ss_sp = altstack;
	ss.ss_size = sizeof(altstack);
	ss.ss_flags = 0;
	memset(&oss, 0xA5, sizeof(oss));
	CHECK(sigaltstack(&ss, NULL) == 0 && sigaltstack(NULL, &oss) == 0 && oss.ss_sp == altstack &&
		      oss.ss_size == sizeof(altstack) && oss.ss_flags == 0,
	      "the alternate stack set reads back");

	if (failures)
		return 1;

	// What execve keeps: a handled signal (SIGUSR1) goes back to the
	// default, an ignored one (SIGUSR2) stays ignored, the mask stays.
	sa.sa_handler = handler;
	sigaction(SIGUSR1, &sa, NULL);
	sa.sa_handler = SIG_IGN;
	sigaction(SIGUSR2, &sa, NULL);
	sigemptyset(&set);
	sigaddset(&set, SIGTERM);
	sigprocmask(SIG_BLOCK, &set, NULL);
	fflush(stdout);
	char *args[] = { argv[0], "after", NULL };
	execv(argv[0], args);
	printf("FAIL execv: the program could not start itself again\n");
	return 1;
}
