// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the gx host layer and entry point for the Switch 2
// (libounce, kaiHEN): the Phase 3 console test build, Toontown-Rewritten-NX.nro.
// Built without __SWITCH2__ (runtime/build-nx.sh SWITCH=1, ADR 0032), the same
// host for the Switch 1 (libnx, Atmosphere's Homebrew loader): only the guest
// memory, the code mappings and the heap differ, marked where they do.
//
// Derived from Chromium NX gx/host_nx.c at 8652bc7 (GPL-2.0; THIRD_PARTY.md).
// Kept from it, as it is apart from the numbers marked: the Switch 2's guest
// memory (data in the alias region by svcMapPhysicalMemory, images in a
// window of the stack region from a pool of the heap, code by RO's
// MapJitCode), the heap given back in __libnx_initheap(), the threads and
// their cores, the kernel's priority for syscalls, the network, the root
// image as a disk, leave(). Left out: the browser (EGL/GLES, Wayland, the
// overlay, the debugging pipe, video, sound, the pad as a game controller),
// the launcher and the updater, the menu, the profiler.
//
// Phase 6: the login UI (host/gui/, nx/gui_nx.c) runs on a thread of its own
// and is the host side of the protocol for a test list program marked
// "@ui"; it hands the screen over at the handoff, and this file then waits
// for the list to end and leaves (C9).
//
// Phase 8: the display, audio and input the guest's shims use (nx_av.c,
// host/bridge/av.h), the guest's from the handoff on. The display test list
// (data/nx2-test/list.txt saying "display") has no login: the screen is the
// guest's from the start.
//
// Added here: the host log with its redaction filter and stage markers
// (host/platform/log.c, under sdmc:/switch/<app>/logs/), the bridge, the
// host pipes, hostfs mounts of the app's own folders, a test list run in
// one process (/etc/console.txt of the root image), and the budgets of ADR
// 0010 printed after each program (kernel blocks counted with
// svcQueryMemory over the whole address space, gaps included; code
// mappings from the RO table).
//
// On the SD card (rule 6: nothing outside it is touched):
//   sdmc:/switch/<app>/<app>.nro   this program, <app> being Toontown-Rewritten-NX
//                                  (Switch 1) or Toontown-Rewritten-NX2 (Switch 2)
//   sdmc:/switch/<app>/rootfs.ext4   the root, read-only
//   sdmc:/switch/<app>/data/ game/ cache/   mounted at /mnt/data, /mnt/game, /mnt/cache
//   sdmc:/switch/<app>/logs/runtime.log
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <switch.h>
#ifdef __SWITCH2__
#include <kaihen.h>
#endif
#include <lkl.h>
#include <lkl_host.h>
#include "gx.h"
#include "nat.h"
#include "gxext.h"
#include "hostpipes.h"
#include "runlist.h"
#include "guestenv.h"
#include "protodrive.h"
#include "cachetmp.h"
#include "enginelogs.h"
#include "session.h"
#include "bridge.h"
#include "log.h"
#include "gq.h"
#include "gui_nx.h"
#include "nx_av.h"
#include "nx_jit.h"
#include "jit.h"
#include "rolimit.h"
#include "netaddr.h"
#include "tapnet.h"

#ifndef TTR_COMMIT
#define TTR_COMMIT "unknown"
#endif

// The app's folder is the console's (runtime/build-nx.sh, ADR 0032):
// Toontown-Rewritten-NX on the Switch 1, Toontown-Rewritten-NX2 on the Switch 2.
#ifndef APP_NAME
#error "APP_NAME is set by runtime/build-nx.sh"
#endif
#define APP_DIR "sdmc:/switch/" APP_NAME
#define SD_APP_DIR "/switch/" APP_NAME
#define ROOT_IMAGE APP_DIR "/rootfs.ext4"
#define LOG_PATH APP_DIR "/logs/runtime.log"
#define TEST_LIST "/etc/console.txt"

#ifdef __SWITCH2__
#define CONSOLE_NAME "Switch 2"
#define CONSOLE_HOST 2   // nx2host_info.host
// The host keeps H of the heap (ADR 0010); the rest is the guest's data.
#define HOST_HEAP (2048UL << 20)
#else
#define CONSOLE_NAME "Switch 1"
#define CONSOLE_HOST 3
// The whole heap is the host's, the guest's pool carved out of it
// (host_reserve()); for the log, what is left of it is reported there.
#define HOST_HEAP (0UL)
#endif
#define KERNEL_MEM "256M"
#define MAIN_STACK (4UL << 20)
// 4 MB: a guest thread's GL calls run on its host stack (gx_hostcall), and
// Zink compiles shaders on the calling thread (Budgets item 5, Phase 8).
#define THREAD_STACK (4UL << 20)
#define GUEST_PRIO 0x3B   // the only priority Horizon time-slices
#define KERNEL_PRIO 0x2C
#define WATCHDOG_PRIO 0x2B   // above the kernel and the UI (0x2C)

static Mutex mem_lock;
static volatile int ran_out;         // memory was refused (for the log)
static volatile int finished;        // the list is done: the main thread may leave
static volatile int exit_code;       // the last program's (the loading screen: ADR 0031)
static volatile int kernel_up;       // the kernel started: the probe may ask it
static int ui_used;                  // a program of the list was the login UI's (@ui)
static volatile int status_failed = -1, status_total;
static u64 cores = 0x3f;
static int core_list[64], core_count;

static void cores_init(void)
{
	u64 mask = 0;

	if (R_SUCCEEDED(svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)) && mask)
		cores = mask;
	core_count = 0;
	for (int i = 0; i < 64; i++)
		if (cores >> i & 1)
			core_list[core_count++] = i;
	mutexInit(&mem_lock);
}

// ---------- logging ----------

static uint64_t clock_ns(void) { return armTicksToNs(armGetSystemTick()); }
static uint64_t start_ns;
static uint64_t since_start(void) { return clock_ns() - start_ns; }
static uint64_t ms_since_start(void) { return since_start() / 1000000ULL; }

void host_log(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	log_vprintf(fmt, ap);
	va_end(ap);
}

void host_stage(const char *name, int begin, long rc)
{
	if (begin)
		stage_begin(name);
	else
		stage_end(name, rc);
}

// The engine's own log (its Python tracebacks) into this log, through the
// filter, once, after the engine has exited and only when the game log is
// kept (ADR 0018, 0019; enginelogs.c). A breadcrumb around it (C1).
static void engine_log_copy(void)
{
	static int done;

	if (done || !session_handed_off() || !session_game_log())
		return;
	done = 1;
	host_stage("engine-log", 1, 0);
	host_stage("engine-log", 0, enginelogs_dump("/mnt/game", host_log));
}

// After a program of a list, before the next one starts in place.
void host_program_ended(const char *name)
{
	if (!strcmp(name, "play"))
		engine_log_copy();
}

// Guest stdout and stderr, in lines per descriptor, to the log (redacted).
static Mutex console_lock;
static char console_line[3][1024];
static size_t console_len[3];

static void console_flush_locked(int fd)
{
	console_line[fd][console_len[fd]] = 0;
	runlist_line(console_line[fd]);
	// After the handoff the engine's lines reach the log only with the game
	// log on (ADR 0019); always through the redaction filter.
	if (session_keep_console_line())
		log_printf("[%d] %s\n", fd, console_line[fd]);
	console_len[fd] = 0;
}

void host_console_write(int fd, const void *buf, size_t len)
{
	const char *p = buf;

	if (fd != 1 && fd != 2)
		return;
	mutexLock(&console_lock);
	for (size_t i = 0; i < len; i++) {
		if (p[i] == '\n') {
			console_flush_locked(fd);
			continue;
		}
		console_line[fd][console_len[fd]++] = p[i];
		if (console_len[fd] == sizeof(console_line[fd]) - 1)
			console_flush_locked(fd);
	}
	mutexUnlock(&console_lock);
}

static void console_flush_all(void)
{
	mutexLock(&console_lock);
	for (int fd = 1; fd <= 2; fd++)
		if (console_len[fd])
			console_flush_locked(fd);
	mutexUnlock(&console_lock);
}


// ---------- the Switch 2's guest memory (Chromium NX host_nx.c, as it is but for the numbers marked) ----------

/* ---------- memory ---------- */

#define PG_MAPPED 0x80
#define PG_DATA 0x40   /* was made writable: no longer "code" for the kernel */
/* The protection the kernel has for the page, which it wants uniform over
 * the range of a call; a page just mapped has one of its own. */
#define PG_PERM 0x07
enum { P_FRESH, P_NONE, P_R, P_RW, P_RX };

static uint8_t *arena;
/* What is known of each arena page, in leaves made as the arena fills: it is
 * tens of gigabytes of addresses, nearly all of them never used. */
#define LEAF_PAGES 1024
struct leaf {
	uint32_t src[LEAF_PAGES];      /* pool page behind each arena page */
	uint8_t flags[LEAF_PAGES];
};
static struct leaf **leaves;

static uint8_t flags_at(size_t p)
{
	struct leaf *l = leaves[p / LEAF_PAGES];

	return l ? l->flags[p % LEAF_PAGES] : 0;
}

static uint32_t src_at(size_t p)
{
	struct leaf *l = leaves[p / LEAF_PAGES];

	return l ? l->src[p % LEAF_PAGES] : 0;
}

static void set_flags(size_t p, size_t n, uint8_t flags)
{
	for (; n; p++, n--)
		if (leaves[p / LEAF_PAGES])
			leaves[p / LEAF_PAGES]->flags[p % LEAF_PAGES] = flags;
}

static int set_page(size_t p, uint32_t src, uint8_t flags)
{
	struct leaf **l = &leaves[p / LEAF_PAGES];

	if (!*l && !(*l = calloc(1, sizeof(**l))))
		return -1;
	(*l)->src[p % LEAF_PAGES] = src;
	(*l)->flags[p % LEAF_PAGES] = flags;
	return 0;
}
static uint8_t *pool, *pool_used;
static size_t pool_pages, pool_hint, pool_free;
static Handle self;

#ifdef __SWITCH2__
/*
 * The code mapping syscalls. On the Switch 2, homebrew runs in a game's
 * process, whose policy has none of them (kaiHEN's JIT.md); kaiHEN's RO, as
 * it is, maps code for it: read and execute, from pages of its heap, at an
 * address it chooses (its JIT commands, which libounce's Jit API uses). The
 * session is the one hbloader hands every NRO, as its "ldr:ro" service
 * override. The rest of the guest's memory is made otherwise: see "the
 * Switch 2's guest memory" below.
 */
enum { RO_MAP_JIT_CODE = 65010, RO_UNMAP_JIT_CODE = 65011 };
static Service ro;
static u32 ro_jit_max = RO_JIT_LEGACY;   /* RO's records this program may hold (rolimit.h) */

/*
 * How many JIT mappings RO records for us (C2): 512 up to kaiHEN 20261201,
 * 3584 of a shared 4096 from 20261201.1 (rolimit.h, ADR 0027). Learned from
 * HEN's protocol version, as the Phase 1 probe read it on the console; any
 * failure keeps 512, so an older kaiHEN works as before. Reported, and the
 * size of the table below; RO itself still refuses first.
 */
static void ro_learn_limit(void)
{
	Service hen;
	HenStatus st;
	Result rc;
	int known = 0;

	memset(&st, 0, sizeof(st));
	stage_begin("kaihen-status");
	rc = kaihenOpenHomebrewSession(&ro, &hen);
	if (R_SUCCEEDED(rc)) {
		rc = henGetStatus(&hen, &st);
		serviceClose(&hen);
		known = R_SUCCEEDED(rc);
	}
	stage_end("kaihen-status", rc);
	ro_jit_max = ro_jit_limit(known, st.protocol_version);
	if (known)
		host_log("gx: kaiHEN: HEN protocol %u (built against %u); RO records up to %u JIT mappings for us\n",
			 st.protocol_version, HEN_PROTOCOL_VERSION, ro_jit_max);
	else
		host_log("gx: kaiHEN: no HEN status (%#x); assuming RO's %u JIT mappings of older releases\n", rc,
			 ro_jit_max);
}

static int ro_open(void)
{
	Handle session = smGetServiceOverride(smEncodeName("ldr:ro"));

	if (session == INVALID_HANDLE) {
		host_log("gx: no ldr:ro session from the Homebrew loader: start Toontown-Rewritten-NX from hbmenu\n");
		return -1;
	}
	serviceCreate(&ro, session);
	ro.own_handle = 0;   /* hbloader's: never closed here */
	ro_learn_limit();
	return 0;
}

static Result ro_call3(u32 cmd, u64 a, u64 b, u64 c)
{
	const struct {
		u64 pid_placeholder, a, b, c;
	} in = { 0, a, b, c };

	return serviceDispatchIn(&ro, cmd, in, .in_send_pid = true);
}

#else
/*
 * The code mapping syscalls, on the Switch 1. Atmosphere's Homebrew loader
 * gives an NRO every syscall, so the process maps its own code memory: an
 * alias of heap pages, anywhere but the heap and alias regions
 * (svcMapProcessCodeMemory on its own handle), whose protection it then
 * sets (Chromium NX host_nx.c without __SWITCH2__, which runs the browser on
 * the Switch 1). No RO, so no table of RO's to count against (C2 is the
 * Switch 2's); the kernel's records still are (C6).
 */
static u32 ro_jit_max = 0;   /* no RO: reported as such */

static int ro_open(void) { return 0; }

/* What the memory calls were, by size: the Switch 1's first two console runs
 * ran out of the kernel's records with 1.3 GB free, about 3,500 mappings
 * averaging 170 KB where gx commits data by the megabyte, and the log could
 * not say which calls made them (docs/hardware/switch1-20261208-handheld.md).
 * Reported every 10 s (nx1_report()). Sizes: under 64 KB, under 1 MB, more. */
enum { NX1_MAP, NX1_UNMAP, NX1_PERM, NX1_DATA_RW, NX1_REMAP, NX1_KINDS };
static unsigned long nx1_calls[NX1_KINDS][3], nx1_said[NX1_KINDS][3];

static void nx1_count(int kind, u64 len)
{
	nx1_calls[kind][len < (64UL << 10) ? 0 : len < (1UL << 20) ? 1 : 2]++;
}

static Result code_map(u64 dst, u64 src, u64 len)
{
	nx1_count(NX1_MAP, len);
	return svcMapProcessCodeMemory(self, dst, src, len);
}

static Result code_unmap(u64 dst, u64 src, u64 len)
{
	nx1_count(NX1_UNMAP, len);
	return svcUnmapProcessCodeMemory(self, dst, src, len);
}

static Result code_permission(u64 addr, u64 len, u32 perm)
{
	nx1_count(NX1_PERM, len);
	return svcSetProcessMemoryPermission(self, addr, len, perm);
}
#endif

/*
 * Where the arena goes. The address space of the process is 512 GB with a
 * Homebrew Loader that asks for 39 bits (64 GB otherwise), but the kernel puts
 * the regions it keeps for the heap, the stacks and its aliases anywhere in
 * it, and things are mapped here and there: no single free run is sure to be
 * large enough for a program like Chromium. So the arena is a window of the
 * address space, the one with the most free addresses in it, and what is not
 * free in the window is reported to the core as holes.
 */
#define MAX_SPANS 64
#define SPAN_MARGIN (16UL << 20)   /* left free around what others mapped */
#define SPAN_MIN (256UL << 20)

static struct span {
	u64 start, end;
} spans[MAX_SPANS];                /* the free runs of the window, in order */
static int span_count;
static u64 window_start, window_end;

/* The holes are what lies between the free runs of the window. */
int host_reserved_hole(int index, void **addr, size_t *len)
{
	if (index + 1 >= span_count)
		return 0;
	*addr = (void *)spans[index].end;
	*len = spans[index + 1].start - spans[index].end;
	return 1;
}

static size_t page_of(void *addr) { return ((uint8_t *)addr - arena) / GX_PAGE; }

/* Finds free pool pages, n at most and in one piece. Large pieces come from
 * the top of the pool, at places that are multiples of their usual size, and
 * small ones from the bottom: memory that is given back in pieces of every
 * size otherwise leaves the pool, and with it the heap it is made of, cut
 * into thousands of runs the kernel keeps a record of each. */
#define POOL_LARGE 64   /* pages: the unit data is committed by (gmem.c) */

static size_t pool_take(size_t n, size_t *first)
{
	if (n >= POOL_LARGE && n <= pool_pages) {
		/* All of it in one run, the highest there is; in pieces as for
		 * small ones if the pool has no such run left. */
		for (size_t p = (pool_pages - n) & ~(size_t)(POOL_LARGE - 1);; p -= POOL_LARGE) {
			if (!pool_used[p] && !pool_used[p + n - 1] && !memchr(&pool_used[p], 1, n)) {
				memset(&pool_used[p], 1, n);
				pool_free -= n;
				*first = p;
				return n;
			}
			if (p < POOL_LARGE)
				break;
		}
	}
	/* A small piece: the lowest run that holds all of it. Taking whatever
	 * came first, a page here and three there, made one mapping of every
	 * crumb: a browser had 1300 of them after a while, two records each. */
	while (pool_hint < pool_pages && pool_used[pool_hint])
		pool_hint++;
	for (size_t p = pool_hint; p + n <= pool_pages;) {
		const uint8_t *used = memchr(&pool_used[p], 1, n);

		if (!used) {
			memset(&pool_used[p], 1, n);
			pool_free -= n;
			*first = p;
			return n;
		}
		/* On to the next free page after what is in the way. */
		p = used - pool_used + 1;
		while (p < pool_pages && pool_used[p])
			p++;
	}
	/* No such run: in pieces, lowest first. */
	for (size_t p = pool_hint; p < pool_pages; p++) {
		size_t run = 0;

		if (pool_used[p])
			continue;
		while (run < n && p + run < pool_pages && !pool_used[p + run])
			run++;
		memset(&pool_used[p], 1, run);
		pool_free -= run;
		*first = p;
		return run;
	}
	return 0;
}

static void pool_give(size_t first, size_t n)
{
	memset(&pool_used[first], 0, n);
	pool_free += n;
	if (first < pool_hint)
		pool_hint = first;
}

/* The pages from p on that share flags and are backed by consecutive pool
 * pages, n at most: what one call to the kernel can cover. */
static size_t run_of(size_t p, size_t n)
{
	size_t run = 1;

	while (run < n && flags_at(p + run) == flags_at(p) &&
	       src_at(p + run) == src_at(p) + run)
		run++;
	return run;
}

/* The kernel's records of this process, as last counted (report_kernel_use()).
 * Past about ten thousand, the kernel stops serving the process: it cannot
 * even be told so, the calls to the SD card being the first to fail. Refusing
 * memory before that at least ends in a message. */
static volatile unsigned long kernel_blocks;
#define KERNEL_BLOCKS_MAX 8000   /* all blocks, gaps counted (Phase 1, ADR 0010); Chromium NX: 8,500 mapped */

#ifdef __SWITCH2__
/* ---------- the Switch 2's guest memory ----------
 *
 * With kaiHEN as it is, without the code mapping syscalls (see above), from
 * what a game's process may do:
 * - Data (the guest's anonymous memory: nearly all of it) is in the alias
 *   region, 128 GB: svcMapPhysicalMemory puts fresh memory at an address of
 *   ours, read and write, and svcSetMemoryPermission makes it read-only or
 *   inaccessible. The memory is what the process has not claimed: the heap
 *   is made small for it (__libnx_initheap()).
 * - Images (the files mapped with their code: programs and libraries, whose
 *   code and data must be next to each other) are in part of the stack
 *   region, 2 GB, its rest left to the threads' stacks, out of a pool of the
 *   heap: their data by svcMapMemory (read and write; that memory takes no
 *   other protection, and is left writable when made read-only), their code
 *   by RO's MapJitCode (read and execute). Data becomes code by being
 *   unmapped and mapped as code from the same pages of the pool, which keep
 *   what was written.
 * Code anywhere else, and memory that is writable and executable by turns,
 * cannot be: V8 runs without its compilers (--jitless, JS_FLAGS).
 */
#define IMAGE_WINDOW (1280UL << 20)   /* of the stack region, at most */
#define STACKS_LEFT (640UL << 20)     /* of it, for the threads' stacks */
#define IMAGE_POOL (512UL << 20)      /* of the heap H, behind the images (ADR 0010; Chromium NX: 1 GB) */
#define PHYSICAL_LOW (768UL << 20)    /* memory left that is short */

static u64 alias_lo, alias_hi, image_lo, image_hi;
static int physical_dirty;   /* fresh memory came with something in it */

static int in_alias(u64 addr, u64 len)
{
	return addr >= alias_lo && addr < alias_hi && len <= alias_hi - addr;
}

static u64 arena_addr(size_t p) { return (u64)(arena + p * GX_PAGE); }
static u64 pool_addr(size_t src) { return (u64)(pool + (u64)src * GX_PAGE); }

static u32 kernel_perm(int prot)
{
	return (prot & GX_PROT_WRITE) ? Perm_Rw : (prot & GX_PROT_READ) ? Perm_R : Perm_None;
}

/* What RO mapped as code for us: it unmaps a mapping only whole. At most
 * ro_jit_max (RO's own limit for us: 512, or 3584 from kaiHEN 20261201.1). */
#define MAX_JIT ((int)RO_JIT_TABLE)   /* at least RO's limit, so that what refuses first is RO or the kernel (STATUS question 15) */
static struct {
	size_t p, n, src;
} jit[MAX_JIT];
static int jit_count, jit_peak;

static Result jit_map(size_t p, size_t n, size_t src)
{
	Result rc;

	if (jit_count >= MAX_JIT)
		return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
	rc = ro_call3(RO_MAP_JIT_CODE, arena_addr(p), pool_addr(src), n * GX_PAGE);
	if (R_SUCCEEDED(rc)) {
		jit[jit_count].p = p;
		jit[jit_count].n = n;
		jit[jit_count].src = src;
		if (++jit_count > jit_peak)
			jit_peak = jit_count;
		armICacheInvalidate((void *)arena_addr(p), n * GX_PAGE);
	}
	return rc;
}

/* Unmaps the code of [p, p + n): the mappings that touch it, and what of them
 * is outside is mapped again. */
static Result jit_unmap(size_t p, size_t n)
{
	for (int i = 0; i < jit_count;) {
		size_t ep = jit[i].p, en = jit[i].n, es = jit[i].src;
		Result rc;

		if (ep + en <= p || p + n <= ep) {
			i++;
			continue;
		}
		rc = ro_call3(RO_UNMAP_JIT_CODE, arena_addr(ep), pool_addr(es), en * GX_PAGE);
		if (R_FAILED(rc))
			return rc;
		jit[i] = jit[--jit_count];
		if (ep < p && R_FAILED(rc = jit_map(ep, p - ep, es)))
			return rc;
		if (ep + en > p + n && R_FAILED(rc = jit_map(p + n, ep + en - (p + n), es + (p + n - ep))))
			return rc;
	}
	return 0;
}

/* ... the images: in the stack region, from the pool. */
static int image_unmap(size_t p, size_t n)
{
	while (n) {
		size_t run;
		Result rc;

		if (!(flags_at(p) & PG_MAPPED)) {
			p++;
			n--;
			continue;
		}
		run = run_of(p, n);
		rc = (flags_at(p) & PG_DATA) ? svcUnmapMemory((void *)arena_addr(p), (void *)pool_addr(src_at(p)),
							      run * GX_PAGE)
					     : jit_unmap(p, run);
		if (R_FAILED(rc)) {
			host_log("gx: unmap of %p failed (%#x)\n", (void *)arena_addr(p), rc);
			return -1;
		}
		pool_give(src_at(p), run);
		set_flags(p, run, 0);
		p += run;
		n -= run;
	}
	return 0;
}

static int image_protect(size_t p, size_t n, int prot)
{
	int exec = prot & GX_PROT_EXEC;

	if (exec && (prot & GX_PROT_WRITE))
		return -1;
	while (n) {
		size_t run;
		u64 addr = arena_addr(p), len;
		Result rc = 0;

		if (!(flags_at(p) & PG_MAPPED))
			return -1;
		run = run_of(p, n);
		len = run * GX_PAGE;
		if (exec && (flags_at(p) & PG_DATA)) {
			/* Data to code: what was written goes to memory first. */
			armDCacheFlush((void *)addr, len);
			rc = svcUnmapMemory((void *)addr, (void *)pool_addr(src_at(p)), len);
			if (R_SUCCEEDED(rc))
				rc = jit_map(p, run, src_at(p));
			if (R_SUCCEEDED(rc))
				set_flags(p, run, PG_MAPPED | P_RX);
		} else if (!exec && !(flags_at(p) & PG_DATA)) {
			/* Code to data. */
			rc = jit_unmap(p, run);
			if (R_SUCCEEDED(rc))
				rc = svcMapMemory((void *)addr, (void *)pool_addr(src_at(p)), len);
			if (R_SUCCEEDED(rc))
				set_flags(p, run, PG_MAPPED | PG_DATA | P_RW);
		}
		/* Otherwise as it is: data read and write, code read and execute. */
		if (R_FAILED(rc)) {
			host_log("gx: protection %d of %p+%#lx failed (%#x)\n", prot, (void *)addr,
				 (unsigned long)len, rc);
			return -1;
		}
		p += run;
		n -= run;
	}
	return 0;
}

static int image_commit(void *addr, size_t len, int prot)
{
	size_t first = page_of(addr), n = len / GX_PAGE, done = 0;
	int exec = prot & GX_PROT_EXEC;

	if (n > pool_free) {
		ran_out = 1;
		host_log("gx: out of memory for programs and libraries (%lu KB asked, %lu KB left)\n",
			 (unsigned long)(len >> 10), (unsigned long)(pool_free * 4));
		return -1;
	}
	if (exec && (prot & GX_PROT_WRITE))
		return -1;
	while (done < n) {
		size_t src = 0, run = pool_take(n - done, &src);
		Result rc;

		if (!run)
			break;
		/* The pool is ordinary memory until it is mapped: zero it here. */
		memset(pool + src * GX_PAGE, 0, run * GX_PAGE);
		if (exec) {
			armDCacheFlush(pool + src * GX_PAGE, run * GX_PAGE);
			rc = jit_map(first + done, run, src);
		} else {
			rc = svcMapMemory((uint8_t *)addr + done * GX_PAGE, pool + src * GX_PAGE, run * GX_PAGE);
		}
		if (R_FAILED(rc)) {
			host_log("gx: map of %p failed (%#x): %lu KB as %s\n", (uint8_t *)addr + done * GX_PAGE, rc,
				 (unsigned long)(run * 4), exec ? "code" : "data");
			pool_give(src, run);
			break;
		}
		for (size_t i = 0; i < run; i++)
			set_page(first + done + i, src + i, PG_MAPPED | (exec ? P_RX : PG_DATA | P_RW));
		kernel_blocks += 2;
		done += run;
	}
	if (done < n) {
		image_unmap(first, done);
		return -1;
	}
	return 0;
}

/* ... the data: in the alias region, fresh memory. */
static int data_commit(void *addr, size_t len, int prot)
{
	Result rc;

	if (prot & GX_PROT_EXEC) {
		static int said;

		if (!said++)
			host_log("gx: code asked for among data at %p: there is none outside the images here\n", addr);
		return -1;
	}
	rc = svcMapPhysicalMemory(addr, len);
	if (R_FAILED(rc)) {
		u64 total = 0, used = 0;

		svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
		svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
		ran_out = 1;
		host_log("gx: out of guest memory (%#x): %lu KB asked, %lu MB left\n", rc,
			 (unsigned long)(len >> 10), (unsigned long)((total - used) >> 20));
		return -1;
	}
	/* Fresh memory is cleared by the kernel; if ever not, here. */
	if (physical_dirty || *(volatile u64 *)addr || ((volatile u64 *)((uint8_t *)addr + len))[-1]) {
		if (!physical_dirty++)
			host_log("gx: fresh memory is not cleared: cleared here\n");
		memset(addr, 0, len);
	}
	if (kernel_perm(prot) != Perm_Rw &&
	    R_FAILED(rc = svcSetMemoryPermission(addr, len, kernel_perm(prot)))) {
		host_log("gx: protection %d of %p+%#lx failed (%#x)\n", prot, addr, (unsigned long)len, rc);
		svcUnmapPhysicalMemory(addr, len);
		return -1;
	}
	kernel_blocks += 1;
	return 0;
}

void host_arena_window(int kind, uint64_t *start, uint64_t *end)
{
	*start = kind == GX_ARENA_IMAGES ? image_lo : alias_lo;
	*end = kind == GX_ARENA_IMAGES ? image_hi : alias_hi;
}

/* The largest free run of [start, start + size), 2 MB aligned, less margin at
 * each end; its length, 0 if none. */
static u64 largest_free(u64 start, u64 size, u64 margin, u64 *out)
{
	u64 addr = start, end = start + size, best = 0;

	while (addr < end) {
		MemoryInfo info;
		u32 page_info;

		if (R_FAILED(svcQueryMemory(&info, &page_info, addr)) || !info.size)
			break;
		if (info.type == MemType_Unmapped) {
			u64 lo = ((info.addr < start ? start : info.addr) + margin + 0x1fffff) & ~0x1fffffUL;
			u64 hi_end = info.addr + info.size < end ? info.addr + info.size : end;
			u64 hi = hi_end > margin ? (hi_end - margin) & ~0x1fffffUL : 0;

			if (hi > lo && hi - lo > best) {
				best = hi - lo;
				*out = lo;
			}
		}
		addr = info.addr + info.size;
	}
	return best;
}

/* The window of the images in the stack region, taken before any thread is
 * made (main()): libnx puts each thread's stack anywhere in that region, and
 * after dozens of them no run of a gigabyte was left (seen). libnx keeps
 * clear of it after. */
static u64 images_run;   /* the largest free run there was, for the log */

static void images_reserve(void)
{
	u64 stack = 0, stack_size = 0, size;

	if (image_hi)
		return;
	svcGetInfo(&stack, InfoType_StackRegionAddress, CUR_PROCESS_HANDLE, 0);
	svcGetInfo(&stack_size, InfoType_StackRegionSize, CUR_PROCESS_HANDLE, 0);
	images_run = largest_free(stack, stack_size, 0, &image_lo);
	size = images_run > STACKS_LEFT ? (images_run - STACKS_LEFT) & ~0x1fffffUL : 0;
	if (size > IMAGE_WINDOW)
		size = IMAGE_WINDOW;
	if (size < (256UL << 20))
		return;
	image_hi = image_lo + size;
	virtmemLock();
	virtmemAddReservation((void *)image_lo, size);
	virtmemUnlock();
}

void *host_reserve(size_t *len)
{
	u64 alias = 0, alias_size = 0, run, size;

	if (ro_open())
		return NULL;
	svcGetInfo(&alias, InfoType_AliasRegionAddress, CUR_PROCESS_HANDLE, 0);
	svcGetInfo(&alias_size, InfoType_AliasRegionSize, CUR_PROCESS_HANDLE, 0);
	images_reserve();
	run = largest_free(alias, alias_size, SPAN_MARGIN, &alias_lo);
	alias_hi = alias_lo + run;
	if (!image_hi || run < (4UL << 30)) {
		host_log("gx: no room for the guest: %lu MB of the stack region free in one run (%lu MB "
			 "kept for the threads' stacks), %lu MB of the alias region\n",
			 (unsigned long)(images_run >> 20), (unsigned long)(STACKS_LEFT >> 20),
			 (unsigned long)(run >> 20));
		return NULL;
	}
	/* The window: both, and what is between them is a hole. */
	span_count = 2;
	spans[image_lo < alias_lo ? 0 : 1] = (struct span){ image_lo, image_hi };
	spans[image_lo < alias_lo ? 1 : 0] = (struct span){ alias_lo, alias_hi };
	window_start = spans[0].start;
	window_end = spans[1].end;
	// Where this launch put them (they move with every launch): the first
	// thing to read when the arena does not fit.
	host_log("gx: layout: programs and libraries at %lu GB, data at %lu-%lu GB, window %lu GB "
		 "(arena %lu GB)\n", (unsigned long)(image_lo >> 30), (unsigned long)(alias_lo >> 30),
		 (unsigned long)(alias_hi >> 30), (unsigned long)((window_end - window_start) >> 30),
		 (unsigned long)(*len >> 30));
	if (window_end - window_start > *len) {
		host_log("gx: the stack and alias regions are %lu GB apart, more than the arena's %lu GB\n",
			 (unsigned long)((window_end - window_start) >> 30), (unsigned long)(*len >> 30));
		return NULL;
	}
	virtmemLock();
	virtmemAddReservation((void *)alias_lo, alias_hi - alias_lo);
	virtmemUnlock();
	arena = (uint8_t *)window_start;
	*len = window_end - window_start;
	leaves = calloc(*len / GX_PAGE / LEAF_PAGES + 1, sizeof(*leaves));

	/* The pool behind the images. */
	for (size = IMAGE_POOL; size >= (256UL << 20) && !pool; size -= 64UL << 20)
		pool = memalign(GX_PAGE, size);
	if (pool)
		size += 64UL << 20;   /* the loop went one step past it */
	if (!leaves || !pool) {
		host_log("gx: not enough memory for programs and libraries\n");
		return NULL;
	}
	pool_pages = pool_free = size / GX_PAGE;
	pool_used = calloc(pool_pages, 1);
	if (!pool_used)
		return NULL;
	self = envGetOwnProcessHandle();
	{
		extern char *fake_heap_start, *fake_heap_end;
		u64 total = 0, used = 0;

		svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
		svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
		host_log("gx: data at %#lx, %lu GB of addresses, %lu MB of memory; programs and libraries "
			 "at %#lx, %lu MB of addresses, %lu MB of memory; heap %lu MB\n",
			 (unsigned long)alias_lo, (unsigned long)((alias_hi - alias_lo) >> 30),
			 (unsigned long)((total - used) >> 20), (unsigned long)image_lo,
			 (unsigned long)((image_hi - image_lo) >> 20), (unsigned long)(size >> 20),
			 (unsigned long)((fake_heap_end - fake_heap_start) >> 20));
	}
	return arena;
}

/* Chromium NX's host_commit(); this project's host_commit() counts first. */
static int commit_upstream(void *addr, size_t len, int prot)
{
	int ret;

	if (kernel_blocks > KERNEL_BLOCKS_MAX) {
		static int said;

		if (!said++)
			host_log("gx: the kernel is short of memory records (%lu): no more memory "
				 "for the guest\n", kernel_blocks);
		return -1;
	}
	mutexLock(&mem_lock);
	ret = in_alias((u64)addr, len) ? data_commit(addr, len, prot) : image_commit(addr, len, prot);
	mutexUnlock(&mem_lock);
	return ret;
}

int host_protect(void *addr, size_t len, int prot)
{
	int ret = 0;

	mutexLock(&mem_lock);
	if (in_alias((u64)addr, len)) {
		Result rc = (prot & GX_PROT_EXEC) ? MAKERESULT(Module_Libnx, LibnxError_BadInput)
						  : svcSetMemoryPermission(addr, len, kernel_perm(prot));

		if (R_FAILED(rc)) {
			host_log("gx: protection %d of %p+%#lx failed (%#x)\n", prot, addr, (unsigned long)len, rc);
			ret = -1;
		}
	} else {
		ret = image_protect(page_of(addr), len / GX_PAGE, prot);
	}
	mutexUnlock(&mem_lock);
	return ret;
}

/* Short: little memory left that the process has not claimed, or a pool of
 * images nearly full. */
int host_memory_low(void)
{
	u64 total = 0, used = 0;

	svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
	svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
	return total - used < PHYSICAL_LOW || pool_free < pool_pages / 8;
}

int host_decommit(void *addr, size_t len)
{
	int ret = 0;

	mutexLock(&mem_lock);
	if (in_alias((u64)addr, len)) {
		Result rc = svcUnmapPhysicalMemory(addr, len);

		if (R_FAILED(rc)) {
			host_log("gx: unmap of %p failed (%#x)\n", addr, rc);
			ret = -1;
		}
	} else {
		ret = image_unmap(page_of(addr), len / GX_PAGE);
	}
	mutexUnlock(&mem_lock);
	return ret;
}
#else
/* ---------- the Switch 1's guest memory ----------
 *
 * Chromium NX's own for the Switch 1 (host_nx.c without __SWITCH2__), which
 * runs its browser there: every page of the guest, data and code, is code
 * memory (svcMapProcessCodeMemory) from one pool of the heap, mapped into
 * the window of the address space with the most free addresses. The
 * kernel's rules for it:
 *   - never writable and executable at once (C1 holds here too);
 *   - a page stays "code" (None, R or RX at will) until it is made writable,
 *     which makes it "data" (None, R or RW at will) for good;
 *   - a data page becomes code again only by being unmapped and mapped
 *     again, which keeps its contents.
 * Atmosphere would deliver faults to the process, but this host installs no
 * handler for them and asks for none: memory writable and executable by
 * turns is refused (gx_refuse_wx, main()), as on the Switch 2, so the guest
 * runs the same code on both consoles. And no svcMapPhysicalMemory: it needs
 * a system resource the Homebrew loader's process may not have.
 */
static int jit_count, jit_peak;   /* RO's table: none here (bridge_info(), budgets) */

/* What the host keeps of the heap (its own memory, LKL's, Mesa's and the
 * GPU's, the login screen's): the rest is the pool. Chromium NX keeps 512 MB
 * for a browser's host side; this host's is smaller but Mesa's is the same. */
#define HEAP_KEPT (640UL << 20)
#define HEAP_KEPT_SMALL (96UL << 20)
#define POOL_WORTH_IT (192UL << 20)
/* newlib's malloc refuses 2 GB or more at once (Chromium NX host_reserve()). */
#define POOL_MAX ((2048UL - 16) << 20)

/* Lists the free runs of the address space where code memory may go. */
static void find_spans(void)
{
	enum { ALIAS, HEAP, STACK, ASLR, REGIONS };
	static const InfoType types[REGIONS][2] = {
		{ InfoType_AliasRegionAddress, InfoType_AliasRegionSize },
		{ InfoType_HeapRegionAddress, InfoType_HeapRegionSize },
		{ InfoType_StackRegionAddress, InfoType_StackRegionSize },
		{ InfoType_AslrRegionAddress, InfoType_AslrRegionSize },
	};
	u64 start[REGIONS] = { 0 }, len[REGIONS] = { 0 };
	u64 addr, end;

	for (int i = 0; i < REGIONS; i++) {
		svcGetInfo(&start[i], types[i][0], CUR_PROCESS_HANDLE, 0);
		svcGetInfo(&len[i], types[i][1], CUR_PROCESS_HANDLE, 0);
	}
	addr = start[ASLR];
	end = start[ASLR] + len[ASLR];
	while (addr < end) {
		MemoryInfo info;
		u32 page_info;
		u64 from, to;

		if (R_FAILED(svcQueryMemory(&info, &page_info, addr)) || !info.size)
			break;
		from = addr;
		to = info.addr + info.size < end ? info.addr + info.size : end;
		addr = info.addr + info.size;
		if (info.type != MemType_Unmapped)
			continue;
		/* The free block, cut at each region it runs into. */
		while (from < to) {
			u64 stop = to, next = to, lo, hi;

			for (int i = 0; i < ASLR; i++) {
				if (from >= start[i] && from < start[i] + len[i]) {
					stop = from;              /* inside one: skip it */
					next = start[i] + len[i];
				} else if (start[i] > from && start[i] < stop) {
					stop = start[i];
					next = start[i] + len[i];
				}
			}
			lo = (from + SPAN_MARGIN + 0x1fffff) & ~0x1fffffUL;
			hi = stop > SPAN_MARGIN ? (stop - SPAN_MARGIN) & ~0x1fffffUL : 0;
			if (hi > lo && hi - lo >= SPAN_MIN && span_count < MAX_SPANS) {
				spans[span_count].start = lo;
				spans[span_count].end = hi;
				span_count++;
			}
			from = next > from ? next : to;
		}
	}
}

/* Keeps the window of at most len bytes with the most free addresses. */
static void choose_window(u64 len)
{
	u64 best = 0, best_start = 0, total = 0;
	int kept = 0;

	for (int i = 0; i < span_count; i++) {
		u64 free_bytes = 0;

		for (int k = i; k < span_count && spans[k].start < spans[i].start + len; k++)
			free_bytes += (spans[k].end < spans[i].start + len ? spans[k].end : spans[i].start + len) -
				      spans[k].start;
		if (free_bytes > best) {
			best = free_bytes;
			best_start = spans[i].start;
		}
	}
	window_start = best_start;
	window_end = best_start;
	for (int i = 0; i < span_count; i++) {
		if (spans[i].start < best_start || spans[i].start >= best_start + len)
			continue;
		spans[kept] = spans[i];
		if (spans[kept].end > best_start + len)
			spans[kept].end = best_start + len;
		window_end = spans[kept].end;
		total += spans[kept].end - spans[kept].start;
		kept++;
	}
	span_count = kept;
	host_log("gx: layout: %lu GB of addresses free in %d runs, between %#lx and %#lx\n",
		 (unsigned long)(total >> 30), span_count, (unsigned long)window_start, (unsigned long)window_end);
}

/* Data and images anywhere in the window. */
void host_arena_window(int kind, uint64_t *start, uint64_t *end)
{
	(void)kind;
	*start = window_start;
	*end = window_end;
}

void *host_reserve(size_t *len)
{
	extern char *fake_heap_start, *fake_heap_end;
	size_t size = 0, kept = HEAP_KEPT;

	if (ro_open())
		return NULL;
	find_spans();
	choose_window(*len);
	if (!span_count)
		return NULL;
	/* So that libnx maps nothing of its own where the guest will be (the
	 * staged JIT's regions included: jitCreate asks virtmem). */
	virtmemLock();
	for (int i = 0; i < span_count; i++)
		virtmemAddReservation((void *)spans[i].start, spans[i].end - spans[i].start);
	virtmemUnlock();
	arena = (uint8_t *)window_start;
	*len = window_end - window_start;
	leaves = calloc(*len / GX_PAGE / LEAF_PAGES + 1, sizeof(*leaves));

	/* The pool is all the heap but what the host keeps, by count: what the
	 * heap has not handed out yet, less what is kept (Chromium NX: newlib's
	 * malloc says yes to sizes it does not have, and no to 2 GB). */
	{
		struct mallinfo mi = mallinfo();
		size_t heap = fake_heap_end - fake_heap_start;
		size_t free_now = heap > mi.uordblks ? heap - mi.uordblks : 0;

		if (free_now < kept + POOL_WORTH_IT)
			kept = HEAP_KEPT_SMALL;
		size = free_now > kept ? (free_now - kept) & ~((16UL << 20) - 1) : 0;
		if (size > POOL_MAX)
			size = POOL_MAX;
		for (; size >= (32UL << 20) && !pool; size -= 16UL << 20)
			pool = memalign(GX_PAGE, size);
		if (pool)
			size += 16UL << 20;   /* the loop went one step past it */
	}
	if (!leaves || !pool) {
		host_log("gx: not enough memory for the guest (heap %lu MB, %lu MB of it in use)\n",
			 (unsigned long)((fake_heap_end - fake_heap_start) >> 20),
			 (unsigned long)(mallinfo().uordblks >> 20));
		return NULL;
	}
	pool_pages = pool_free = size / GX_PAGE;
	pool_used = calloc(pool_pages, 1);
	if (!pool_used)
		return NULL;
	self = envGetOwnProcessHandle();
	host_log("gx: %lu MB for the guest from the heap (%lu MB, %lu MB of it in use), %lu GB of addresses\n",
		 (unsigned long)(size >> 20), (unsigned long)((fake_heap_end - fake_heap_start) >> 20),
		 (unsigned long)(mallinfo().uordblks >> 20), (unsigned long)(*len >> 30));
	return arena;
}

static int unmap_pages(size_t p, size_t n)
{
	while (n) {
		size_t run;
		Result rc;

		if (!(flags_at(p) & PG_MAPPED)) {
			p++;
			n--;
			continue;
		}
		run = run_of(p, n);
		rc = code_unmap((u64)(arena + p * GX_PAGE), (u64)(pool + (u64)src_at(p) * GX_PAGE), run * GX_PAGE);
		if (R_FAILED(rc)) {
			host_log("gx: unmap of %p failed (%#x)\n", arena + p * GX_PAGE, rc);
			return -1;
		}
		pool_give(src_at(p), run);
		set_flags(p, run, 0);
		p += run;
		n -= run;
	}
	return 0;
}

static int set_protection(size_t p, size_t n, int prot)
{
	int write = prot & GX_PROT_WRITE, exec = prot & GX_PROT_EXEC;
	u32 perm = write ? Perm_Rw : exec ? Perm_Rx : (prot & GX_PROT_READ) ? Perm_R : Perm_None;
	uint8_t code = write ? P_RW : exec ? P_RX : (prot & GX_PROT_READ) ? P_R : P_NONE;

	if (write && exec)
		return -1;   /* C1 */
	while (n) {
		size_t run = run_of(p, n);
		u64 addr = (u64)(arena + p * GX_PAGE), len = run * GX_PAGE;
		u64 src = (u64)(pool + (u64)src_at(p) * GX_PAGE);
		Result rc;

		if (!(flags_at(p) & PG_MAPPED))
			return -1;
		if ((flags_at(p) & PG_PERM) == code) {
			rc = 0;
		} else if (!(flags_at(p) & PG_DATA)) {
			rc = code_permission(addr, len, perm);
			if (R_SUCCEEDED(rc)) {
				set_flags(p, run, PG_MAPPED | (write ? PG_DATA : 0) | code);
				if (exec)
					armICacheInvalidate((void *)addr, len);
			}
		} else if (!exec) {
			/* Data stays read and write, whatever the guest asks: as
			 * the Switch 2 keeps its images' data (image_protect()).
			 * Every change of part of a code-memory mapping cuts it in
			 * records the kernel never merges again (gmem.c, DATA_UNIT),
			 * even when the protection comes back, and allocators make
			 * memory inaccessible and accessible again all the time:
			 * the game ran out of the kernel's records loading the
			 * playground (8,000, with 1.3 GB of memory free;
			 * docs/hardware/switch1-20261208-handheld.md, ADR 0033).
			 * Nothing is lost: a fault ends the process without a word
			 * (C1) and signals are not delivered (C9), so a read-only
			 * page caught nothing; Box64 write-protects nothing (ADR
			 * 0025); gx keeps the guest's protection in its own table. */
			rc = 0;   /* already read and write: no call, no failure */
			if ((flags_at(p) & PG_PERM) != P_RW) {
				nx1_count(NX1_DATA_RW, len);
				rc = svcSetMemoryPermission((void *)addr, len, Perm_Rw);
			}
			if (R_SUCCEEDED(rc))
				set_flags(p, run, PG_MAPPED | PG_DATA | P_RW);
		} else {
			/* Data to code: only a fresh mapping is code again. What was
			 * written goes to memory first, and the instruction cache
			 * forgets the range after (Chromium NX: a page of code just
			 * written once ran as if it held zeroes). */
			armDCacheFlush((void *)addr, len);
			nx1_count(NX1_REMAP, len);
			rc = code_unmap(addr, src, len);
			if (R_SUCCEEDED(rc))
				rc = code_map(addr, src, len);
			if (R_SUCCEEDED(rc)) {
				set_flags(p, run, PG_MAPPED | P_FRESH);
				rc = code_permission(addr, len, perm);
			}
			if (R_SUCCEEDED(rc)) {
				set_flags(p, run, PG_MAPPED | code);
				armICacheInvalidate((void *)addr, len);
			}
		}
		if (R_FAILED(rc)) {
			host_log("gx: protection %d of %p+%#lx failed (%#x)\n", prot, (void *)addr, (unsigned long)len,
				 rc);
			return -1;
		}
		p += run;
		n -= run;
	}
	return 0;
}

/*
 * Granules (ADR 0034). On the Switch 1 every map of guest memory is a code
 * mapping, whose records the kernel never merges with its neighbours: one
 * record per map call, however small, and one more on the heap's side. The
 * game asked for memory a few pages at a time, and the kernel's records ran
 * out at the playground with 1.3 GB free (7,884 records, 4,348 of them under
 * 64 KB; docs/hardware/switch1-20261208-handheld.md). So data is mapped by
 * the aligned granule of GRANULE pages around what is asked, in one call
 * where the pool allows; the pages nobody asked for are kept mapped as
 * spares (read and write, PG_SPARE), handed out later without a call, and
 * pages let go become spares again. A granule is unmapped when all of it is
 * spare. A spare that held data (PG_DIRTY) is zeroed when it is handed out:
 * new guest memory reads as zeroes.
 */
#define GRANULE POOL_LARGE   /* pages: 256 KB, the pool's own large unit */
#define PG_SPARE 0x08
#define PG_DIRTY 0x10
#define SPARE_FLAGS (PG_MAPPED | PG_DATA | PG_SPARE | P_RW)

/* The pages of the free run of the window that holds page p, so a granule
 * never reaches what others mapped (find_spans()). */
static void span_pages(size_t p, size_t *lo, size_t *hi)
{
	u64 a = (u64)(arena + p * GX_PAGE);

	*lo = p;
	*hi = p + 1;
	for (int i = 0; i < span_count; i++)
		if (spans[i].start <= a && a < spans[i].end) {
			*lo = (spans[i].start - (u64)arena + GX_PAGE - 1) / GX_PAGE;
			*hi = (spans[i].end - (u64)arena) / GX_PAGE;
			return;
		}
}

/* Maps n unmapped pages from p as zeroed spares, read and write: as few
 * pieces of the pool as it has, one call each. */
static int map_spares(size_t p, size_t n)
{
	while (n) {
		size_t src = 0, run = pool_take(n, &src);
		u64 addr = (u64)(arena + p * GX_PAGE);
		Result rc;

		if (!run)
			return -1;
		/* The pool is ordinary memory until it is mapped: zero it here. */
		memset(pool + src * GX_PAGE, 0, run * GX_PAGE);
		armDCacheFlush(pool + src * GX_PAGE, run * GX_PAGE);
		rc = code_map(addr, (u64)(pool + src * GX_PAGE), run * GX_PAGE);
		if (R_FAILED(rc)) {
			host_log("gx: map of %p failed (%#x): %lu KB\n", (void *)addr, rc, (unsigned long)(run * 4));
			pool_give(src, run);
			return -1;
		}
		for (size_t i = 0; i < run; i++)
			set_page(p + i, src + i, PG_MAPPED | P_FRESH);
		/* Two more records for the kernel, until they are next counted. */
		kernel_blocks += 2;
		rc = code_permission(addr, run * GX_PAGE, Perm_Rw);
		if (R_FAILED(rc)) {
			host_log("gx: protection of %p+%#lx failed (%#x)\n", (void *)addr,
				 (unsigned long)(run * GX_PAGE), rc);
			unmap_pages(p, run);
			return -1;
		}
		set_flags(p, run, SPARE_FLAGS);
		p += run;
		n -= run;
	}
	return 0;
}

/* Unmaps the spares among n pages from p. */
static int unmap_spares(size_t p, size_t n)
{
	for (size_t end = p + n; p < end;) {
		size_t q = p;

		while (q < end && (flags_at(q) & PG_SPARE))
			q++;
		if (q > p && unmap_pages(p, q - p))
			return -1;
		p = q + (q == p);
	}
	return 0;
}

/* The spares in the arena, counted, and unmapped if asked. */
static size_t all_spares(int unmap)
{
	size_t leaf_count = (window_end - window_start) / GX_PAGE / LEAF_PAGES + 1, count = 0;

	for (size_t l = 0; l < leaf_count; l++) {
		if (!leaves[l])
			continue;
		for (size_t i = 0; i < LEAF_PAGES; i++)
			count += !!(leaves[l]->flags[i] & PG_SPARE);
		if (unmap)
			unmap_spares(l * LEAF_PAGES, LEAF_PAGES);
	}
	return count;
}

/* Maps, as spares, what is unmapped of pages lo to hi; of the pages first
 * to end only, when the pool is short. */
static int map_missing(size_t lo, size_t hi, size_t first, size_t end)
{
	for (size_t p = lo; p < hi;) {
		size_t q = p, a, b;

		while (q < hi && !(flags_at(q) & PG_MAPPED))
			q++;
		if (q == p) {
			p++;
			continue;
		}
		a = p;
		b = q;
		if (pool_free < (q - p) + pool_pages / 8) {
			a = p > first ? p : first;
			b = q < end ? q : end;
		}
		if (b > a && map_spares(a, b - a))
			return -1;
		p = q;
	}
	return 0;
}

/* Data: the granules around the pages asked are mapped, then the pages
 * asked are taken from the spares. */
static int commit_data(size_t first, size_t n)
{
	size_t lo = first & ~(size_t)(GRANULE - 1);
	size_t hi = (first + n + GRANULE - 1) & ~(size_t)(GRANULE - 1);
	size_t span_lo, span_hi;

	span_pages(first, &span_lo, &span_hi);
	if (lo < span_lo)
		lo = span_lo;
	if (hi > span_hi)
		hi = span_hi;
	if (lo > first || hi < first + n)
		lo = first, hi = first + n;   /* not in one span: as asked */
	if (map_missing(lo, hi, first, first + n)) {
		/* The pool is in spares: give them all back, at the cost of
		 * records, and map only what is asked. */
		size_t had = all_spares(1);

		host_log("gx: pool short: %lu KB of spares given back\n", (unsigned long)(had * 4));
		if (map_missing(first, first + n, first, first + n)) {
			ran_out = 1;
			return -1;
		}
	}
	for (size_t p = first; p < first + n; p++) {
		uint8_t f = flags_at(p);

		if (!(f & PG_SPARE)) {
			host_log("gx: commit of %p, already in use\n", arena + p * GX_PAGE);
			return -1;
		}
		if (f & PG_DIRTY)
			memset(arena + p * GX_PAGE, 0, GX_PAGE);
	}
	set_flags(first, n, PG_MAPPED | PG_DATA | P_RW);
	return 0;
}

/* Chromium NX's host_commit(); this project's host_commit() counts first. */
static int commit_upstream(void *addr, size_t len, int prot)
{
	size_t first = page_of(addr), n = len / GX_PAGE, done = 0;
	int ret = 0;

	if (kernel_blocks > KERNEL_BLOCKS_MAX) {
		static int said;

		if (!said++)
			host_log("gx: the kernel is short of memory records (%lu): no more memory "
				 "for the guest\n", kernel_blocks);
		return -1;
	}
	if ((prot & GX_PROT_WRITE) && (prot & GX_PROT_EXEC))
		return -1;   /* C1 */
	mutexLock(&mem_lock);
	if (!(prot & GX_PROT_EXEC)) {
		/* Data, whatever its protection: it stays read and write (ADR
		 * 0033), and set_protection() makes no call for it. */
		ret = commit_data(first, n);
		mutexUnlock(&mem_lock);
		return ret;
	}
	/* Code: mapped as asked, never from spares, which are data. */
	if (unmap_spares(first, n))
		ret = -1;
	if (!ret && n > pool_free) {
		ran_out = 1;
		host_log("gx: out of guest memory (%lu KB asked, %lu KB left)\n", (unsigned long)(len >> 10),
			 (unsigned long)(pool_free * 4));
		ret = -1;
	}
	while (!ret && done < n) {
		size_t src = 0, run = pool_take(n - done, &src);
		Result rc;

		if (!run) {
			ret = -1;
			break;
		}
		/* The pool is ordinary memory until it is mapped: zero it here. */
		memset(pool + src * GX_PAGE, 0, run * GX_PAGE);
		armDCacheFlush(pool + src * GX_PAGE, run * GX_PAGE);
		rc = code_map((u64)addr + done * GX_PAGE, (u64)(pool + src * GX_PAGE), run * GX_PAGE);
		if (R_FAILED(rc)) {
			host_log("gx: map of %p failed (%#x): %lu KB\n", (uint8_t *)addr + done * GX_PAGE, rc,
				 (unsigned long)(run * 4));
			pool_give(src, run);
			ret = -1;
			break;
		}
		for (size_t i = 0; i < run; i++)
			set_page(first + done + i, src + i, PG_MAPPED | P_FRESH);
		/* Two more records for the kernel, until they are next counted. */
		kernel_blocks += 2;
		done += run;
	}
	if (!ret)
		ret = set_protection(first, n, prot);
	if (ret)
		unmap_pages(first, done);
	mutexUnlock(&mem_lock);
	return ret;
}

int host_protect(void *addr, size_t len, int prot)
{
	int ret;

	mutexLock(&mem_lock);
	ret = set_protection(page_of(addr), len / GX_PAGE, prot);
	mutexUnlock(&mem_lock);
	return ret;
}

/* Short: less than a quarter of the pool left (Chromium NX). */
int host_memory_low(void)
{
	return pool_free < pool_pages / 4;
}

/* Data let go stays mapped as spares, and granules all spare are unmapped
 * (commit_data()); code is unmapped as before. */
int host_decommit(void *addr, size_t len)
{
	size_t first = page_of(addr), n = len / GX_PAGE;
	size_t lo = first & ~(size_t)(GRANULE - 1), hi = first + n;
	int ret = 0;

	mutexLock(&mem_lock);
	for (size_t p = first; p < first + n && !ret;) {
		uint8_t f = flags_at(p);
		size_t q = p + 1;

		if ((f & (PG_MAPPED | PG_DATA)) == (PG_MAPPED | PG_DATA)) {
			if (!(f & PG_SPARE))
				set_flags(p, 1, SPARE_FLAGS | PG_DIRTY);
		} else if (f & PG_MAPPED) {
			while (q < first + n && (flags_at(q) & (PG_MAPPED | PG_DATA)) == PG_MAPPED)
				q++;
			ret = unmap_pages(p, q - p);
		}
		p = q;
	}
	/* The granules touched, unmapped if nothing in them is in use. */
	for (size_t g = lo; g < hi && !ret; g += GRANULE) {
		int in_use = 0;

		for (size_t p = g; p < g + GRANULE && !in_use; p++)
			in_use = (flags_at(p) & (PG_MAPPED | PG_SPARE)) == PG_MAPPED;
		if (!in_use)
			ret = unmap_spares(g, GRANULE);
	}
	mutexUnlock(&mem_lock);
	return ret;
}
#endif

// ---------- this project's additions to the memory code ----------

// The kernel's memory blocks of the whole address space, counted with
// svcQueryMemory: every block, the unmapped ones between mappings included
// (Phase 1: the kernel refused at about 10,460 of them all). The estimate in
// kernel_blocks (+1 or +2 per mapping, as Chromium NX counts) is put right
// with this count at every test boundary and every 64 commits.
static unsigned long blocks_peak;
static unsigned long commits_since_count;

static unsigned long count_blocks(void)
{
	u64 addr = 0;
	unsigned long blocks = 0;

	// The last block reaches the end of the address space; past it the
	// query fails, or the address wraps to 0.
	for (int i = 0; i < 100000; i++) {
		MemoryInfo info;
		u32 page_info;
		u64 next;

		if (R_FAILED(svcQueryMemory(&info, &page_info, addr)) || !info.size)
			break;
		blocks++;
		next = info.addr + info.size;
		if (next <= addr)
			break;
		addr = next;
	}
	return blocks;
}

#ifndef __SWITCH2__
/* The Switch 1's records by where they are and by memory type (svcQueryMemory's
 * type, libnx's MemoryType), and its memory calls since the last report: what
 * the next console run needs to say where the records go (nx1_count()). */
static void nx1_report(void)
{
	static const char *const kind[NX1_KINDS] = { "map", "unmap", "code perm", "data rw", "remap" };
	unsigned long in_window = 0, in_pool = 0, other = 0, small = 0, locked = 0;
	unsigned long by_type[32] = { 0 };
	u64 addr = 0, pool_lo = (u64)pool, pool_hi = (u64)pool + (u64)pool_pages * GX_PAGE;
	char line[512];
	int n = 0;

	for (int i = 0; i < 100000; i++) {
		MemoryInfo info;
		u32 page_info;
		u64 next;

		if (R_FAILED(svcQueryMemory(&info, &page_info, addr)) || !info.size)
			break;
		if (info.addr >= window_start && info.addr < window_end) {
			in_window++;
			small += info.size < (64UL << 10);
		} else if (info.addr >= pool_lo && info.addr < pool_hi) {
			in_pool++;
		} else {
			other++;
		}
		locked += !!(info.attr & MemAttr_IsBorrowed);
		by_type[(info.type & 0xff) < 32 ? (info.type & 0xff) : 31]++;
		next = info.addr + info.size;
		if (next <= addr)
			break;
		addr = next;
	}
	n += snprintf(line + n, sizeof(line) - n, "gx: switch 1 records: %lu in the window (%lu under 64 KB), "
		      "%lu in the pool, %lu elsewhere, %lu borrowed, %lu KB of spares; by type:", in_window, small, in_pool,
		      other, locked, (unsigned long)(all_spares(0) * 4));
	for (int t = 0; t < 32 && n < (int)sizeof(line) - 16; t++)
		if (by_type[t])
			n += snprintf(line + n, sizeof(line) - n, " %#x:%lu", t, by_type[t]);
	log_printf("%s\n", line);
	n = snprintf(line, sizeof(line), "gx: switch 1 calls in 10 s (<64K/<1M/more):");
	for (int k = 0; k < NX1_KINDS && n < (int)sizeof(line) - 40; k++) {
		n += snprintf(line + n, sizeof(line) - n, " %s %lu/%lu/%lu;", kind[k],
			      nx1_calls[k][0] - nx1_said[k][0], nx1_calls[k][1] - nx1_said[k][1],
			      nx1_calls[k][2] - nx1_said[k][2]);
		memcpy(nx1_said[k], nx1_calls[k], sizeof(nx1_said[k]));
	}
	log_printf("%s\n", line);
}
#endif

static void recount_blocks(void)
{
	unsigned long n = count_blocks();

	kernel_blocks = n;
	if (n > blocks_peak)
		blocks_peak = n;
}

static void report_budgets(const char *when)
{
	u64 total = 0, used = 0;

	recount_blocks();
	svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
	svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
	log_printf("gx: budgets %s: kernel blocks %lu (at most %lu of %d), code mappings %d (at most %d of %u), "
		   "image pool %lu MB free of %lu, process memory %lu MB free%s\n",
		   when, kernel_blocks, blocks_peak, KERNEL_BLOCKS_MAX, jit_count, jit_peak, ro_jit_max,
		   (unsigned long)(pool_free >> 8), (unsigned long)(pool_pages >> 8),
		   (unsigned long)((total - used) >> 20), ran_out ? "; memory was refused" : "");
#ifndef __SWITCH2__
	nx1_report();
#endif
}

// Every commit goes through here: the estimate put right every 64 commits,
// then upstream's code, which refuses past KERNEL_BLOCKS_MAX.
int host_commit(void *addr, size_t len, int prot)
{
	if (++commits_since_count >= 64) {
		commits_since_count = 0;
		recount_blocks();
	}
	return commit_upstream(addr, len, prot);
}

// ---------- shared memory: none on the Switch 2 (C3) ----------

size_t host_shared_chunk(void) { return 16UL << 20; }
int host_shared_new(size_t len) { (void)len; return -1; }
int host_shared_map(int handle, void *addr, size_t len, int prot)
{
	(void)handle; (void)addr; (void)len; (void)prot;
	return -1;
}
void host_shared_unmap(int handle, void *addr, size_t len) { (void)handle; (void)addr; (void)len; }
void host_shared_free(int handle) { (void)handle; }

// The kernel flushes the instruction cache when RO maps code, the only way
// code appears here.
void host_flush_icache(void *addr, size_t len) { (void)addr; (void)len; }

// ---------- the heap ----------

// Replaces libounce's (Chromium NX's, for the Switch 2): of the heap hbloader
// hands over, the host keeps HOST_HEAP and gives the rest back to the
// system, out of which svcMapPhysicalMemory takes the guest's data. A program
// that did this cannot return to hbmenu (C9): it always ends with leave().
void __libnx_initheap(void)
{
	extern char *fake_heap_start, *fake_heap_end;
	u64 region = 0, total;
	void *addr = NULL;
	size_t size;

#ifndef __SWITCH2__
	// The Switch 1: the guest's pool is the heap (host_reserve()), so it is
	// kept whole, as the Homebrew loader gave it.
	(void)region;
	(void)total;
	if (envHasHeapOverride()) {
		fake_heap_start = envGetHeapOverrideAddr();
		fake_heap_end = (char *)envGetHeapOverrideAddr() + envGetHeapOverrideSize();
		return;
	}
#endif
	if (envHasHeapOverride()) {
		addr = envGetHeapOverrideAddr();
		size = envGetHeapOverrideSize();
		svcGetInfo(&region, InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE, 0);
		total = (u64)addr + size - region;
		if (size > HOST_HEAP && region && region <= (u64)addr && !(total & 0x1fffff)) {
			u64 out = (size - HOST_HEAP) & ~0x1fffffUL;
			void *base;

			if (R_SUCCEEDED(svcSetHeapSize(&base, total - out)))
				size -= out;
		}
	} else {
		u64 available = 0, used = 0;

		svcGetInfo(&available, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
		svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
		size = available > used + 0x200000 ? (available - used - 0x200000) & ~0x1fffffUL : 0;
#ifdef __SWITCH2__
		if (size > HOST_HEAP)
			size = HOST_HEAP;
#endif
		if (!size)
			size = 0x2000000 * 16;
		if (R_FAILED(svcSetHeapSize(&addr, size)))
			diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_HeapAllocFailed));
	}
	fake_heap_start = addr;
	fake_heap_end = (char *)addr + size;
}

// Chromium NX's way out: the process cannot go back to hbmenu (C9).
static void NX_NORETURN leave(void)
{
	AppletType type = appletGetAppletType();

	if (type == AppletType_Application || type == AppletType_SystemApplication) {
		Service *s = appletGetServiceSession_SelfController();

		if (s && serviceIsActive(s) && R_SUCCEEDED(serviceDispatch(s, 0)))
			for (int i = 0; i < 500; i++)
				svcSleepThread(10000000ULL);
	}
	svcExitProcess();
	__builtin_unreachable();
}

// ---------- who is where (Phase 9: the heartbeat's host threads) ----------

// Every host thread of the process, by its handle, with what it had used when
// last reported: three console runs stopped with the login screen and every
// download at once, and the heartbeat could not say which thread ran (C1: the
// log is all a silent end leaves). As in Chromium NX's host_nx.c
// (know_thread, report_where), at 8652bc7.
#define MAX_KNOWN 256
static struct {
	Handle handle;
	const char *what;
	u64 cpu;               // its ticks when last reported
} known[MAX_KNOWN];
static int known_count;
static Mutex known_lock;

// Also for nx_host.c (the kernel's timers), gui_nx.c and nx_av.c.
void gx_know_thread(Handle handle, const char *what);
void gx_forget_thread(Handle handle);

void gx_know_thread(Handle handle, const char *what)
{
	mutexLock(&known_lock);
	for (int i = 0; i < known_count; i++)
		if (!known[i].handle) {
			known[i].handle = handle;
			known[i].what = what;
			known[i].cpu = 0;
			mutexUnlock(&known_lock);
			return;
		}
	if (known_count < MAX_KNOWN) {
		known[known_count].handle = handle;
		known[known_count].what = what;
		known[known_count].cpu = 0;
		known_count++;
	}
	mutexUnlock(&known_lock);
}

// Before its handle is closed: a handle may be given to another thread.
void gx_forget_thread(Handle handle)
{
	mutexLock(&known_lock);
	for (int i = 0; i < known_count; i++)
		if (known[i].handle == handle)
			known[i].handle = 0;
	mutexUnlock(&known_lock);
}

extern char _start[];   // the NRO's first instruction (libnx's crt0)

static void report_address(const char *label, uint64_t addr)
{
	uint64_t base = 0;
	int kind;

	if (addr >= (uint64_t)_start && addr < (uint64_t)_start + (64UL << 20)) {
		// addr2line -e build/nx2/Toontown-Rewritten-NX2.elf <offset> (build/nx/Toontown-Rewritten-NX.elf on the Switch 1)
		host_log("  %s %#lx (" APP_NAME ".elf %#lx)\n", label, (unsigned long)addr,
			 (unsigned long)(addr - (uint64_t)_start));
		return;
	}
	kind = gmem_describe(addr, &base);
	if (kind == 2)
		host_log("  %s %#lx (guest image at %#lx, offset %#lx)\n", label, (unsigned long)addr,
			 (unsigned long)base, (unsigned long)(addr - base));
	else
		host_log("  %s %#lx (%s)\n", label, (unsigned long)addr, kind ? "guest memory" : "host");
}

// The guest thread a host thread runs, if any: its tid and name.
static void guest_name(Handle handle, char *out, size_t cap)
{
	out[0] = 0;
	for (int i = 0; i < GX_MAX_THREADS; i++) {
		struct gx_thread *t = gx_tp_tab[i].thread;

		if (gx_tp_tab[i].guest_tp != ~0UL && t && t->host_id == handle) {
			snprintf(out, cap, " guest %d %.15s", t->tid, t->name);
			return;
		}
	}
}

// Where one thread is: paused for the time it takes to read its registers,
// then let go before anything is logged (it may hold the log's lock). The
// frames are read after, through svcQueryMemory, so a stack that moved on
// cannot fault us (C1).
static void report_where(Handle handle, const char *what)
{
	ThreadContext ctx;
	char name[40];
	u64 fp;
	Result rc;

	if (R_FAILED(rc = svcSetThreadActivity(handle, ThreadActivity_Paused))) {
		host_log(" thread %#x (%s): not paused (%#x)\n", handle, what, rc);
		return;
	}
	rc = svcGetThreadContext3(&ctx, handle);
	svcSetThreadActivity(handle, ThreadActivity_Runnable);
	guest_name(handle, name, sizeof(name));
	if (R_FAILED(rc)) {
		host_log(" thread %#x (%s%s): no context (%#x)\n", handle, what, name, rc);
		return;
	}
	host_log(" thread %#x (%s%s)\n", handle, what, name);
	report_address("pc", ctx.pc.x);
	report_address("lr", ctx.lr);
	fp = ctx.fp;
	for (int depth = 0; depth < 10; depth++) {
		MemoryInfo info;
		u32 page_info;
		u64 next, lr;

		if (!fp || (fp & 15) || R_FAILED(svcQueryMemory(&info, &page_info, fp)) ||
		    !(info.perm & Perm_R) || fp + 16 > info.addr + info.size)
			break;
		next = ((u64 *)fp)[0];
		lr = ((u64 *)fp)[1];
		if (!lr)
			break;
		report_address("  from", lr);
		if (next <= fp)
			break;
		fp = next;
	}
}

// Each host thread that used the processor since the last report: how long,
// on which cores, at which priority. One that held a core most of the time
// (Horizon time-slices only 0x3B: GUEST_PRIO) is also shown where it is; with "all", every thread is (the kernel stopped
// answering).
#define BUSY_MS 5000
static void report_host_threads(uint64_t window_ns, int all)
{
	Handle self = threadGetCurHandle();
	int quiet = 0;

	host_log("gx: host threads in %lu ms (" APP_NAME ".elf loaded at %p):\n",
		 (unsigned long)(window_ns / 1000000), _start);
	mutexLock(&known_lock);
	for (int i = 0; i < known_count; i++) {
		u64 ticks = 0, total, affinity = 0;
		s32 prio = -1, ideal = -9;
		char name[40];

		if (!known[i].handle)
			continue;
		// The total: by core (0-3) it read 0 for every thread on the
		// console (run 4), as gx's own report reads it.
		if (R_FAILED(svcGetInfo(&ticks, InfoType_ThreadTickCount, known[i].handle, (u64)-1)))
			ticks = known[i].cpu;
		total = armTicksToNs(ticks >= known[i].cpu ? ticks - known[i].cpu : ticks) / 1000000;
		known[i].cpu = ticks;
		if (total < 20 && !all) {
			quiet++;
			continue;
		}
		svcGetThreadPriority(&prio, known[i].handle);
		svcGetThreadCoreMask(&ideal, &affinity, known[i].handle);
		guest_name(known[i].handle, name, sizeof(name));
		host_log(" %#x %s%s: %lu ms, priority %#x, core %d of mask %#lx\n",
			 known[i].handle, known[i].what, name, (unsigned long)total, prio, ideal,
			 (unsigned long)affinity);
		if ((total >= BUSY_MS || all) && known[i].handle != self)
			report_where(known[i].handle, known[i].what);
	}
	mutexUnlock(&known_lock);
	host_log("gx: %d other host thread(s) used less than 20 ms\n", quiet);
}

// ---------- threads (Chromium NX's) ----------

struct start {
	Thread thread;         // first: threadGetSelf() of the thread finds this
	void (*fn)(void *);
	void *arg;
	struct start *next;    // among the threads that ended
};

static struct start *ended;
static Mutex ended_lock;
static int next_core;

// A thread cannot give back its own stack: those that ended wait here.
static void bury_threads(void)
{
	struct start *s;

	mutexLock(&ended_lock);
	s = ended;
	ended = NULL;
	mutexUnlock(&ended_lock);
	while (s) {
		struct start *next = s->next;

		threadWaitForExit(&s->thread);
		gx_forget_thread(s->thread.handle);
		threadClose(&s->thread);
		free(s);
		s = next;
	}
}

static void thread_start(void *p)
{
	struct start *s = p;

	s->fn(s->arg);
}

static int start_thread(void (*fn)(void *), void *arg, size_t stack, const char *what)
{
	struct start *s = malloc(sizeof(*s));
	int core = core_list[__atomic_fetch_add(&next_core, 1, __ATOMIC_RELAXED) % core_count];
	Result rc;

	if (!s)
		return -1;
	bury_threads();
	s->fn = fn;
	s->arg = arg;
	rc = threadCreate(&s->thread, thread_start, s, NULL, stack, GUEST_PRIO, core);
	for (int tries = 0; rc == 0x10801 /* LimitReached */ && tries < 100; tries++) {
		svcSleepThread(100000000ULL);
		bury_threads();
		rc = threadCreate(&s->thread, thread_start, s, NULL, stack, GUEST_PRIO, core);
	}
	if (R_SUCCEEDED(rc)) {
		// Any core: a thread tied to one waits for the others tied to it.
		svcSetThreadCoreMask(s->thread.handle, core, cores);
		gx_know_thread(s->thread.handle, what);
		rc = threadStart(&s->thread);
		if (R_FAILED(rc)) {
			gx_forget_thread(s->thread.handle);
			threadClose(&s->thread);
		}
	}
	if (R_FAILED(rc)) {
		host_log("gx: cannot start a thread (%#x)\n", rc);
		free(s);
		return -1;
	}
	return 0;
}

int host_thread_start(void (*fn)(void *), void *arg)
{
	return start_thread(fn, arg, THREAD_STACK, "ours");
}

void host_thread_exit(void)
{
	struct start *s = (struct start *)threadGetSelf();

	mutexLock(&ended_lock);
	s->next = ended;
	ended = s;
	mutexUnlock(&ended_lock);
	threadExit();
	__builtin_unreachable();
}

void host_yield(void) { svcSleepThread(YieldType_WithCoreMigration); }

// Every syscall of the kernel runs at the kernel's priority (linked with
// --wrap=lkl_syscall): the kernel has one processor, handed between threads.
long __real_lkl_syscall(long no, long *params);
long __wrap_lkl_syscall(long no, long *params);
long __wrap_lkl_syscall(long no, long *params)
{
	s32 prio = KERNEL_PRIO;
	long ret;

	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	if (prio <= KERNEL_PRIO)
		return __real_lkl_syscall(no, params);
	svcSetThreadPriority(CUR_THREAD_HANDLE, KERNEL_PRIO);
	ret = __real_lkl_syscall(no, params);
	svcSetThreadPriority(CUR_THREAD_HANDLE, prio);
	return ret;
}

int host_thread_priority(uint64_t thread, int level)
{
	static const int prio[] = { GUEST_PRIO, GUEST_PRIO - 1, GUEST_PRIO - 2 };

	if (level < 0 || level > 2)
		return -1;
	return R_FAILED(svcSetThreadPriority((Handle)thread, prio[level])) ? -1 : 0;
}

void host_in_kernel(int in) { svcSetThreadPriority(CUR_THREAD_HANDLE, in ? KERNEL_PRIO : GUEST_PRIO); }
uint64_t host_thread_self(void) { return threadGetCurHandle(); }

uint64_t host_thread_cpu_ns(uint64_t thread)
{
	u64 ticks = 0;

	if (R_FAILED(svcGetInfo(&ticks, InfoType_ThreadTickCount, (Handle)thread, (u64)-1)))
		return 0;
	return armTicksToNs(ticks);
}

struct host_lock { Mutex m; };
struct host_cond { CondVar c; };

struct host_lock *host_lock_new(void)
{
	struct host_lock *l = malloc(sizeof(*l));

	if (!l)
		diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_OutOfMemory));
	mutexInit(&l->m);
	return l;
}

void host_lock_acquire(struct host_lock *l) { mutexLock(&l->m); }
void host_lock_release(struct host_lock *l) { mutexUnlock(&l->m); }

struct host_cond *host_cond_new(void)
{
	struct host_cond *c = malloc(sizeof(*c));

	if (!c)
		diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_OutOfMemory));
	condvarInit(&c->c);
	return c;
}

int host_cond_wait(struct host_cond *c, struct host_lock *l, int64_t ns)
{
	if (ns < 0) {
		condvarWait(&c->c, &l->m);
		return 0;
	}
	return R_FAILED(condvarWaitTimeout(&c->c, &l->m, ns));
}

void host_cond_signal(struct host_cond *c) { condvarWakeOne(&c->c); }

// ---------- the rest of the host interface ----------

void host_random(void *buf, size_t len) { randomGet(buf, len); }
uint64_t host_now_ns(void) { return armTicksToNs(armGetSystemTick()); }
void host_busy(int on) { (void)on; }

// fp, asimd, aes, pmull, sha1, sha2, crc32 (Chromium NX's set; no HWCAP_CPUID:
// glibc would read ID registers with mrs, which only a kernel can answer).
// The Switch 1's Cortex-A57 has every one of them and nothing more: no LSE
// atomics (HWCAP_ATOMICS), which is why the set is the same for both consoles
// and libgcc's and Box64's atomics take their ARMv8.0 path on both (ADR 0032).
uint64_t host_hwcap(int which) { return which ? 0 : 0xfb; }

volatile int gx_hostcall_tracing;
void gx_hostcall_trace(void *fn);
void gx_hostcall_trace(void *fn) { (void)fn; }

void *host_symbol(const char *name) { return bridge_symbol(name); }

void host_on_exec(void)
{
	// The program before has said all it will, under the old rule.
	console_flush_all();
	// The UI's Settings may have changed the switch since the start.
	session_load_ui(APP_DIR "/data/ui.json");
	if (session_on_exec())
		log_printf("gx: the engine starts; its output %s\n",
			   session_game_log() ? "goes to the log (game log on)" : "is not kept (game log off)");
	bridge_on_exec();
}

// The console refuses or serves as gx can; said once per constraint.
void host_violation(int constraint, const char *what, uint64_t addr, uint64_t len)
{
	static int said[10];

	if (constraint >= 0 && constraint < 10 && !said[constraint]++)
		log_printf("gx: C%d: %s at %#lx (+%#lx): refused\n", constraint, what, (unsigned long)addr,
			   (unsigned long)len);
}

static void bridge_log(int level, const char *text)
{
	static const char *const levels[] = { "info", "warn", "error", "?" };

	log_printf("guest %s: %s\n", levels[level & 3], text);
}

static void bridge_info(struct bridge_sys_info *out)
{
	out->threads = gx_thread_count();
	out->committed = gmem_committed();
	out->blocks = count_blocks();
	out->blocks_peak = blocks_peak > out->blocks ? blocks_peak : out->blocks;
	out->code = jit_count;
	out->code_peak = jit_peak;
	out->nx2like = 0;
	out->host = CONSOLE_HOST;
}

void host_exit(int code)
{
	console_flush_all();
	jit_service_report("after the program");
	report_budgets("after the program");
	// Before the next program starts in place (runlist_exited() does not
	// return then): the first console runs, ended early, had none.
	nx_av_report();
	if (runlist_active()) {
		runlist_exited(code);   // starts the next program in place, unless done
		status_failed = runlist_failures();
		if (!ui_used) {
			// A list without the login UI (Phase 7's x86-64 tests):
			// the UI waited on its first screen; it shows the result.
			static char done[96];

			snprintf(done, sizeof(done), "tests done: %d passed, %d failed, of %d",
				 status_total - status_failed, status_failed, status_total);
			gui_nx_gone(done);
		}
	}
	// An engine started without a list (none on the console today): once.
	engine_log_copy();
	hostpipes_finish();
	gmem_report();
	if (session_game_lines_dropped())
		log_printf("gx: %lu line(s) of the engine's output not kept (game log off)\n",
			   session_game_lines_dropped());
	session_end(code);
	log_printf("gx: exit %d\n", code);
	stage_begin("finished");
	log_flush();
	exit_code = code;
	finished = 1;
	// Other guest threads are left alone: Horizon cannot stop them, and
	// the main thread ends the whole process.
	for (;;)
		svcSleepThread(1000000000ULL);
}

// ---------- the kernel ----------

static void kernel_print(const char *str, int len)
{
	log_write(str, len);
}

// The root image, read-only, with the file system's own calls (Chromium NX).
static FsFile root_file;
static int root_open;

static int image_capacity(struct lkl_disk disk, unsigned long long *res)
{
	s64 size = 0;

	(void)disk;
	if (R_FAILED(fsFileGetSize(&root_file, &size)))
		return -1;
	*res = (unsigned long long)size;
	return 0;
}

static int image_request(struct lkl_disk disk, struct lkl_blk_req *req)
{
	uint64_t at = req->sector * 512;
	int status = LKL_DEV_BLK_STATUS_OK;

	(void)disk;
	if (req->type == LKL_DEV_BLK_TYPE_FLUSH || req->type == LKL_DEV_BLK_TYPE_FLUSH_OUT)
		return LKL_DEV_BLK_STATUS_OK;
	if (req->type != LKL_DEV_BLK_TYPE_READ)
		return LKL_DEV_BLK_STATUS_UNSUP;   // the root is read-only
	for (int i = 0; i < req->count && status == LKL_DEV_BLK_STATUS_OK; i++) {
		u64 done = 0;
		size_t len = req->buf[i].iov_len;

		if (R_FAILED(fsFileRead(&root_file, at, req->buf[i].iov_base, len, FsReadOption_None, &done)) ||
		    done != len)
			status = LKL_DEV_BLK_STATUS_IOERR;
		at += len;
	}
	return status;
}

struct lkl_dev_blk_ops lkl_dev_blk_ops = {
	.get_capacity = image_capacity,
	.request = image_request,
};
static struct lkl_disk root_disk;

// The guest card's address, one per install (ADR 0028; netaddr.h). Never
// logged: it identifies the install.
static const char *const netaddr_said[] = {
	"from data/net-address", "new, written to data/net-address", "new, for this run only (not written)",
};

// The NAT, and the install's card address, from net_add to net_up: eth0 is
// a TAP device (ADR 0029, tapnet.h), made once the kernel runs.
static struct lkl_netdev *net_nat;
static uint8_t net_mac[6];

static int net_add(void)
{
	u32 addr = 0, mask = 0, gateway = 0, dns = 0, dns2 = 0;
	enum netaddr_from from;
	SocketInitConfig config = *socketGetDefaultInitConfig();
	Result rc;

	config.tcp_tx_buf_size = 0x4000;
	config.tcp_rx_buf_size = 0x8000;
	config.tcp_tx_buf_max_size = 0x100000;
	config.tcp_rx_buf_max_size = 0x100000;
	config.sb_efficiency = 8;
	rc = socketInitialize(&config);
	if (R_FAILED(rc))
		rc = socketInitializeDefault();
	if (R_FAILED(rc)) {
		host_log("gx: no sockets, no network (%#x)\n", rc);
		return -1;
	}
	if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
		nifmGetCurrentIpConfigInfo(&addr, &mask, &gateway, &dns, &dns2);
		nifmExit();
	}
	if (!dns)
		dns = inet_addr("1.1.1.1");
	host_stage("net-address", 1, 0);
	from = netaddr_get(APP_DIR "/data/net-address", net_mac, host_random);
	host_stage("net-address", 0, (long)from);
	host_log("gx: the network card's address: %s\n", netaddr_said[from]);
	net_nat = nat_create(dns, dns2, net_mac);
	// The addresses of the owner's network stay out of the log.
	host_log("gx: NAT %s, resolver from the console's settings\n", net_nat ? "ready" : "not started");
	return net_nat ? 0 : -1;
}

static void net_up(void)
{
	int ifindex, ret;

	lkl_if_up(1);   // lo
	// Before the chroot: the TUN node is made in LKL's own root (tapnet.c).
	host_stage("tap", 1, 0);
	ifindex = tapnet_start(net_nat, net_mac);
	host_stage("tap", 0, ifindex);
	ret = ifindex < 0 ? ifindex : lkl_if_up(ifindex);
	if (!ret)
		ret = lkl_if_set_ipv4(ifindex, htonl(NAT_GUEST), NAT_PREFIX);
	if (!ret)
		ret = lkl_set_ipv4_gateway(htonl(NAT_GATEWAY));
	if (ret)
		host_log("gx: cannot configure the network (%d)\n", ret);
	else
		host_log("gx: eth0 is a TAP device (ADR 0029)\n");
}

static void populate_root(void)
{
	static const struct {
		const char *path;
		int minor;
	} nodes[] = {
		{ "/dev/null", 3 }, { "/dev/zero", 5 }, { "/dev/full", 7 },
		{ "/dev/random", 8 }, { "/dev/urandom", 9 },
	};

	// The mount points are in the image (the root is read-only).
	lkl_sys_mount("proc", "/proc", "proc", 0, NULL);
	lkl_sys_mount("sysfs", "/sys", "sysfs", 0, NULL);
	lkl_sys_mount("tmpfs", "/dev", "tmpfs", 0, NULL);
	lkl_sys_mount("tmpfs", "/tmp", "tmpfs", 0, NULL);
	lkl_sys_mount("tmpfs", "/run", "tmpfs", 0, NULL);
	lkl_sys_mount("tmpfs", "/root", "tmpfs", 0, NULL);
	lkl_sys_mount("tmpfs", "/mnt", "tmpfs", 0, NULL);
	lkl_sys_mkdir("/dev/shm", 01777);
	for (size_t i = 0; i < sizeof(nodes) / sizeof(nodes[0]); i++)
		lkl_sys_mknod(nodes[i].path, LKL_S_IFCHR | 0666, 1 << 8 | nodes[i].minor);
}

static long make_dir(const char *path, int mode)
{
	return lkl_sys_mkdir(path, mode);
}

// The app's own folders of the card, and only those (rule 6; the guest
// cannot mount hostfs itself, patch 0010).
static void mount_app_dirs(void)
{
	static const char *const dirs[] = { "data", "game", "cache" };
	// The kernel copies a whole page of options (copy_mount_options()).
	static char options[4096] __attribute__((aligned(4096)));

	for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
		char guest[32];
		long ret;

		snprintf(options, sizeof(options), SD_APP_DIR "/%s", dirs[i]);
		hostfs_nx_mkdirs(options);
		snprintf(guest, sizeof(guest), "/mnt/%s", dirs[i]);
		lkl_sys_mkdir(guest, 0755);
		ret = lkl_sys_mount("none", guest, "hostfs", 0, options);
		host_log("gx: %s on %s: %s\n", options, guest, ret ? lkl_strerror(ret) : "mounted");
	}
}

static char *read_guest_text(const char *path)
{
	struct lkl_stat st;
	char *text;
	long n = 0, got;
	int fd = lkl_sys_open(path, LKL_O_RDONLY, 0);

	if (fd < 0)
		return NULL;
	if (lkl_sys_fstat(fd, &st) || !(text = calloc(1, st.st_size + 1))) {
		lkl_sys_close(fd);
		return NULL;
	}
	while (n < (long)st.st_size && (got = lkl_sys_read(fd, text + n, st.st_size - n)) > 0)
		n += got;
	lkl_sys_close(fd);
	return text;
}

// The login UI drives the program running now (its list entry says "@ui").
static volatile int ui_active;
// The UI's lines for the guest: written by a thread of their own, as a write
// into LKL's pipe can wait for the kernel, and the UI never waits.
static gq ui_out;

static void ui_send(const char *line, size_t len, int secret)
{
	if (gq_push(&ui_out, line, len, secret ? GQ_SECRET : 0))
		log_printf("ui: a line for the guest was lost (no memory)\n");
}

static void ui_sender(void *arg)
{
	gq_item *it;

	(void)arg;
	while ((it = gq_wait(&ui_out))) {
		if (hostpipes_send(GX_FD_HOST_IN, it->text, it->len) || hostpipes_send(GX_FD_HOST_IN, "\n", 1))
			log_printf("ui: the guest's end is closed: a line was not delivered\n");
		gq_free(it);   // wipes it: an answer to a secret prompt goes here
	}
}

static void pipe_line(const char *text)
{
	log_printf("fd%d: %s\n", GX_FD_HOST_OUT, text);
	session_protocol_line(text);
	if (ui_active)
		gui_nx_line(text);
	else if (protodrive_active())
		protodrive_line(text);
}

// The console's test build answers the adapter itself, by the program's
// script (runlist.c @script, protodrive.c), and logs every step.
static void drive_fail(const char *line)
{
	runlist_line(line);
}

// The program ended: its last lines on fd 4 first, then the script's verdict.
static int drive_finish(void)
{
	hostpipes_drain(1000000000ULL);
	if (ui_active) {
		// The UI's program: its verdict is the list's (exit 0 and the stub
		// engine's PASS). Before a handoff the UI shows the stop.
		gui_nx_gone("its program ended");
		ui_active = 0;
		return 0;
	}
	return protodrive_finish();
}

static void drive_start(const char *name, const char *script)
{
	char *text;

	if (!strcmp(script, "ui")) {
		log_printf("drive %s: the login UI is the host side\n", name);
		ui_active = 1;
		ui_used = 1;
		return;
	}
	text = read_guest_text(script);

	if (!text || protodrive_start(name, text, drive_fail) < 0) {
		log_printf("FAIL drive %s: no script at %s\n", name, script);
		runlist_line("FAIL drive: no script");
	}
	free(text);
}

// Issue #21: what an earlier run left in the guest's TMPDIR goes (a silent
// end, C1, or HOME and sleep leave the launcher's temporary files there).
static void empty_cache_tmp(void)
{
	unsigned long files;
	unsigned long long bytes;
	int ret;

	stage_begin("cache-tmp");
	ret = cachetmp_empty("/mnt/cache/tmp", &files, &bytes);
	stage_end("cache-tmp", ret);
	if (ret == 0)
		log_printf("gx: /mnt/cache/tmp emptied: %lu file(s), %llu bytes\n", files, bytes);
	else
		log_printf("gx: /mnt/cache/tmp not emptied (%s)\n", lkl_strerror(ret));
}

static void fail_run(const char *what) __attribute__((noreturn));
static void fail_run(const char *what)
{
	log_printf("gx: %s: the tests cannot run\n", what);
	gui_nx_gone(what);
	status_failed = -2;
	session_end(-2);
	log_flush();
	exit_code = -2;
	finished = 1;
	for (;;)
		svcSleepThread(1000000000ULL);
}

// The kernel's threads (nx_host.c hands out a Thread of libnx): known to the
// heartbeat, and free to run on any of our cores. nx_host.c makes them all on
// the default core at 0x2C, with the login UI's thread, and Horizon does not
// share a core between threads of one priority: whoever runs keeps it until
// it waits. Console run 4 found them all on core 0 behind the network
// device's thread (gx patch 0019). As Chromium NX's create_kernel_thread()
// and free_cores(), at 8652bc7.
static lkl_thread_t (*kernel_thread_create)(void (*)(void *), void *);
static int (*kernel_thread_join)(lkl_thread_t);

static lkl_thread_t create_kernel_thread(void (*fn)(void *), void *arg)
{
	lkl_thread_t t = kernel_thread_create(fn, arg);

	if (t) {
		svcSetThreadCoreMask(((Thread *)t)->handle, -3, cores);
		gx_know_thread(((Thread *)t)->handle, "kernel");
	}
	return t;
}

static int join_kernel_thread(lkl_thread_t t)
{
	if (t)
		gx_forget_thread(((Thread *)t)->handle);
	return kernel_thread_join(t);
}

static void run(void *arg)
{
	// The guest's environment (runtime/ext/guestenv.c, the bench's too) and
	// the host pipes' variables.
	static char *guest_env[GUESTENV_COUNT + 3];
	struct __lkl__kernel_timespec now = { .tv_sec = time(NULL) };
	long params[6] = { LKL_CLOCK_REALTIME, (long)&now };
	static const char node[] = "/gx-root-disk", mnt[] = "/gx-root";
	long mknod_args[6] = { LKL_AT_FDCWD, (long)node, LKL_S_IFBLK | 0600 };
	FsFileSystem *sd = fsdevGetDeviceFileSystem("sdmc");
	uint32_t dev = 0;
	int ret, net_ok = 0, disk_id = -1, argc;
	char **argv, *list;
	const char *first, *list_path;
	static char list_path_buf[64];

	(void)arg;
	memcpy(guest_env, guestenv_default, sizeof(char *) * GUESTENV_COUNT);
	guest_env[GUESTENV_COUNT] = "NX2_HOST_IN=3";
	guest_env[GUESTENV_COUNT + 1] = "NX2_HOST_OUT=4";
	stage_begin("kernel");
	lkl_host_ops.virtio_devices = lkl_virtio_devs;
	lkl_host_ops.print = kernel_print;
	kernel_thread_create = lkl_host_ops.thread_create;
	lkl_host_ops.thread_create = create_kernel_thread;
	kernel_thread_join = lkl_host_ops.thread_join;
	lkl_host_ops.thread_join = join_kernel_thread;
	ret = lkl_init(&lkl_host_ops);
	if (!ret)
		net_ok = !net_add();
	if (!sd || R_FAILED(fsFsOpenFile(sd, SD_APP_DIR "/rootfs.ext4", FsOpenMode_Read, &root_file)))
		fail_run("no " ROOT_IMAGE);
	root_open = 1;
	disk_id = lkl_disk_add(&root_disk);
	if (disk_id < 0)
		fail_run("the root image is not a disk");
	if (hostfs_nx_init())
		host_log("gx: the SD card cannot be shared with the kernel\n");
	if (!ret)
		ret = lkl_start_kernel("mem=" KERNEL_MEM " loglevel=4 nohz=off");
	stage_end("kernel", ret);
	if (ret)
		fail_run("the kernel did not start");
	kernel_up = 1;
	lkl_syscall(__lkl__NR_clock_settime, params);
	if (net_ok)
		net_up();

	// By hand rather than with lkl_mount_dev(): LKL's wrappers pass the
	// device number as a 16-bit dev_t, which loses the virtio disk's major
	// number (Chromium NX).
	stage_begin("root");
	ret = lkl_get_virtio_blkdev(disk_id, 0, &dev);
	mknod_args[3] = dev;
	if (!ret)
		ret = lkl_syscall(__lkl__NR_mknodat, mknod_args);
	if (!ret)
		ret = lkl_sys_mkdir(mnt, 0755);
	if (!ret)
		ret = lkl_sys_mount((char *)node, (char *)mnt, "ext4", LKL_MS_RDONLY, NULL);
	if (!ret)
		ret = lkl_sys_chroot(mnt);
	if (!ret)
		ret = lkl_sys_chdir("/");
	stage_end("root", ret);
	if (ret)
		fail_run("the root image could not be mounted");
	populate_root();
	mount_app_dirs();
	{
		// The engine's logs/ in memory: its login token never reaches
		// the card (ADR 0018, rule 4).
		int r = enginelogs_mount("/mnt/game");

		log_printf("gx: /mnt/game/logs in memory (tmpfs, %s): %s\n", ENGINELOGS_SIZE,
			   r < 0 ? lkl_strerror(r) : "mounted");
	}
	guestenv_make_dirs(make_dir);
	empty_cache_tmp();
	gx_set_cpus(core_count);
	for (int i = 0; i <= GX_FD_HOST_LAST; i++)
		if (lkl_sys_open("/tmp/.stdio", LKL_O_RDWR | LKL_O_CREAT, 0644) != i)
			fail_run("no descriptors for stdio");
	if (hostpipes_start(pipe_line))
		fail_run("no host pipes");
	if (host_thread_start(ui_sender, NULL))
		fail_run("no thread for the UI's lines");
	// fd 3 stays open: the protocol driver answers on it.
	hostpipes_close(0);

	if (gmem_init())
		fail_run("no guest address space");
	report_budgets("before the first program");
	{
		// A test run may name another list on the card (Phase 7's
		// x86-64 tests); the image's /etc/console.txt otherwise.
		char *selector = read_guest_text(RUNLIST_SELECTOR);

		list_path = runlist_choose(TEST_LIST, selector, list_path_buf, sizeof(list_path_buf));
		free(selector);
	}
	list = read_guest_text(list_path);
	if (!list || (status_total = runlist_load(list, guest_env)) <= 0)
		fail_run("no test list");
	runlist_set_driver(drive_start, drive_finish);
	first = runlist_first(&argc, &argv);
	log_printf("gx: %d programs in %s\n", status_total, list_path);
	gx_exec(first, argc, argv, runlist_envp());
	log_printf("gx: %s could not be started\n", first);
	runlist_exited(127);
	host_exit(1);
}

// The kernel's memory, asked on a thread of its own when the watchdog says
// so: a kernel that has stopped never answers, and whoever asks waits with it
// (console run 3: the heartbeat itself stopped there). As Chromium NX's
// kernel_probe, at 8652bc7.
static volatile int kernel_asked;
static volatile uint64_t kernel_asked_ns, kernel_answered_ms;

static void kernel_probe(void *arg)
{
	(void)arg;
	while (!finished) {
		if (kernel_asked && kernel_up) {
			gx_report_kernel_memory();
			kernel_answered_ms = (clock_ns() - kernel_asked_ns) / 1000000;
			log_printf("gx: the kernel answered in %lu ms\n", (unsigned long)kernel_answered_ms);
			log_flush();
			kernel_asked = 0;
		}
		svcSleepThread(100000000ULL);
	}
}

// Every 10 s: the budgets and the log to the card (C1: what is on the card
// is all a silent end leaves).
static void watchdog(void *arg)
{
	uint64_t last = clock_ns(), last_all = 0;

	(void)arg;
	for (int seconds = 10; !finished; seconds += 10) {
		uint64_t now, waiting_ms = 0;
		int stuck;

		svcSleepThread(10000000000ULL);
		bury_threads();
		log_printf("gx: after %d s\n", seconds);
		report_budgets("now");
		jit_service_report("now");
		nx_av_heartbeat();
		log_flush();
		// What a stopped download needs said (three console runs with a
		// login stopped with the screen): the screen, the card, the
		// network, the threads that wait, and which host thread runs.
		// Each part is flushed before the next: one that hangs names
		// itself (C1).
		if (ui_active)
			gui_nx_report();
		hostfs_nx_card_report();
		hostfs_nx_report();
		nat_report();
		log_flush();
		gx_report_threads();
		log_flush();
		now = clock_ns();
		if (kernel_asked)
			waiting_ms = (now - kernel_asked_ns) / 1000000;
		// The kernel stopped answering: every thread, where it is, once a
		// minute at most.
		stuck = waiting_ms >= 15000 && now - last_all >= 60000000000ULL;
		if (stuck)
			last_all = now;
		report_host_threads(now - last, stuck);
		last = now;
		log_flush();
		if (!kernel_up)
			continue;
		if (kernel_asked) {
			log_printf("gx: the kernel has not answered for %lu ms\n", (unsigned long)waiting_ms);
		} else {
			kernel_asked_ns = clock_ns();
			kernel_asked = 1;
		}
		log_flush();
	}
}

// ---------- main ----------

// Whether the card's data/nx2-test/list.txt names the display list (read
// here, before the runtime: it decides whether the login UI runs at all).
static int display_list(void)
{
	char line[40] = "";
	FILE *f = fopen(APP_DIR "/data/nx2-test/list.txt", "r");

	if (!f)
		return 0;
	if (!fgets(line, sizeof(line), f))
		line[0] = 0;
	fclose(f);
	line[strcspn(line, "\r\n")] = 0;
	return !strcmp(line, "display");
}

// The UI's "Save a report": the previous session's log, filtered again, to
// the first free logs/report-N.txt (ADR 0019).
static int save_report(char *where, size_t cap)
{
	char path[128];

	log_flush();
	for (int n = 1; n < 100; n++) {
		struct stat st;

		snprintf(path, sizeof(path), APP_DIR "/logs/report-%d.txt", n);
		if (stat(path, &st) == 0)
			continue;
		if (session_save_report(LOG_PATH, path))
			break;
		snprintf(where, cap, SD_APP_DIR "/logs/report-%d.txt", n);
		log_printf("gx: report on the previous session saved as %s\n", path);
		return 0;
	}
	log_printf("gx: the report on the previous session could not be saved\n");
	return -1;
}

// The loading screen's count line (ADR 0031): Box64's publishes of new code
// so far (one per translated block, and a few small ones that link blocks
// up) and their bytes, from the jit namespace's statistics.
static void loading_counts(unsigned long long *blocks, unsigned long long *bytes)
{
	struct nx2host_jit_stats st;

	jit_service_stats(&st);
	*blocks = st.publishes;
	*bytes = st.published;
}

int main(int argc, char **argv)
{
	static Thread watchdog_thread, probe_thread;
	static char version[64], last_words[512];
	gui_nx_config gui = { .send = ui_send, .version = version, .app_dir = APP_DIR, .save_report = save_report,
			      .loading_counts = loading_counts, .display_wanted = nx_av_display_wanted,
			      .display_released = nx_av_display_released };
	int ui;
	long long log_offset;
	struct stat log_st;

	(void)argc;
	(void)argv;
	start_ns = clock_ns();
	cores_init();
	mutexInit(&console_lock);
	mutexInit(&ended_lock);
	mutexInit(&known_lock);
	gx_know_thread(envGetMainThreadHandle(), "main");
#ifdef __SWITCH2__
	// Before any thread: their stacks go anywhere in the stack region.
	images_reserve();
#else
	// The Switch 1 would let gx take faults and make memory writable and
	// executable by turns (Chromium NX does); this host does as on the
	// Switch 2 instead, so both consoles run the guest's code the same way:
	// W+X refused (C1), and cntvct_el0 reads rewritten (C4).
	gx_refuse_wx = 1;
	gx_patch_counter = 1;
#endif
	mkdir(APP_DIR, 0777);
	mkdir(APP_DIR "/logs", 0777);
	mkdir(APP_DIR "/data", 0777);
	log_init(since_start);
	// Where this session's lines begin in the log (it is appended to).
	log_offset = stat(LOG_PATH, &log_st) ? 0 : (long long)log_st.st_size;
	log_open_file(LOG_PATH);
	log_printf("Toontown-Rewritten-NX (unofficial) Phase 11 build %s for the %s: %d cores (mask %#lx), "
		   "host heap %lu MB, kernel %s\n", TTR_COMMIT, CONSOLE_NAME, core_count, (unsigned long)cores,
		   HOST_HEAP >> 20, KERNEL_MEM);
	// The last-session record (ADR 0019): read the previous one, then
	// write this one's start. C1: a fault leaves only what is on the card.
	session_set_logger(log_printf);
	session_load_ui(APP_DIR "/data/ui.json");
	session_begin(APP_DIR "/data/last-session.json", TTR_COMMIT, log_offset, ms_since_start);
	if (session_previous())
		log_printf("gx: the previous session %s after \"%s\" (exit %d; its log from byte %lld)\n",
			   session_previous_silent() ? "stopped silently" : "ended", session_previous_stage(),
			   session_previous_exit(), session_previous_log_offset());
	if (session_previous_words(last_words, sizeof(last_words)))
		gui.last_session = last_words;
	log_printf("gx: game log %s\n", session_game_log() ? "on" : "off");
	bridge_init(bridge_log, bridge_info);
	bridge_set_secret(log_add_secret);
	// Phase 10: staged JIT regions for Box64's recompiler (ADR 0025).
	nx_jit_start();
	nx_av_init();
	gq_init(&ui_out);
	gui_nx_prepare();
	// The watchdog above the kernel's threads and the UI (0x2C, not
	// time-sliced): one of them that keeps a core must not silence the
	// heartbeat. It only sleeps, reads counters and writes the log.
	if (R_SUCCEEDED(threadCreate(&watchdog_thread, watchdog, NULL, NULL, 0x10000, WATCHDOG_PRIO, -2))) {
		svcSetThreadCoreMask(watchdog_thread.handle, -3, cores);
		gx_know_thread(watchdog_thread.handle, "watchdog");
		threadStart(&watchdog_thread);
	}
	if (R_SUCCEEDED(threadCreate(&probe_thread, kernel_probe, NULL, NULL, 0x10000, GUEST_PRIO, -2))) {
		svcSetThreadCoreMask(probe_thread.handle, -3, cores);
		gx_know_thread(probe_thread.handle, "probe");
		threadStart(&probe_thread);
	}
	// Everything runs on created threads: on the main thread of a homebrew,
	// threadGetSelf() is not what LKL needs (Chromium NX).
	if (start_thread(run, NULL, MAIN_STACK, "run"))
		log_printf("gx: cannot start the runtime\n");
	snprintf(version, sizeof(version), "0.8.0 (%.12s)", TTR_COMMIT);
	if (display_list()) {
		// Phase 8's display, input and audio tests: no login, the screen
		// is the guest's from the start.
		log_printf("gx: the display list: no login UI\n");
		nx_av_start(cores, 0);
		while (appletMainLoop() && !finished) {
			nx_av_poll_mode();
			svcSleepThread(50000000ULL);
		}
		log_printf("gx: tests done: %d passed, %d failed, of %d\n", status_total - status_failed, status_failed,
			   status_total);
		ui = 0;
	} else {
		ui = gui_nx_run(&gui);
	}
	if (ui == 1) {
		// The game's turn: sound and controls are the guest's now; the
		// screen stays the loading screen's (ADR 0031) until the game's
		// first GL call asks for it. The test list ends when the stub
		// engine does; then back to the HOME menu (C9).
		int ui_end = -1;

		log_printf("gx: handed over; the loading screen stays until the game asks for the screen\n");
		nx_av_start(cores, 1);
		while (appletMainLoop() && !finished) {
			nx_av_poll_mode();
			if (ui_end < 0 && (ui_end = gui_nx_poll_end()) >= 0)
				log_printf("gx: the loading screen is gone (%s)\n", ui_end ? "the game has the screen"
										   : "closed");
			if (ui_end == 0)
				break;
			svcSleepThread(50000000ULL);
		}
		if (finished && ui_end < 0 && (exit_code || status_failed)) {
			// The game failed before it took the screen: its last lines stay
			// on the loading screen until a button closes it. (A clean end
			// there is the stub engine of a test list: no wait.)
			log_printf("gx: the game ended behind the loading screen (exit %d)\n", exit_code);
			gui_nx_game_ended();
			while (appletMainLoop() && (ui_end = gui_nx_poll_end()) < 0)
				svcSleepThread(50000000ULL);
		}
		if (!finished && ui_end != 0) {
			// The system closed the app (HOME's close, the power menu)
			// while the game ran: the next start says so.
			log_printf("gx: the system closed the app while the game ran\n");
			session_end(SESSION_EXIT_CLOSED);
		}
		log_printf("gx: tests done: %d passed, %d failed, of %d\n", status_total - status_failed, status_failed,
			   status_total);
	} else if (ui < 0) {
		// No display: say so on the text console (the GPU is not in use).
		PadState pad;
		consoleInit(NULL);
		padConfigureInput(8, HidNpadStyleSet_NpadStandard);
		padInitializeAny(&pad);
		printf("Toontown-Rewritten-NX (unofficial) %s\n\nThe display could not start. The log is %s\n\n"
		       "Press + to quit.\n", TTR_COMMIT, LOG_PATH);
		consoleUpdate(NULL);
		while (appletMainLoop()) {
			padUpdate(&pad);
			if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
				break;
			svcSleepThread(50000000ULL);
		}
		consoleExit(NULL);
	}
	// Quit from the UI or a test list's end; host_exit() wrote its own.
	session_end(0);
	log_printf("gx: quit\n");
	log_flush();
	leave();
	return 0;
}
