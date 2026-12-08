// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the console's budgets on the bench (see budget.h).
//
// One byte per page of the arena holds the page's host state. The block
// count is kept as the number of places where two neighbouring pages differ
// (plus one), updated over the range each change touches, so a change costs
// what the range costs. The code mappings are a table of ranges like the
// console host's.
#include <string.h>
#include <sys/mman.h>
#include "budget.h"
#include "gx.h"

#define ST_MAPPED 0x80
#define ST_IMAGES 0x40
#define ST_PROT 0x07

#define MAX_CODE 8192

static uint8_t *state;
static uint64_t base, pages, img_lo, img_hi;   // img_* in pages
static struct budget_peaks peaks;
static struct {
	uint64_t p, n;
} code[MAX_CODE];
static int code_count;
static long jit_regions;   // budget_jit_regions()
#define JIT_REGION_BLOCKS 3
static struct host_lock *lock;

int budget_init(uint64_t arena, uint64_t size, uint64_t image_lo, uint64_t image_hi)
{
	base = arena;
	pages = size / GX_PAGE;
	img_lo = (image_lo - arena) / GX_PAGE;
	img_hi = (image_hi - arena) / GX_PAGE;
	// One byte per page of tens of gigabytes: only what is touched costs.
	state = mmap(NULL, pages, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	if (state == MAP_FAILED) {
		state = NULL;
		return -1;
	}
	peaks.blocks = peaks.blocks_peak = 1;   // the arena, all one gap
	lock = host_lock_new();
	return 0;
}

enum budget_window budget_window_of(uint64_t addr)
{
	uint64_t p = (addr - base) / GX_PAGE;

	return p >= img_lo && p < img_hi ? BUDGET_IMAGES : BUDGET_DATA;
}

static unsigned long edges(uint64_t from, uint64_t to)
{
	unsigned long n = 0;

	// Pairs (i, i+1) with i in [from, to).
	for (uint64_t i = from; i < to; i++)
		n += state[i] != state[i + 1];
	return n;
}

static void code_add(uint64_t p, uint64_t n)
{
	if (code_count < MAX_CODE) {
		code[code_count].p = p;
		code[code_count++].n = n;
	}
	peaks.code = code_count + jit_regions;
	if (peaks.code > peaks.code_peak)
		peaks.code_peak = peaks.code;
}

// As the console's jit_unmap(): every mapping that touches [p, p+n) goes, and
// what of it lies outside is mapped again.
static void code_remove(uint64_t p, uint64_t n)
{
	for (int i = 0; i < code_count;) {
		uint64_t ep = code[i].p, en = code[i].n;

		if (ep + en <= p || p + n <= ep) {
			i++;
			continue;
		}
		code[i] = code[--code_count];
		if (ep < p)
			code_add(ep, p - ep);
		if (ep + en > p + n)
			code_add(p + n, ep + en - (p + n));
	}
	peaks.code = code_count + jit_regions;
}

void budget_mapped(uint64_t addr, uint64_t len, int mapped, int prot)
{
	uint64_t first = (addr - base) / GX_PAGE, n = len / GX_PAGE, end = first + n;
	uint64_t lo, hi;
	unsigned long before;

	if (!state || !n || end > pages)
		return;
	host_lock_acquire(lock);
	lo = first ? first - 1 : 0;
	hi = end < pages ? end : pages - 1;
	before = edges(lo, hi);
	// Runs of the old state, for the windows' totals and the code table.
	for (uint64_t p = first, q; p < end; p = q) {
		uint8_t old = state[p];
		int images = p >= img_lo && p < img_hi;
		uint64_t bytes;

		for (q = p; q < end && state[q] == old && (q >= img_lo && q < img_hi) == images; q++)
			;
		bytes = (q - p) * GX_PAGE;
		if (old & ST_MAPPED) {
			if (images)
				peaks.images -= bytes;
			else
				peaks.data -= bytes;
		}
		if (mapped) {
			if (images)
				peaks.images += bytes;
			else
				peaks.data += bytes;
		}
		if (images) {
			int was_code = (old & ST_MAPPED) && (old & GX_PROT_EXEC);
			int is_code = mapped && (prot & GX_PROT_EXEC);

			if (was_code && !is_code)
				code_remove(p, q - p);
			else if (!was_code && is_code)
				code_add(p, q - p);
		}
	}
	for (uint64_t p = first; p < end; p++)
		state[p] = mapped ? (uint8_t)(ST_MAPPED | (prot & ST_PROT) |
					      (p >= img_lo && p < img_hi ? ST_IMAGES : 0))
				  : 0;
	peaks.blocks = peaks.blocks - before + edges(lo, hi);
	if (peaks.blocks > peaks.blocks_peak)
		peaks.blocks_peak = peaks.blocks;
	if (peaks.data > peaks.data_peak)
		peaks.data_peak = peaks.data;
	if (peaks.images > peaks.images_peak)
		peaks.images_peak = peaks.images;
	host_lock_release(lock);
}

int budget_any_exec(uint64_t addr, uint64_t len)
{
	uint64_t first = (addr - base) / GX_PAGE, n = len / GX_PAGE;

	if (!state)
		return 0;
	for (uint64_t p = first; p < first + n && p < pages; p++)
		if ((state[p] & ST_MAPPED) && (state[p] & GX_PROT_EXEC))
			return 1;
	return 0;
}

void budget_get(struct budget_peaks *out)
{
	if (lock)
		host_lock_acquire(lock);
	*out = peaks;
	if (lock)
		host_lock_release(lock);
}

void budget_jit_regions(int delta)
{
	if (lock)
		host_lock_acquire(lock);
	jit_regions += delta;
	peaks.code = code_count + jit_regions;
	if (peaks.code > peaks.code_peak)
		peaks.code_peak = peaks.code;
	peaks.blocks += JIT_REGION_BLOCKS * delta;
	if (peaks.blocks > peaks.blocks_peak)
		peaks.blocks_peak = peaks.blocks;
	if (lock)
		host_lock_release(lock);
}
