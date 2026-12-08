// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the CPU benchmark of Phase 7 (docs/perf/box64.md).
// Four fixed workloads, each checked against its known result so a wrong
// answer is a failure, not a fast score:
//   crc     table CRC-32 over a 256 KB buffer, x120 (integer, loads, shifts)
//   mandel  a 160x120 Mandelbrot set, 200 steps, x40 (double arithmetic, SSE2)
//   sort    heap sort of 60,000 integers, x16  (branches, memory)
//   calls   recursive Fibonacci of 30, x20     (calls and returns)
// Each part's rate is work per second; the score is their geometric mean
// scaled so that 1.0 second per part gives 1000 (natively each part takes
// about 50 ms on the bench's Apple cores). Higher is faster. The same
// source builds for aarch64 (the native line of the comparison) and x86-64.
// argv[1] multiplies the work (default 1).
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include "x64test.h"

/* One unit's results, from the first native run (aarch64 and x86-64 agree). */
#ifndef CRC_KNOWN
#define CRC_KNOWN 0xBAF635FCu
#define MANDEL_KNOWN 908819L
#endif

static double now(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

static uint32_t crc_table[256];
static uint8_t data[256 << 10];

static uint32_t crc_part(int reps)
{
	uint32_t c = 0;
	for (uint32_t i = 0; i < 256; i++) {
		uint32_t v = i;
		for (int k = 0; k < 8; k++)
			v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
		crc_table[i] = v;
	}
	for (size_t i = 0; i < sizeof(data); i++)
		data[i] = (uint8_t)(i * 13 + (i >> 8));
	for (int r = 0; r < reps; r++) {
		uint32_t crc = 0xFFFFFFFFu;
		for (size_t i = 0; i < sizeof(data); i++)
			crc = crc_table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
		c ^= crc ^ 0xFFFFFFFFu;
	}
	return c;
}

static long mandel_part(int reps)
{
	long total = 0;
	for (int r = 0; r < reps; r++)
		for (int y = 0; y < 120; y++)
			for (int x = 0; x < 160; x++) {
				double cr = -2.0 + x * (3.0 / 160), ci = -1.2 + y * (2.4 / 120), zr = 0, zi = 0;
				int n = 0;
				while (n < 200 && zr * zr + zi * zi < 4.0) {
					double t = zr * zr - zi * zi + cr;
					zi = 2 * zr * zi + ci;
					zr = t;
					n++;
				}
				total += n;
			}
	return total;
}

static int32_t arr[60000];
static void sift(int32_t *a, long start, long end)
{
	long root = start;
	while (2 * root + 1 <= end) {
		long child = 2 * root + 1, swap = root;
		if (a[swap] < a[child]) swap = child;
		if (child + 1 <= end && a[swap] < a[child + 1]) swap = child + 1;
		if (swap == root) return;
		int32_t t = a[root]; a[root] = a[swap]; a[swap] = t;
		root = swap;
	}
}

static uint64_t sort_part(int reps)
{
	uint64_t sum = 0;
	long n = sizeof(arr) / sizeof(arr[0]);
	for (int r = 0; r < reps; r++) {
		uint32_t s = 2463534242u + r;
		for (long i = 0; i < n; i++) {
			s ^= s << 13; s ^= s >> 17; s ^= s << 5;
			arr[i] = (int32_t)s;
		}
		for (long start = (n - 2) / 2; start >= 0; start--)
			sift(arr, start, n - 1);
		for (long end = n - 1; end > 0; end--) {
			int32_t t = arr[end]; arr[end] = arr[0]; arr[0] = t;
			sift(arr, 0, end - 1);
		}
		for (long i = 1; i < n; i++)
			if (arr[i - 1] > arr[i])
				return 0;
		sum += (uint32_t)arr[n / 2];
	}
	return sum;
}

static long fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static long calls_part(int reps)
{
	long s = 0;
	for (int r = 0; r < reps; r++)
		s += fib(30);
	return s;
}

int main(int argc, char **argv)
{
	int k = argc > 1 ? atoi(argv[1]) : 1;
	if (k < 1)
		k = 1;
	double t0 = now();
	uint32_t c = crc_part(120 * k);
	double t1 = now();
	long m = mandel_part(40 * k);
	double t2 = now();
	uint64_t s = sort_part(16 * k);
	double t3 = now();
	long f = calls_part(20 * k);
	double t4 = now();

	/* known results for one unit of work, times k */
	/* 120k passes of the same buffer: the XOR of an even count of equal CRCs */
	CHECK(c == 0, "crc passes differ: %08x", c);
	uint32_t c1 = 0;
	{
		uint32_t crc = 0xFFFFFFFFu;
		for (size_t i = 0; i < sizeof(data); i++)
			crc = crc_table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
		c1 = crc ^ 0xFFFFFFFFu;
	}
	CHECK(c1 == CRC_KNOWN, "crc %08x", c1);
	CHECK(m == 40L * k * MANDEL_KNOWN, "mandel %ld", m);
	CHECK(s != 0, "sort produced an unsorted array");
	CHECK(f == 20L * k * 832040, "fib %ld", f);

	double parts[4] = { t1 - t0, t2 - t1, t3 - t2, t4 - t3 };
	double logsum = 0;
	for (int i = 0; i < 4; i++)
		logsum += log(k / (parts[i] > 1e-9 ? parts[i] : 1e-9));
	double score = 1000.0 * exp(logsum / 4);
	printf("bench: crc %.3f s, mandel %.3f s, sort %.3f s, calls %.3f s (work x%d)\n", parts[0], parts[1],
	       parts[2], parts[3], k);
	printf("bench: score %.1f\n", score);
	return x64_done();
}
