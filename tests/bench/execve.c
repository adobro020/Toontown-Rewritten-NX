// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - execve as in-process image replacement (ADR 0009).
//
//   execve [rounds]        round 1 of guest A
//
// Guest A starts three threads that wait where real programs wait (a futex,
// nanosleep in the kernel, read on a pipe in the kernel), touches 256 MB, and
// execs guest B (this program again, with "B" as argv[1]) with a variable
// that stands for the play cookie. Guest B says whether the variable is there
// (never its value) and how many threads gx counts (1), then execs A for the
// next round. After the last round B compares the guest memory committed at
// its start with what it was in round 1: within 1 MB passes.
#define _GNU_SOURCE
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "nx2host.h"

#define SECRET_NAME "NX2_TEST_COOKIE"
#define MB (1024 * 1024)

static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t c = PTHREAD_COND_INITIALIZER;
static int pipefd[2];

static void *in_futex(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&m);
	for (;;)
		pthread_cond_wait(&c, &m);
	return NULL;
}

static void *in_sleep(void *arg)
{
	(void)arg;
	for (;;) {
		struct timespec ts = { 60, 0 };

		nanosleep(&ts, NULL);
	}
	return NULL;
}

static void *in_read(void *arg)
{
	char b;

	(void)arg;
	for (;;)
		if (read(pipefd[0], &b, 1) <= 0)
			usleep(1000);
	return NULL;
}

static int guest_a(const char *self, int round, int rounds, const char *first)
{
	pthread_t t[3];
	struct nx2host_info info;
	char r[16], n[16], f[48], secret[64], *argv[5], *envp[4];
	unsigned char *big;

	if (pipe(pipefd) || pthread_create(&t[0], NULL, in_futex, NULL) ||
	    pthread_create(&t[1], NULL, in_sleep, NULL) || pthread_create(&t[2], NULL, in_read, NULL)) {
		printf("FAIL: round %d: threads\n", round);
		return 1;
	}
	big = malloc(256 * MB);
	if (!big) {
		printf("FAIL: round %d: 256 MB\n", round);
		return 1;
	}
	memset(big, round & 0xff, 256 * MB);
	usleep(20000);   // let the three reach their waits
	nx2host_info(&info);
	if (round == 1 || round == rounds)
		printf("A round %d: %u threads, %llu MB committed\n", round, info.threads,
		       (unsigned long long)(info.committed / MB));
	snprintf(r, sizeof(r), "%d", round);
	snprintf(n, sizeof(n), "%d", rounds);
	// A value that looks like a cookie, made up here: never printed.
	snprintf(secret, sizeof(secret), SECRET_NAME "=fake-%08x%08x", (unsigned)rand(), (unsigned)round);
	snprintf(f, sizeof(f), "NX2_TEST_FIRST=%s", first ? first : "0");
	argv[0] = (char *)self;
	argv[1] = "B";
	argv[2] = r;
	argv[3] = n;
	argv[4] = NULL;
	envp[0] = secret;
	envp[1] = f;
	envp[2] = "PATH=/bin";
	envp[3] = NULL;
	execve(self, argv, envp);
	printf("FAIL: round %d: execve returned\n", round);
	return 1;
}

static int guest_b(const char *self, int round, int rounds)
{
	struct nx2host_info info;
	const char *first = getenv("NX2_TEST_FIRST");
	unsigned long long committed, first_committed;
	char now[32];

	if (nx2host_info(&info)) {
		printf("FAIL: no host (not under gx?)\n");
		return 1;
	}
	committed = info.committed;
	first_committed = first ? strtoull(first, NULL, 10) : 0;
	if (round == 1)
		first_committed = committed;
	if (round == 1 || round == rounds)
		printf("B round %d: %s %s, %u thread%s, %llu KB committed\n", round, SECRET_NAME,
		       getenv(SECRET_NAME) ? "present" : "missing", info.threads, info.threads == 1 ? "" : "s",
		       committed / 1024);
	if (!getenv(SECRET_NAME) || info.threads != 1) {
		printf("FAIL: round %d: variable %s, %u threads\n", round,
		       getenv(SECRET_NAME) ? "present" : "missing", info.threads);
		return 1;
	}
	if (round < rounds) {
		char r[16];

		snprintf(r, sizeof(r), "%d", round + 1);
		snprintf(now, sizeof(now), "%llu", first_committed);
		setenv("NX2_TEST_FIRST", now, 1);
		{
			char n[16], *argv[5] = { (char *)self, "A", r, n, NULL };
			char f[48], *envp[3] = { f, "PATH=/bin", NULL };

			snprintf(n, sizeof(n), "%d", rounds);
			snprintf(f, sizeof(f), "NX2_TEST_FIRST=%llu", first_committed);
			execve(self, argv, envp);
		}
		printf("FAIL: round %d: execve back to A returned\n", round);
		return 1;
	}
	{
		long long diff = (long long)committed - (long long)first_committed;

		printf("after %d rounds: %llu KB committed, %llu KB in round 1, difference %lld KB\n", rounds,
		       committed / 1024, first_committed / 1024, diff / 1024);
		if (diff > MB || diff < -MB) {
			printf("FAIL: guest memory grew by more than 1 MB\n");
			return 1;
		}
	}
	printf("PASS\n");
	return 0;
}

int main(int argc, char **argv)
{
	const char *self = "/bin/execve";

	if (argc >= 4 && !strcmp(argv[1], "B"))
		return guest_b(self, atoi(argv[2]), atoi(argv[3]));
	if (argc >= 4 && !strcmp(argv[1], "A"))
		return guest_a(self, atoi(argv[2]), atoi(argv[3]), getenv("NX2_TEST_FIRST"));
	// Round 1. A bad execve first: the old program must be untouched.
	{
		char *bad[] = { "/bin/nonexistent", NULL };

		if (execve(bad[0], bad, NULL) != -1) {
			printf("FAIL: execve of a missing file returned\n");
			return 1;
		}
		printf("execve of a missing file: -1 (as it should), the program goes on\n");
	}
	return guest_a(self, 1, argc > 1 ? atoi(argv[1]) : 100, NULL);
}
