// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the console's staged JIT for Box64's recompiler
// (Phase 10, ADR 0025, docs/jit-design.md), the platform half of
// host/bridge/jit.c, over libounce's Jit API with kaiHEN's provider
// (-lkaihen) and kaihenJitPublishRanges.
//
// Relied on (kaiHEN 3695f36 libkaihen/JIT.md and source/jit.c, unchanged in
// 605b6ba = 20261201.1 apart from RO's table; libounce
// 7270a6a nx/source/kernel/jit.c; docs/upstream-notes.md):
//  - jitCreate: locked backing and a separate staging buffer from the heap
//    (H, ADR 0010), RO maps the backing read-and-execute in our process
//    (65010) and keeps its own writable alias (65013);
//  - jitTransitionToExecutable: publishes the whole staging buffer (65014)
//    and invalidates the calling thread's range: done once, so the mapping
//    is live, as the Phase 1 probe did before its range publishes;
//  - kaihenJitPublishRanges: merges adjacent ranges, copies their staged
//    bytes into one request (65015), RO copies them through its alias and
//    cleans the data cache, libounce invalidates them on this thread;
//  - other threads invalidate for themselves (jit.c's sync: armICacheInvalidate);
//  - RO records at most 512 mappings per session, gx's code mappings
//    included (Phase 3: refused at the 513th); from kaiHEN 20261201.1,
//    3584 for this program of one 4096-entry table (rolimit.h, nx.c's
//    ro_learn_limit(), ADR 0027). Each region is one record either way.
// Not run anywhere yet: the Phase 10 console checklist is its first run.
//
// The Switch 1 (built without __SWITCH2__, ADR 0032): libnx's Jit API over
// code memory (svcCreateCodeMemory, svcControlCodeMemory: Atmosphere's
// Homebrew loader allows both), which maps the region twice at once, read
// and write and read and execute, with no RO in between. The protocol is
// kept as kaiHEN's: a staging buffer of its own on the heap that the guest
// writes, and a publish that copies the ranges through the writable alias,
// cleans them out of the data cache and invalidates them for this thread's
// instruction fetch. So a byte the guest stages is not live before it is
// published, on either console, and the guest's code is the same.
// Relied on: libnx v4.x nx/source/kernel/jit.c (devkitPro's image, pinned
// in docker/ounce-devkit). Not run on a console: Mac and bench tests only.
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>
#ifdef __SWITCH2__
#include <kaihen.h>
#endif
#include "jit.h"
#include "log.h"
#include "nx_jit.h"

#ifdef __SWITCH2__
static int nx_create(uint64_t len, void **s, void **x, void **cookie)
{
	Jit *j = calloc(1, sizeof(*j));
	Result rc;

	if (!j)
		return -1;
	rc = jitCreate(j, len);
	if (R_FAILED(rc)) {
		log_printf("nx2jit: jitCreate(%lu MB) failed: %#x\n", (unsigned long)(len >> 20), rc);
		free(j);
		return -1;
	}
	if (jitGetRwAddr(j) == jitGetRxAddr(j)) {
		// No separate staging: not kaiHEN's persistent alias (C2).
		log_printf("nx2jit: jitCreate gave no separate staging buffer; refused\n");
		jitClose(j);
		free(j);
		return -1;
	}
	jitTransitionToWritable(j);
	rc = jitTransitionToExecutable(j);
	if (R_FAILED(rc)) {
		log_printf("nx2jit: the first publish of the region failed: %#x\n", rc);
		jitClose(j);
		free(j);
		return -1;
	}
	*s = jitGetRwAddr(j);
	*x = jitGetRxAddr(j);
	*cookie = j;
	return 0;
}

static int nx_publish(void *cookie, void *s, void *x, const struct nx2host_jit_range *r, uint32_t n)
{
	KaihenJitRange k[NX2HOST_JIT_MAX_RANGES];
	Result rc;

	(void)s;
	(void)x;
	for (uint32_t i = 0; i < n; i++) {
		k[i].offset = r[i].offset;
		k[i].size = r[i].bytes;
	}
	rc = kaihenJitPublishRanges(cookie, k, n);
	if (R_FAILED(rc)) {
		log_printf("nx2jit: kaihenJitPublishRanges(%u) failed: %#x\n", n, rc);
		return -1;
	}
	return 0;
}

#else
struct nx1_region {
	Jit j;
	void *staging;   // ours: what the guest writes (S)
};

static int nx_create(uint64_t len, void **s, void **x, void **cookie)
{
	struct nx1_region *r = calloc(1, sizeof(*r));
	Result rc;

	if (!r)
		return -1;
	r->staging = memalign(0x1000, len);
	if (!r->staging) {
		log_printf("nx1jit: no staging buffer of %lu MB\n", (unsigned long)(len >> 20));
		free(r);
		return -1;
	}
	memset(r->staging, 0, len);
	rc = jitCreate(&r->j, len);
	if (R_FAILED(rc)) {
		log_printf("nx1jit: jitCreate(%lu MB) failed: %#x\n", (unsigned long)(len >> 20), rc);
		free(r->staging);
		free(r);
		return -1;
	}
	if (jitGetRwAddr(&r->j) == jitGetRxAddr(&r->j)) {
		// The other kind of libnx Jit: one mapping whose protection is
		// flipped, writable and executable by turns (C1). Refused.
		log_printf("nx1jit: jitCreate gave no code memory (one mapping, flipped); refused\n");
		jitClose(&r->j);
		free(r->staging);
		free(r);
		return -1;
	}
	// Both aliases are live from here: the executable one holds zeroes
	// until something is published.
	memset(jitGetRwAddr(&r->j), 0, len);
	armDCacheFlush(jitGetRwAddr(&r->j), len);
	armICacheInvalidate(jitGetRxAddr(&r->j), len);
	*s = r->staging;
	*x = jitGetRxAddr(&r->j);
	*cookie = r;
	return 0;
}

static int nx_publish(void *cookie, void *s, void *x, const struct nx2host_jit_range *r, uint32_t n)
{
	struct nx1_region *g = cookie;
	uint8_t *rw = jitGetRwAddr(&g->j);

	for (uint32_t i = 0; i < n; i++) {
		memcpy(rw + r[i].offset, (uint8_t *)s + r[i].offset, r[i].bytes);
		armDCacheFlush(rw + r[i].offset, r[i].bytes);
		armICacheInvalidate((uint8_t *)x + r[i].offset, r[i].bytes);
	}
	return 0;
}
#endif

static void nx_invalidate(void *x, uint64_t len)
{
	armICacheInvalidate(x, len);
}

static void nx_destroy(void *cookie, void *s, void *x, uint64_t len)
{
	(void)s;
	(void)x;
	(void)len;
#ifdef __SWITCH2__
	jitClose(cookie);
	free(cookie);
#else
	struct nx1_region *r = cookie;

	jitClose(&r->j);
	free(r->staging);
	free(r);
#endif
}

static const struct jit_platform platform = {
#ifdef __SWITCH2__
	.host = 2,
	.latency_ns = 24000,   // Phase 1: a 4 KB range publish
#else
	.host = 3,             // the Switch 1
	.latency_ns = 2000,    // a copy and the caches: no service call (not measured)
#endif
	.check = 0,
	.create = nx_create,
	.publish = nx_publish,
	.invalidate = nx_invalidate,
	.destroy = nx_destroy,
	.violation = NULL,     // logged by jit.c; the console has no one to tell
};

void nx_jit_start(void)
{
	jit_service_init(&platform);
}
