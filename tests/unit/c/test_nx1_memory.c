// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the Switch 1's guest memory
// (runtime/host/nx.c, the code memory sections without __SWITCH2__; ADR 0033,
// ADR 0034), run against a model of the kernel: every map call is a record
// the kernel never merges, and a protection change cuts one. The code itself
// cannot run on the bench (its memory is Linux's), and on the console a
// mistake ends the process without a word (C1). tests/unit/test_nx1_memory_c.py
// cuts the sections out of nx.c into nx1_*.inc, so this tests what ships.
#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint64_t u64;
typedef uint32_t u32;
typedef uint32_t Result;
typedef int Handle;
typedef int Mutex;
#define R_FAILED(r) ((r) != 0)
#define R_SUCCEEDED(r) ((r) == 0)
#define GX_PAGE 0x1000UL
#define GX_PROT_READ 1
#define GX_PROT_WRITE 2
#define GX_PROT_EXEC 4
enum { Perm_None = 0, Perm_R = 1, Perm_W = 2, Perm_Rw = 3, Perm_X = 4, Perm_Rx = 5 };

static Mutex mem_lock;
static void mutexLock(Mutex *m) { (void)m; }
static void mutexUnlock(Mutex *m) { (void)m; }
static void armDCacheFlush(void *a, size_t l) { (void)a; (void)l; }
static void armICacheInvalidate(void *a, size_t l) { (void)a; (void)l; }
static void host_log(const char *fmt, ...) { (void)fmt; }   // quiet: the tests say what fails
static int ran_out;

// The kernel, as far as records go: what each arena page is mapped from (a
// map call's number) and its protection; 0xff for not mapped.
#define PAGES 65536
#define UNMAPPED 0xff
static unsigned char kperm[PAGES];
static unsigned kcall[PAGES];
static unsigned calls_made, map_calls, perm_calls;

#include "nx1_leaf.inc"

static struct span {
	u64 start, end;
} spans[4];
static int span_count;
static u64 window_start, window_end;

#include "nx1_pool.inc"

static size_t kpage(u64 addr) { return (addr - (u64)arena) / GX_PAGE; }

// The kernel aliases the pool's pages at the arena's: modelled by copying.
static Result code_map(u64 dst, u64 src, u64 len)
{
	size_t p = kpage(dst);

	map_calls++;
	calls_made++;
	for (size_t i = 0; i < len / GX_PAGE; i++) {
		assert(kperm[p + i] == UNMAPPED);
		kperm[p + i] = Perm_None;
		kcall[p + i] = calls_made;
	}
	memcpy((void *)dst, (void *)src, len);
	return 0;
}

static Result code_unmap(u64 dst, u64 src, u64 len)
{
	size_t p = kpage(dst);

	for (size_t i = 0; i < len / GX_PAGE; i++) {
		assert(kperm[p + i] != UNMAPPED);
		kperm[p + i] = UNMAPPED;
	}
	memcpy((void *)src, (void *)dst, len);
	memset((void *)dst, 0x5a, len);
	return 0;
}

static Result code_permission(u64 addr, u64 len, u32 perm)
{
	size_t p = kpage(addr);

	perm_calls++;
	for (size_t i = 0; i < len / GX_PAGE; i++) {
		assert(kperm[p + i] != UNMAPPED);
		kperm[p + i] = (unsigned char)perm;
	}
	return 0;
}

static Result svcSetMemoryPermission(void *addr, size_t len, u32 perm)
{
	return code_permission((u64)addr, len, perm);
}

enum { NX1_MAP, NX1_UNMAP, NX1_PERM, NX1_DATA_RW, NX1_REMAP, NX1_KINDS };
static void nx1_count(int kind, u64 len) { (void)kind; (void)len; }

#include "nx1_memory.inc"

static int failures;

static void expect(const char *what, long got, long want)
{
	if (got != want) {
		printf("FAIL %s: got %ld, wanted %ld\n", what, got, want);
		failures++;
	}
}

// The kernel's records in the arena: a new one wherever the map call or
// the protection changes.
static long records(void)
{
	long r = 0;

	for (size_t i = 0; i < PAGES; i++)
		if (kperm[i] != UNMAPPED && (i == 0 || kperm[i - 1] == UNMAPPED || kcall[i - 1] != kcall[i] ||
					     kperm[i - 1] != kperm[i]))
			r++;
	return r;
}

static long mapped(void)
{
	long n = 0;

	for (size_t i = 0; i < PAGES; i++)
		n += kperm[i] != UNMAPPED;
	return n;
}

static void *at(size_t page) { return arena + page * GX_PAGE; }

static int zero(size_t page, size_t n)
{
	for (size_t i = 0; i < n * GX_PAGE; i++)
		if (((uint8_t *)at(page))[i])
			return 0;
	return 1;
}

static void setup(size_t pool_size)
{
	static uint8_t *arena_mem, *pool_mem;

	if (!arena_mem) {
		arena_mem = aligned_alloc(GX_PAGE, PAGES * GX_PAGE);
		leaves = calloc(PAGES / LEAF_PAGES + 1, sizeof(*leaves));
	}
	free(pool_mem);
	free(pool_used);
	for (size_t l = 0; l < PAGES / LEAF_PAGES + 1; l++) {
		free(leaves[l]);
		leaves[l] = NULL;
	}
	memset(kperm, UNMAPPED, sizeof(kperm));
	arena = arena_mem;
	window_start = (u64)arena;
	window_end = window_start + PAGES * GX_PAGE;
	// One free run that starts and ends off a granule, as find_spans()'s
	// margins leave them.
	spans[0].start = window_start + 100 * GX_PAGE;
	spans[0].end = window_end - 37 * GX_PAGE;
	span_count = 1;
	pool_pages = pool_free = pool_size;
	pool_hint = 0;
	pool = pool_mem = aligned_alloc(GX_PAGE, pool_size * GX_PAGE);
	pool_used = calloc(pool_size, 1);
	kernel_blocks = 0;
	map_calls = perm_calls = 0;
}

static const int DATA = GX_PROT_READ | GX_PROT_WRITE, CODE = GX_PROT_READ | GX_PROT_EXEC;

static void small_commits_share_one_granule(void)
{
	setup(4096);
	// Sixteen 4 KB commits in one granule: one map, one record.
	for (size_t p = 128; p < 128 + 16; p++) {
		expect("commit", commit_upstream(at(p), GX_PAGE, DATA), 0);
		expect("zeroed", zero(p, 1), 1);
		memset(at(p), 0xab, GX_PAGE);
	}
	expect("map calls for 16 small commits", map_calls, 1);
	expect("records", records(), 1);
	expect("mapped", mapped(), GRANULE);
	expect("read and write", kperm[130], Perm_Rw);

	// Let go and asked again: zeroes, and no call.
	expect("decommit", host_decommit(at(130), GX_PAGE), 0);
	expect("still mapped", kperm[130], Perm_Rw);
	expect("commit again", commit_upstream(at(130), GX_PAGE, DATA), 0);
	expect("zeroed again", zero(130, 1), 1);
	expect("no new map", map_calls, 1);

	// All of it let go: the granule is unmapped and the pool whole again.
	expect("decommit all", host_decommit(at(128), 16 * GX_PAGE), 0);
	expect("unmapped", mapped(), 0);
	expect("pool back", (long)pool_free, 4096);
}

static void data_protection_is_no_call(void)
{
	// ADR 0033's read-only request on read-and-write data: no call, and a
	// result (it once read an uninitialized one).
	setup(4096);
	expect("commit", commit_upstream(at(200), 4 * GX_PAGE, DATA), 0);
	perm_calls = 0;
	expect("protect read-only", host_protect(at(200), 4 * GX_PAGE, GX_PROT_READ), 0);
	expect("protect none", host_protect(at(200), 4 * GX_PAGE, 0), 0);
	expect("no call", perm_calls, 0);
	expect("still read and write", kperm[201], Perm_Rw);
	expect("records", records(), 1);
}

static void code_beside_spares(void)
{
	setup(4096);
	expect("data", commit_upstream(at(256), GX_PAGE, DATA), 0);
	// Code in the same granule, over spares: they make way.
	expect("code", commit_upstream(at(270), 4 * GX_PAGE, CODE), 0);
	expect("code is read and execute", kperm[271], Perm_Rx);
	expect("zeroed code", zero(270, 4), 1);
	expect("data kept", kperm[256], Perm_Rw);
	// Data made code goes through a fresh mapping (set_protection()).
	memset(at(256), 0xc3, GX_PAGE);
	expect("data to code", host_protect(at(256), GX_PAGE, CODE), 0);
	expect("now code", kperm[256], Perm_Rx);
	expect("bytes kept", ((uint8_t *)at(256))[17], 0xc3);
	// Code let go is unmapped at once.
	expect("decommit code", host_decommit(at(270), 4 * GX_PAGE), 0);
	expect("code unmapped", kperm[271], UNMAPPED);
	expect("decommit the rest", host_decommit(at(256), GX_PAGE), 0);
	expect("all unmapped", mapped(), 0);
	expect("pool back", (long)pool_free, 4096);
}

static void granules_stay_in_the_span(void)
{
	setup(4096);
	// The span starts at page 100 and ends at PAGES - 37.
	expect("commit at the start", commit_upstream(at(100), GX_PAGE, DATA), 0);
	expect("nothing before the span", kperm[99], UNMAPPED);
	expect("up to the granule's end", kperm[127], Perm_Rw);
	expect("commit at the end", commit_upstream(at(PAGES - 38), GX_PAGE, DATA), 0);
	expect("nothing after the span", kperm[PAGES - 37], UNMAPPED);
	expect("from the granule's start", kperm[PAGES - 64], Perm_Rw);
}

static void short_pool(void)
{
	// A pool too small for spares: what is asked only, then spares given
	// back when even that does not fit.
	setup(160);
	expect("first", commit_upstream(at(1024), GX_PAGE, DATA), 0);
	expect("with spares", mapped(), GRANULE);
	expect("second", commit_upstream(at(2048), GX_PAGE, DATA), 0);
	expect("second granule too", mapped(), 2 * GRANULE);
	// 32 pages left, an eighth of the pool is 20: no spares from here.
	expect("third", commit_upstream(at(4096), 8 * GX_PAGE, DATA), 0);
	expect("third as asked", mapped(), 2 * GRANULE + 8);
	// More than is left: the spares go back to the pool.
	expect("fourth", commit_upstream(at(8192), 40 * GX_PAGE, DATA), 0);
	expect("fourth zeroed", zero(8192, 40), 1);
	expect("spares given back", (long)all_spares(0), 0);
	expect("what is in use", mapped(), 1 + 1 + 8 + 40);
	expect("no more", commit_upstream(at(12288), 200 * GX_PAGE, DATA), -1);
}

// Many small commits and decommits near a moving point, as allocators make
// them: every page asked reads zeroes, every page in use is mapped, nothing
// else is mapped but spares, and the records stay near one per granule.
static void churn(void)
{
	static char state[PAGES];
	size_t cursor = 200;
	long peak = 0;

	setup(40000);
	memset(state, 0, sizeof(state));
	srand(7);
	for (int it = 0; it < 100000; it++) {
		size_t n = rand() % 10 ? 1 + rand() % 8 : 16 + rand() % 200;
		size_t p = cursor > 4096 ? cursor - rand() % 4096 : 100 + rand() % 4096;
		int used = 0;

		kernel_blocks = 0;   // recount_blocks() does this on the console
		if (p + n >= PAGES - 37)
			continue;
		for (size_t i = p; i < p + n; i++)
			used |= state[i];
		if (!used && rand() % 3) {
			if (commit_upstream(at(p), n * GX_PAGE, DATA)) {
				expect("churn commit", -1, 0);
				break;
			}
			if (!zero(p, n))
				expect("churn zeroes", 0, 1);
			memset(at(p), 0xab, n * GX_PAGE);
			memset(&state[p], 1, n);
			if (p + n > cursor)
				cursor = p + n;
		} else {
			size_t q = p;

			while (q < p + n && state[q])
				q++;
			if (q > p && rand() % 2) {
				expect("churn decommit", host_decommit(at(p), (q - p) * GX_PAGE), 0);
				memset(&state[p], 0, q - p);
			}
		}
		if (it % 1000 == 0 && records() > peak)
			peak = records();
	}
	{
		long in_use = 0, bad = 0, granules = 0;

		for (size_t i = 0; i < PAGES; i++) {
			in_use += state[i];
			bad += state[i] && kperm[i] != Perm_Rw;
		}
		for (size_t g = 0; g < PAGES; g += GRANULE)
			for (size_t i = g; i < g + GRANULE; i++)
				if (kperm[i] != UNMAPPED) {
					granules++;
					break;
				}
		expect("churn: pages in use mapped read and write", bad, 0);
		expect("churn: mapped is in use or spare", mapped(), in_use + (long)all_spares(0));
		printf("churn: %ld pages in use, %zu spare, %ld granules, %ld records (peak %ld), %u map calls\n",
		       in_use, all_spares(0), granules, records(), peak, map_calls);
		if (records() > granules + 2)
			expect("churn: about one record a granule", records(), granules);
		for (size_t i = 0; i < PAGES; i++)
			if (state[i])
				host_decommit(at(i), GX_PAGE);
		expect("churn: all unmapped at the end", mapped(), 0);
		expect("churn: pool whole", (long)pool_free, 40000);
	}
}

int main(void)
{
	small_commits_share_one_granule();
	data_protection_is_no_call();
	code_beside_spares();
	granules_stay_in_the_span();
	short_pool();
	churn();
	printf("nx1_memory: %d failures\n", failures);
	return failures != 0;
}
