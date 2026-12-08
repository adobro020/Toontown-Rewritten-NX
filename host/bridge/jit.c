// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the jit namespace of the bridge (jit.h; Phase 10,
// ADR 0025, docs/jit-design.md §5 and §11).
//
// The protocol, as the host keeps it:
//  - epoch: a global count of publishes, at an address the guest reads
//    (info.epoch). Bumped with release order *after* the platform has
//    copied the bytes and invalidated them on the publishing thread, and
//    before the call returns, so whatever the guest stores after the call
//    (a jump-table entry) is ordered after it.
//  - journal: the last JOURNAL ranges published, each with its epoch.
//  - seen: per thread (a thread-local of the host thread the guest thread
//    is), the epoch up to which this thread has invalidated what was
//    published. A sync walks the journal from seen to epoch and
//    invalidates each range on this thread (kaiHEN's JIT.md: "a thread
//    entering newly published code must ... invalidate its own RX
//    instruction range"); when the journal has wrapped, every region's
//    published part.
// The platform does the copying (RO on the console) and the cache work.
#include <stdio.h>
#include <string.h>
#include "bridge.h"
#include "gx.h"
#include "jit.h"
#include "log.h"

#define E_INVAL 22
#define E_NOMEM 12
#define E_NOSPC 28
#define E_NOSYS 38
#define JOURNAL 4096
#define REGION_ALIGN (64UL << 10)
#define REGION_MAX (1UL << 30)
#define COUNTER_MASK 0xFFFFFFE0u
#define COUNTER_MRS 0xD53BE040u   // mrs xN, cntvct_el0 (C4)

static const struct jit_platform *plat;
static struct host_lock *lock;

static struct region {
	uint64_t s, x, len;
	uint64_t top;      // end of the highest range published (what a full sync covers)
	void *cookie;
} regions[NX2HOST_JIT_MAX_REGIONS];
static volatile uint32_t region_count;   // read by the fault handler

static struct entry {
	uint64_t epoch, x, len;
} journal[JOURNAL];
static uint64_t journal_head;   // entries written so far

// The global epoch (info.epoch). Aligned for the guest's 64-bit loads.
static uint64_t epoch __attribute__((aligned(64)));
static __thread uint64_t seen;

static struct nx2host_jit_stats stats;

static uint64_t epoch_now(void)
{
	return __atomic_load_n(&epoch, __ATOMIC_ACQUIRE);
}

static void barrier_isb(void)
{
	// The ranges' invalidations complete, then this thread's pipeline
	// refetches: what kaiHEN asks of a thread entering new code.
	__asm__ volatile("dsb ish\n\tisb" ::: "memory");
}

static long jit_info(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_jit_info info;

	(void)in;
	(void)in_len;
	memset(&info, 0, sizeof(info));
	info.size = sizeof(info);
	info.max_regions = NX2HOST_JIT_MAX_REGIONS;
	info.epoch = (uint64_t)&epoch;
	info.check = plat->check;
	info.host = plat->host;
	info.latency_ns = plat->latency_ns;
	if (out_len > sizeof(info))
		out_len = sizeof(info);
	memcpy(out, &info, out_len);
	return 0;
}

static long jit_region(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_jit_region req;
	void *s, *x, *cookie;
	long ret;

	if (in_len < sizeof(req) || out_len < sizeof(req))
		return -E_INVAL;
	memcpy(&req, in, sizeof(req));
	if (!req.bytes || req.bytes > REGION_MAX || req.bytes % REGION_ALIGN)
		return -E_INVAL;
	host_lock_acquire(lock);
	if (region_count >= NX2HOST_JIT_MAX_REGIONS) {
		ret = -E_NOSPC;
	} else if (plat->create(req.bytes, &s, &x, &cookie)) {
		ret = -E_NOMEM;
	} else {
		struct region *r = &regions[region_count];

		r->s = (uint64_t)s;
		r->x = (uint64_t)x;
		r->len = req.bytes;
		r->top = 0;
		r->cookie = cookie;
		req.id = region_count + 1;
		req.s = r->s;
		req.x = r->x;
		__atomic_store_n(&region_count, region_count + 1, __ATOMIC_RELEASE);
		stats.regions++;
		stats.bytes += req.bytes;
		ret = 0;
	}
	host_lock_release(lock);
	if (ret) {
		log_printf("nx2jit: region %d of %lu MB refused (%s)\n", (int)region_count + 1,
			   (unsigned long)(req.bytes >> 20), ret == -E_NOSPC ? "at most 16" : "no memory");
		return ret;
	}
	log_printf("nx2jit: region %u: %lu MB, staging %#lx, execute %#lx\n", req.id,
		   (unsigned long)(req.bytes >> 20), (unsigned long)req.s, (unsigned long)req.x);
	memcpy(out, &req, sizeof(req));
	return 0;
}

static void violation(uint32_t kind, uint64_t x, uint64_t block_epoch, uint64_t thread_epoch)
{
	char line[200];
	static const char *const what[] = { "?", "an entry into code not invalidated on this thread",
					    "mrs cntvct_el0 in code to publish (C4)",
					    "a publish outside the region" };

	__atomic_add_fetch(&stats.violations, 1, __ATOMIC_RELAXED);
	snprintf(line, sizeof(line), "nx2jit: violation: %s at %#lx (published at epoch %lu, the thread had seen %lu)",
		 what[kind < 4 ? kind : 0], (unsigned long)x, (unsigned long)block_epoch,
		 (unsigned long)thread_epoch);
	log_printf("%s\n", line);
	if (plat->violation)
		plat->violation(line);
}

// C4: generated code must never read the virtual counter (the console ends
// the process). Checked on what is about to become executable.
static int reads_counter(const uint8_t *s, uint64_t len, uint64_t *at)
{
	for (uint64_t o = 0; o + 4 <= len; o += 4) {
		uint32_t w;

		memcpy(&w, s + o, 4);
		if ((w & COUNTER_MASK) == COUNTER_MRS) {
			*at = o;
			return 1;
		}
	}
	return 0;
}

static long jit_publish(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_jit_publish req;
	struct nx2host_jit_range r[NX2HOST_JIT_MAX_RANGES];
	struct nx2host_jit_epochs ans;
	struct region *reg;
	uint64_t t0, bytes = 0, e;
	int rc;

	if (in_len < sizeof(req) || out_len < sizeof(ans))
		return -E_INVAL;
	memcpy(&req, in, sizeof(req));
	if (req.size != sizeof(req) || !req.count || req.count > NX2HOST_JIT_MAX_RANGES ||
	    in_len < sizeof(req) + req.count * sizeof(r[0]) || !req.id ||
	    req.id > __atomic_load_n(&region_count, __ATOMIC_ACQUIRE))
		return -E_INVAL;
	memcpy(r, (const uint8_t *)in + sizeof(req), req.count * sizeof(r[0]));
	reg = &regions[req.id - 1];
	for (uint32_t i = 0; i < req.count; i++) {
		uint64_t at;

		if (!r[i].bytes || r[i].offset > reg->len || r[i].bytes > reg->len - r[i].offset) {
			violation(NX2HOST_JIT_V_RANGE, reg->x + r[i].offset, 0, seen);
			return -E_INVAL;
		}
		if (reads_counter((const uint8_t *)reg->s + r[i].offset, r[i].bytes, &at)) {
			violation(NX2HOST_JIT_V_COUNTER, reg->x + r[i].offset + at, 0, seen);
			return -E_INVAL;
		}
		bytes += r[i].bytes;
	}
	host_lock_acquire(lock);
	t0 = host_now_ns();
	rc = plat->publish(reg->cookie, (void *)reg->s, (void *)reg->x, r, req.count);
	if (rc) {
		host_lock_release(lock);
		log_printf("nx2jit: publish of %u range(s) in region %u failed\n", req.count, req.id);
		return -E_NOMEM;
	}
	stats.publish_ns += host_now_ns() - t0;
	stats.publishes++;
	stats.published += bytes;
	e = epoch + 1;
	for (uint32_t i = 0; i < req.count; i++) {
		struct entry *j = &journal[journal_head++ % JOURNAL];

		j->epoch = e;
		j->x = reg->x + r[i].offset;
		j->len = r[i].bytes;
		if (r[i].offset + r[i].bytes > reg->top)
			reg->top = r[i].offset + r[i].bytes;
	}
	// The publisher's own ranges are current for it (the platform
	// invalidated them on this thread): it is up to date if it was before.
	if (seen == epoch)
		seen = e;
	__atomic_store_n(&epoch, e, __ATOMIC_RELEASE);
	stats.epoch = e;
	host_lock_release(lock);
	ans.size = sizeof(ans);
	ans.pad = 0;
	ans.epoch = e;
	ans.seen = seen;
	memcpy(out, &ans, sizeof(ans));
	return 0;
}

static long jit_sync(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_jit_epochs ans;
	uint64_t e = epoch_now();

	(void)in;
	(void)in_len;
	if (out_len < sizeof(ans))
		return -E_INVAL;
	if (seen < e) {
		host_lock_acquire(lock);
		e = epoch;
		// Newest first, back to what this thread has seen.
		uint64_t n = 0, i = journal_head;

		while (i > 0 && journal[(i - 1) % JOURNAL].epoch > seen && n < JOURNAL) {
			const struct entry *j = &journal[(i - 1) % JOURNAL];

			plat->invalidate((void *)j->x, j->len);
			i--;
			n++;
		}
		if (i > 0 && n == JOURNAL && journal[(i - 1) % JOURNAL].epoch > seen) {
			// Overrun: more was published than the journal keeps.
			for (uint32_t k = 0; k < region_count; k++)
				if (regions[k].top)
					plat->invalidate((void *)regions[k].x, regions[k].top);
			stats.wraps++;
		}
		stats.syncs++;
		stats.synced_ranges += n;
		host_lock_release(lock);
		barrier_isb();
		seen = e;
	}
	ans.size = sizeof(ans);
	ans.pad = 0;
	ans.epoch = e;
	ans.seen = seen;
	memcpy(out, &ans, sizeof(ans));
	return 0;
}

// Without the lock: the console's heartbeat calls this, and must not wait
// behind a publish stuck in RO (the counters are read one by one; a line
// may mix two moments, which is fine for a log).
void jit_service_stats(struct nx2host_jit_stats *out)
{
	memcpy(out, (const void *)&stats, sizeof(*out));
	out->size = sizeof(*out);
	out->epoch = epoch_now();
}

static long jit_stats(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_jit_stats st;

	(void)in;
	(void)in_len;
	jit_service_stats(&st);
	if (out_len > sizeof(st))
		out_len = sizeof(st);
	memcpy(out, &st, out_len);
	return 0;
}

static long jit_violation(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_jit_violation v;

	(void)out;
	(void)out_len;
	if (in_len < sizeof(v))
		return -E_INVAL;
	memcpy(&v, in, sizeof(v));
	violation(v.kind, v.x, v.block_epoch, v.thread_epoch);
	return 0;
}

void jit_service_report(const char *when)
{
	struct nx2host_jit_stats st;

	jit_service_stats(&st);
	if (!st.regions && !st.violations)
		return;
	// "live": this program's regions now; "made": since the process began,
	// all programs of a list together (each program's go at its execve).
	log_printf("nx2jit: %s: regions %u live, %u made (%lu MB of code, as much again of staging), publishes %lu "
		   "(%lu KB, %lu.%03lu ms), syncs %lu (%lu ranges, %lu journal overruns), epoch %lu, violations %lu\n",
		   when, __atomic_load_n(&region_count, __ATOMIC_ACQUIRE), st.regions,
		   (unsigned long)(st.bytes >> 20), (unsigned long)st.publishes,
		   (unsigned long)(st.published >> 10), (unsigned long)(st.publish_ns / 1000000),
		   (unsigned long)(st.publish_ns / 1000 % 1000), (unsigned long)st.syncs,
		   (unsigned long)st.synced_ranges, (unsigned long)st.wraps, (unsigned long)st.epoch,
		   (unsigned long)st.violations);
}

// The program is replaced (execve; a list's next program): its regions go.
// No thread of it is left to run their code.
static void jit_on_exec(void)
{
	jit_service_report("before the next program");
	host_lock_acquire(lock);
	for (uint32_t i = 0; i < region_count; i++)
		plat->destroy(regions[i].cookie, (void *)regions[i].s, (void *)regions[i].x, regions[i].len);
	__atomic_store_n(&region_count, 0, __ATOMIC_RELEASE);
	memset(regions, 0, sizeof(regions));
	memset(journal, 0, sizeof(journal));
	journal_head = 0;
	host_lock_release(lock);
}

int jit_service_owns_x(uint64_t addr)
{
	uint32_t n = __atomic_load_n(&region_count, __ATOMIC_ACQUIRE);

	for (uint32_t i = 0; i < n; i++)
		if (addr >= regions[i].x && addr - regions[i].x < regions[i].len)
			return 1;
	return 0;
}

void jit_service_init(const struct jit_platform *p)
{
	plat = p;
	lock = host_lock_new();
	bridge_register(NX2HOST_JIT, NX2HOST_JIT_INFO, 1, jit_info);
	bridge_register(NX2HOST_JIT, NX2HOST_JIT_REGION, 1, jit_region);
	bridge_register(NX2HOST_JIT, NX2HOST_JIT_PUBLISH, 1, jit_publish);
	bridge_register(NX2HOST_JIT, NX2HOST_JIT_SYNC, 1, jit_sync);
	bridge_register(NX2HOST_JIT, NX2HOST_JIT_STATS, 1, jit_stats);
	bridge_register(NX2HOST_JIT, NX2HOST_JIT_VIOLATION, 1, jit_violation);
	bridge_on_exec_register(NX2HOST_JIT, jit_on_exec);
}
