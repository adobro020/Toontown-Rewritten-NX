// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: time sources. clock_gettime of the
// clocks the engine and glibc use, gettimeofday, time(), and rdtsc/rdtscp,
// which Box64 emulates (from the host's clock in this build: the console
// kills a process that reads cntvct_el0, C4). Each must move forward, agree
// with the others over a measured sleep, and rdtsc's rate must be steady.
#include <stdint.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <x86intrin.h>
#include "x64test.h"

static double now(clockid_t c)
{
	struct timespec ts;
	clock_gettime(c, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(void)
{
	struct timeval tv;
	unsigned aux;

	double m0 = now(CLOCK_MONOTONIC), r0 = now(CLOCK_REALTIME), b0 = now(CLOCK_BOOTTIME);
	double c0 = now(CLOCK_PROCESS_CPUTIME_ID);
	uint64_t t0 = __rdtsc(), p0 = __rdtscp(&aux);
	gettimeofday(&tv, NULL);
	double g0 = tv.tv_sec + tv.tv_usec / 1e6;
	time_t s0 = time(NULL);

	CHECK(r0 > 1.7e9, "realtime clock is set: %.0f", r0);
	CHECK(s0 >= (time_t)r0 - 1 && s0 <= (time_t)r0 + 1, "time() %ld vs realtime %.0f", (long)s0, r0);
	CHECK(g0 > r0 - 1 && g0 < r0 + 1, "gettimeofday %.6f vs realtime %.6f", g0, r0);

	/* Monotonic: 100,000 reads, never backwards. */
	double last = now(CLOCK_MONOTONIC);
	uint64_t lt = __rdtsc();
	long back = 0, tback = 0;
	for (int i = 0; i < 100000; i++) {
		double t = now(CLOCK_MONOTONIC);
		uint64_t c = __rdtsc();
		back += t < last;
		tback += c < lt;
		last = t;
		lt = c;
	}
	CHECK(back == 0, "CLOCK_MONOTONIC went back %ld times", back);
	CHECK(tback == 0, "rdtsc went back %ld times", tback);

	/* 300 ms asleep: every clock moves by about that, rdtsc at a steady rate. */
	usleep(300 * 1000);
	double m1 = now(CLOCK_MONOTONIC), r1 = now(CLOCK_REALTIME), b1 = now(CLOCK_BOOTTIME);
	uint64_t t1 = __rdtsc();
	double dm = m1 - m0;
	CHECK(dm >= 0.29 && dm < 2.0, "monotonic moved %.3f s over a 0.3 s sleep", dm);
	CHECK(r1 - r0 > dm - 0.05 && r1 - r0 < dm + 0.05, "realtime moved %.3f s, monotonic %.3f", r1 - r0, dm);
	CHECK(b1 - b0 > dm - 0.05 && b1 - b0 < dm + 0.05, "boottime moved %.3f s", b1 - b0);
	double rate1 = (t1 - t0) / dm;
	usleep(200 * 1000);
	double m2 = now(CLOCK_MONOTONIC);
	uint64_t t2 = __rdtsc();
	double rate2 = (t2 - t1) / (m2 - m1);
	CHECK(rate1 > 1e8 && rate2 / rate1 > 0.9 && rate2 / rate1 < 1.1, "rdtsc rate %.3g then %.3g per second",
	      rate1, rate2);
	CHECK(p0 >= t0, "rdtscp after rdtsc");
	double cpu = now(CLOCK_PROCESS_CPUTIME_ID) - c0;
	printf("time: rdtsc %.2f GHz, sleep of 0.3 s measured %.3f s, %.3f s of CPU (informational)\n",
	       rate1 / 1e9, dm, cpu);
	return x64_done();
}
