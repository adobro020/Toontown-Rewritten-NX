// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: a program that installs signal
// handlers and carries on. gx delivers no signal, ever (C8): installing a
// handler succeeds and does nothing. The engine installs SIGINT's handler
// thousands of times (Phase 2), Box64 its own for SIGSEGV, SIGBUS, SIGILL
// and SIGABRT. What must hold: every call returns, nothing waits for a
// signal, and the program goes on to the end. Nothing here raises a
// signal: under gx, kill and tgkill end the process.
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include "x64test.h"

static volatile sig_atomic_t calls;
static void on_signal(int sig) { (void)sig; calls++; }
static void on_info(int sig, siginfo_t *si, void *uc) { (void)sig; (void)si; (void)uc; calls++; }

int main(void)
{
	struct sigaction sa, old;
	static char altstack[65536];
	stack_t ss = { .ss_sp = altstack, .ss_size = sizeof(altstack) };
	int sigs[] = { SIGINT, SIGTERM, SIGUSR1, SIGUSR2, SIGALRM, SIGCHLD, SIGSEGV, SIGBUS, SIGFPE, SIGILL };

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_signal;
	sigemptyset(&sa.sa_mask);
	for (unsigned i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++)
		CHECK(sigaction(sigs[i], &sa, &old) == 0, "sigaction(%d): %s", sigs[i], strerror(errno));
	sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART;
	sa.sa_sigaction = on_info;
	CHECK(sigaction(SIGSEGV, &sa, NULL) == 0, "sigaction(SIGSEGV, SA_SIGINFO|SA_ONSTACK)");
	CHECK(sigaltstack(&ss, NULL) == 0, "sigaltstack: %s", strerror(errno));
	/* As the engine does: SIGINT's handler again and again. */
	for (int i = 0; i < 2000; i++)
		signal(SIGINT, on_signal);
	CHECK(signal(SIGPIPE, SIG_IGN) != SIG_ERR, "SIGPIPE ignored");

	sigset_t set;
	sigemptyset(&set);
	sigaddset(&set, SIGUSR1);
	CHECK(sigprocmask(SIG_BLOCK, &set, NULL) == 0, "sigprocmask block");
	CHECK(pthread_sigmask(SIG_UNBLOCK, &set, NULL) == 0, "pthread_sigmask unblock");

	/* Writing to a pipe whose reader is gone: EPIPE, not a signal. */
	int p[2];
	CHECK(pipe(p) == 0, "pipe");
	close(p[0]);
	errno = 0;
	CHECK(write(p[1], "x", 1) == -1 && errno == EPIPE, "write to a closed pipe: errno %d", errno);
	close(p[1]);

	/* An alarm that will never ring must not stop the program. */
	alarm(1);
	usleep(1200 * 1000);
	alarm(0);
	printf("signals: handlers installed for %zu signals, SIGINT 2000 times; handler ran %d time(s)\n",
	       sizeof(sigs) / sizeof(sigs[0]), (int)calls);
	return x64_done();
}
