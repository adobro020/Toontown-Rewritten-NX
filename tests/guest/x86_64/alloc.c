// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: the memory allocator under stress.
// 100,000 operations of malloc, calloc, realloc and free on up to 4,096
// live blocks from 1 byte to 1 MB (the large ones are mmap'd by glibc),
// each block filled with a pattern from its own seed and checked before it
// goes. Box64 wraps malloc to the guest's aarch64 glibc, whose mmap and
// brk go to gx; then the same with x86 code's own mmap/munmap.
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include "x64test.h"

#define SLOTS 4096
#define OPS 100000

static uint64_t rng = 0x9e3779b97f4a7c15ULL;
static uint64_t next(void)
{
	rng ^= rng << 13;
	rng ^= rng >> 7;
	rng ^= rng << 17;
	return rng;
}

struct slot {
	uint8_t *p;
	size_t n;
	uint8_t seed;
};
static struct slot slots[SLOTS];

/* Blocks above 4 KB are filled and checked at a prime stride: every page
 * is touched, and an interpreter does not spend minutes on bytes. */
static size_t stride(size_t n) { return n > 4096 ? 61 : 1; }

static void fill(struct slot *s)
{
	for (size_t i = 0; i < s->n; i += stride(s->n))
		s->p[i] = (uint8_t)(s->seed + i * 31);
}

static int intact(const struct slot *s, size_t n)
{
	for (size_t i = 0; i < n; i += stride(s->n))
		if (s->p[i] != (uint8_t)(s->seed + i * 31))
			return 0;
	return 1;
}

static size_t pick_size(void)
{
	uint64_t r = next();
	switch (r % 16) {
	case 0: return 1 + r % (1 << 20);        /* up to 1 MB: glibc mmaps these */
	case 1: case 2: return 1 + r % 65536;
	default: return 1 + r % 512;
	}
}

int main(void)
{
	size_t live = 0, peak = 0, bytes = 0, peak_bytes = 0;
	long bad = 0;

	for (long op = 0; op < OPS; op++) {
		struct slot *s = &slots[next() % SLOTS];
		uint64_t what = next() % 10;

		if (s->p) {
			if (!intact(s, s->n))
				bad++;
			if (what < 3) {   /* grow or shrink, keep what fits */
				size_t n = pick_size(), keep = n < s->n ? n : s->n;
				uint8_t *q = realloc(s->p, n);
				if (!q) { bad++; continue; }
				s->p = q;
				if (!intact(s, keep))
					bad++;
				bytes += n - s->n;
				s->n = n;
				fill(s);
				continue;
			}
			bytes -= s->n;
			free(s->p);
			s->p = NULL;
			live--;
			continue;
		}
		s->n = pick_size();
		s->seed = (uint8_t)next();
		if (what < 2) {
			s->p = calloc(1, s->n);
			if (s->p)
				for (size_t i = 0; i < s->n; i += stride(s->n))
					if (s->p[i]) { bad++; break; }
		} else {
			s->p = malloc(s->n);
		}
		if (!s->p) { bad++; continue; }
		fill(s);
		live++;
		bytes += s->n;
		if (live > peak) peak = live;
		if (bytes > peak_bytes) peak_bytes = bytes;
	}
	for (int i = 0; i < SLOTS; i++)
		if (slots[i].p) {
			if (!intact(&slots[i], slots[i].n))
				bad++;
			free(slots[i].p);
		}
	CHECK(bad == 0, "%ld blocks lost their contents or could not be had", bad);

	/* The program's own mmap: 64 MB touched page by page, part given back. */
	size_t len = 64UL << 20;
	uint8_t *m = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	CHECK(m != MAP_FAILED, "mmap of 64 MB");
	if (m != MAP_FAILED) {
		for (size_t i = 0; i < len; i += 4096)
			m[i] = (uint8_t)(i >> 12);
		CHECK(munmap(m + (16UL << 20), 16UL << 20) == 0, "munmap of a middle part");
		CHECK(m[len - 4096] == (uint8_t)((len - 4096) >> 12) && m[4096] == 1, "contents kept");
		CHECK(mprotect(m, 4096, PROT_READ) == 0, "mprotect read-only");
		munmap(m, len);
	}
	/* An executable mapping, as a JIT would ask: Box64 records the
	 * protection for the program; the host is never asked to execute. */
	void *x = mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	CHECK(x != MAP_FAILED, "mmap of a page writable and executable for the program");
	if (x != MAP_FAILED)
		munmap(x, 4096);
	printf("alloc: %d operations, at most %zu blocks and %zu KB live\n", OPS, peak, peak_bytes >> 10);
	return x64_done();
}
