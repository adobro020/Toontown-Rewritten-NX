// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the bench's model of kaiHEN's staged JIT (Phase 10,
// docs/jit-design.md §11), the platform half of host/bridge/jit.c.
//
// What the console does, and how the bench does the same:
//  - X, RO's execute mapping: read and execute, never writable by the
//    process. Here: a memfd's read-and-execute view. A store to it faults;
//    bench.c's fault handler names it (jit_service_owns_x()).
//  - RO's own writable alias of X, in RO's process: a second, read-and-
//    write view of the memfd, kept in this file and never given out.
//  - S, the staging buffer: separate memory, not an alias (an anonymous
//    mapping), so writing S changes nothing in X until a publish.
//  - Publish: RO copies the ranges and cleans the data cache; libounce
//    invalidates them on the calling thread. Here: memcpy into the alias,
//    __builtin___clear_cache on X for this thread. In nx2-like mode the
//    call takes the console's time (Phase 1: 0.024 ms for 4 KB, about
//    0.37 ms per MB), unless GX_JIT_LATENCY=0.
//  - Under qemu-user (the nx1-like mode, tests/bench/gx-a57.sh sets
//    GX_QEMU_TB_FLUSH=1): qemu keeps its translations of guest code until
//    it sees that code's page written, and it neither watches the second
//    view nor acts on cache maintenance (ic ivau), so code published into
//    reused space ran from stale translations. Each publish then makes the
//    pages of X it covered writable for a moment, which is how qemu learns
//    to drop them; execute permission is never taken away, so no other
//    thread faults. Not done anywhere else: hardware needs only the caches.
//  - Each region is one of RO's records (512, or 3584 with kaiHEN
//    20261201.1: rolimit.h), shared with gx's code mappings: counted in
//    the bench's budget (budget_jit_regions()).
#define _GNU_SOURCE
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "bench_jit.h"
#include "budget.h"
#include "jit.h"
#include "log.h"

#define PUBLISH_NS 24000ULL          // a 4 KB publish on the console (Phase 1)
#define PUBLISH_NS_PER_MB 370000ULL  // and per MB beyond it

struct bench_region {
	void *alias;   // RO's writable view (never given to the guest)
	int fd;
};

static int nx2like, latency;
static void (*fail)(void);

static uint64_t now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
}

static int bench_create(uint64_t len, void **s, void **x, void **cookie)
{
	struct bench_region *r = calloc(1, sizeof(*r));
	void *xv = MAP_FAILED, *wv = MAP_FAILED, *sv = MAP_FAILED;

	if (!r)
		return -1;
	r->fd = memfd_create("nx2jit", MFD_CLOEXEC);
	if (r->fd < 0 || ftruncate(r->fd, (off_t)len))
		goto fail;
	xv = mmap(NULL, len, PROT_READ | PROT_EXEC, MAP_SHARED, r->fd, 0);
	wv = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, r->fd, 0);
	sv = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (xv == MAP_FAILED || wv == MAP_FAILED || sv == MAP_FAILED)
		goto fail;
	r->alias = wv;
	*s = sv;
	*x = xv;
	*cookie = r;
	budget_jit_regions(1);
	return 0;
fail:
	if (xv != MAP_FAILED)
		munmap(xv, len);
	if (wv != MAP_FAILED)
		munmap(wv, len);
	if (sv != MAP_FAILED)
		munmap(sv, len);
	if (r->fd >= 0)
		close(r->fd);
	free(r);
	return -1;
}

static void wait_ns(uint64_t ns)
{
	uint64_t until = now_ns() + ns;

	// An IPC to RO: the thread waits. Short waits spin (a sleep of 24 us
	// takes far longer on Linux), long ones sleep.
	if (ns > 200000) {
		struct timespec ts = { (time_t)(ns / 1000000000ULL), (long)(ns % 1000000000ULL) };

		nanosleep(&ts, NULL);
		return;
	}
	while (now_ns() < until)
		__asm__ volatile("yield");
}

static int qemu_tb_flush;   // GX_QEMU_TB_FLUSH=1: under qemu-user (see the top)

static int bench_publish(void *cookie, void *s, void *x, const struct nx2host_jit_range *rg, uint32_t n)
{
	struct bench_region *r = cookie;
	uint64_t bytes = 0;

	for (uint32_t i = 0; i < n; i++) {
		memcpy((char *)r->alias + rg[i].offset, (char *)s + rg[i].offset, rg[i].bytes);
		bytes += rg[i].bytes;
	}
	// RO cleaned the data cache; the publisher's instruction cache only.
	for (uint32_t i = 0; i < n; i++)
		__builtin___clear_cache((char *)x + rg[i].offset, (char *)x + rg[i].offset + rg[i].bytes);
	if (qemu_tb_flush) {
		long page = sysconf(_SC_PAGESIZE);

		for (uint32_t i = 0; i < n; i++) {
			uintptr_t a = ((uintptr_t)x + rg[i].offset) & ~(uintptr_t)(page - 1);
			uintptr_t b = ((uintptr_t)x + rg[i].offset + rg[i].bytes + page - 1) & ~(uintptr_t)(page - 1);

			mprotect((void *)a, b - a, PROT_READ | PROT_WRITE | PROT_EXEC);
			mprotect((void *)a, b - a, PROT_READ | PROT_EXEC);
		}
	}
	if (latency)
		wait_ns(PUBLISH_NS + (bytes > 4096 ? (bytes - 4096) * PUBLISH_NS_PER_MB / (1 << 20) : 0));
	return 0;
}

static void bench_invalidate(void *x, uint64_t len)
{
	__builtin___clear_cache((char *)x, (char *)x + len);
}

static void bench_destroy(void *cookie, void *s, void *x, uint64_t len)
{
	struct bench_region *r = cookie;

	munmap(x, len);
	munmap(r->alias, len);
	munmap(s, len);
	close(r->fd);
	free(r);
	budget_jit_regions(-1);
}

static void bench_violation(const char *what)
{
	(void)what;
	if (nx2like && fail)
		fail();
}

static struct jit_platform platform = {
	.host = 1,
	.create = bench_create,
	.publish = bench_publish,
	.invalidate = bench_invalidate,
	.destroy = bench_destroy,
	.violation = bench_violation,
};

void bench_jit_start(int nx2like_mode, void (*on_violation)(void))
{
	const char *l = getenv("GX_JIT_LATENCY");

	nx2like = nx2like_mode;
	fail = on_violation;
	latency = nx2like && !(l && *l == '0');
	qemu_tb_flush = getenv("GX_QEMU_TB_FLUSH") && *getenv("GX_QEMU_TB_FLUSH") == '1';
	platform.check = nx2like;
	platform.latency_ns = PUBLISH_NS;
	jit_service_init(&platform);
	if (nx2like)
		log_printf("nx2jit: bench model: separate staging, execute view read-only, the console's "
			   "publish time %s, every entry checked\n", latency ? "on" : "off (GX_JIT_LATENCY=0)");
}
