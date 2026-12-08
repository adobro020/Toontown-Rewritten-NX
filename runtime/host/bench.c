// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the gx host layer and entry point for the PC bench:
// aarch64 Linux, natively in docker/bench-arm64 on Apple silicon (no
// qemu-user: the container is arm64 and the guest's code runs as it is).
//
// Derived from Chromium NX gx/host_posix.c at 8652bc7 (GPL-2.0; THIRD_PARTY.md):
// memory, threads, locks, the network, the root filesystem and the crash
// report are upstream's; the browser's parts (EGL/GLES for the guest, sound,
// Wayland, the debugging pipe, video, file export) are left out. Added here:
//   - nx2-like mode (-x, or GX_NX2LIKE=1): the console's constraints and
//     budgets, enforced loudly (ADR 0010);
//   - the hostcall bridge (host/bridge/), the descriptors the host gives the
//     guest (runtime/ext/hostpipes.c), a test list run in one process
//     (runtime/ext/runlist.c);
//   - guest stdout/stderr and gx's messages go to the host log
//     (host/platform/log.c), through its redaction filter (rule 4);
//   - Phase 8: the GL, audio and input services (host/bridge/av.h) over
//     Mesa's surfaceless EGL, a file sink and a script (bench_av.c).
//
// usage: gx-bench [options] <root> <program> [args...]
//        gx-bench [options] -L <list file> <root>
//   <root>  an ext4 image mounted read-only as /, or a host directory copied
//           into the kernel's memory as /
//   -t      trace the guest's syscalls        -n  give the kernel a network (nat.c)
//   -x      nx2-like mode                     -c <n>  tell the guest of n processors
//   -e <name>=<value>  add to the guest's environment
//   -m <host dir>:<guest dir>  mount a host directory with hostfs (as the
//           console mounts data/, game/ and cache/ of the SD card)
//   -p      fds 0, 3, 4 are pipes to the host; -i <text> is written to fd 0
//           and to fd 3, then both are closed; lines on fd 4 go to the log.
//           With -L, fd 3 stays open for the protocol driver of a program
//           with a script (runlist.c, protodrive.c)
//   -P      as -p, but this program's stdin is relayed to the guest's fd 3
//           and every line the guest writes to fd 4 goes to this program's
//           stdout (tools/drive.py's gx transports; the log is then -l's)
//   -l <file>  the log (default: standard error)
//   -L <file>  run the programs of a list one after the other (runlist.c)
//              (-L auto: the list the console would choose, runlist_choose())
//   -D WxH, -A <file>, -K <script>, -k <profile>, -G  the display, audio
//           sink, input script, controller profile and GL call log of the
//           guest's display, audio and input shims (Phase 8, bench_av.c)
//   -V <port>  the live view: the window in a browser, keyboard and mouse
//           back (Phase 9 rehearsal, bench_view.c)
//   -R      the last-session record and data/ui.json's game log switch,
//           as on the console (Phase 9, ADR 0019; needs -m dir:/mnt/data)
//   -S <ip:port>  the log also to a TCP log server, as the console's sink
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include <lkl.h>
#include <lkl_host.h>
#include "gx.h"
#include "nat.h"
#include "gxext.h"
#include "budget.h"
#include "hostpipes.h"
#include "runlist.h"
#include "guestenv.h"
#include "protodrive.h"
#include "cachetmp.h"
#include "enginelogs.h"
#include "session.h"
#include "bridge.h"
#include "log.h"
#include "bench_av.h"
#include "bench_jit.h"
#include "jit.h"
#include "rolimit.h"
#include "netaddr.h"
#include "tapnet.h"

// ---------- the console's numbers (ADR 0010) ----------

#define NX2_IMAGE_WINDOW (1280UL << 20)   // of the stack region, at most (Chromium NX)
#define NX2_IMAGE_POOL (512UL << 20)      // of the host heap H = 2 GiB
#define NX2_GUEST_DATA (6976UL << 20)     // 8,512 MiB measured with H = 512 MiB, less 1.5 GiB
#define NX2_PHYSICAL_LOW (768UL << 20)    // "memory left that is short" (Chromium NX)
#define NX2_MAX_BLOCKS 8000UL             // kernel memory blocks, gaps counted (Phase 1: refused at ~10,460)
// Live code mappings: RO's records for this program (rolimit.h, ADR 0027).
// 512 (RO refused the 513th in the Phase 3 console run) unless
// GX_KAIHEN_PROTOCOL names a kaiHEN whose HEN protocol has the shared table
// (14 and up: 3584), as the console host learns it from HEN at start.
static unsigned long nx2_max_code = RO_JIT_LEGACY;
#define NX2_MAX_CODE nx2_max_code
#define KERNEL_MEM "256M"

// The Switch 1's (ADR 0032), with GX_CONSOLE=1 in nx2-like mode
// (tests/bench/gx-a57.sh): one pool of the heap for the guest's data and
// images, at most what newlib's malloc gives at once (runtime/host/nx.c,
// POOL_MAX), and "short" below a quarter of it, as nx.c says.
#define NX1_POOL ((2048UL - 16) << 20)

static int nx2like;
static int console_1;   // GX_CONSOLE=1: the Switch 1's memory
static uint64_t start_ns;

// ---------- logging ----------

static uint64_t clock_since_start(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ULL + ts.tv_nsec - start_ns;
}

static uint64_t ms_since_start(void)
{
	return clock_since_start() / 1000000ULL;
}

// -R: the last-session record and ui.json in the folder mounted on
// /mnt/data, as the console keeps them in sdmc:/switch/Toontown-Rewritten-NX/data (ADR
// 0019). Without -R the game log is on and no record is written: the bench's
// other runs keep every line, as before Phase 9.
static char record_path[512], ui_path[512];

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

// Guest stdout (fd 1) and stderr (fd 2): assembled into lines per descriptor
// (so the two do not interleave mid-line), then to the log as "[1] text" /
// "[2] text". The test list sees every line; after the handoff the log
// sees the engine's only with the game log on (ADR 0019).
static pthread_mutex_t console_lock = PTHREAD_MUTEX_INITIALIZER;
static char console_line[3][1024];
static size_t console_len[3];

static void console_flush_locked(int fd)
{
	console_line[fd][console_len[fd]] = 0;
	runlist_line(console_line[fd]);
	if (session_keep_console_line())
		log_printf("[%d] %s\n", fd, console_line[fd]);
	console_len[fd] = 0;
}

void host_console_write(int fd, const void *buf, size_t len)
{
	const char *p = buf;

	if (fd != 1 && fd != 2)
		return;
	pthread_mutex_lock(&console_lock);
	for (size_t i = 0; i < len; i++) {
		if (p[i] == '\n') {
			console_flush_locked(fd);
			continue;
		}
		console_line[fd][console_len[fd]++] = p[i];
		if (console_len[fd] == sizeof(console_line[fd]) - 1)
			console_flush_locked(fd);
	}
	pthread_mutex_unlock(&console_lock);
}

static void console_flush_all(void)
{
	pthread_mutex_lock(&console_lock);
	for (int fd = 1; fd <= 2; fd++)
		if (console_len[fd])
			console_flush_locked(fd);
	pthread_mutex_unlock(&console_lock);
}

// ---------- budgets and violations ----------

// What was asked for that the console cannot give (C2, C3), counted in both
// modes (Phase 7's criterion is that a run asks for none): memory writable
// and executable at once, code among the data, shared memory.
static unsigned long asked_wx, asked_code_in_data, asked_shared;

static void report_budgets(const char *when)
{
	struct budget_peaks b;

	budget_get(&b);
	log_printf("gx: budgets %s: kernel blocks %lu (at most %lu of %lu), code mappings %lu (at most %lu "
		   "of %lu), data %lu MB (at most %lu), image pool %lu MB (at most %lu)%s\n",
		   when, b.blocks, b.blocks_peak, NX2_MAX_BLOCKS, b.code, b.code_peak, NX2_MAX_CODE,
		   (unsigned long)(b.data >> 20), (unsigned long)(b.data_peak >> 20),
		   (unsigned long)(b.images >> 20), (unsigned long)(b.images_peak >> 20),
		   nx2like ? " [nx2-like]" : "");
	log_printf("gx: constraints %s: asked for memory writable and executable %lu, code among data %lu, "
		   "shared memory %lu\n", when, asked_wx, asked_code_in_data, asked_shared);
}

// A run ended by SIGTERM or SIGINT (timeout(1) in the bench's long runs,
// Ctrl-C in make bench-play, docker stop) says what it reached before it
// goes: the budgets and the av counts, as a normal exit does. The signals
// are blocked in every thread and taken here (a handler could not log).
static sigset_t stop_signals;

static void stopper(void *arg)
{
	int sig = 0;

	(void)arg;
	if (sigwait(&stop_signals, &sig))
		return;
	log_printf("gx: stopped by signal %d\n", sig);
	report_budgets("when stopped");
	bench_av_report();
	log_flush();
	_exit(128 + sig);
}

static const char *const constraint_text[] = {
	[1] = "a fault ends the process without a word",
	[2] = "executable memory only through RO, never writable and executable",
	[3] = "no shared memory",
	[4] = "reading cntvct_el0 ends the process",
	[6] = "the kernel stops serving the process at about ten thousand memory blocks",
};

static void violation_exit(int c) __attribute__((noreturn));
static void violation_exit(int c)
{
	console_flush_all();
	report_budgets("at the violation");
	log_printf("nx2like: C%d violated (%s): ending the run\n", c,
		   c > 0 && c <= 6 && constraint_text[c] ? constraint_text[c] : "?");
	log_flush();
	_exit(100 + c);
}

// The staged JIT's rules (Phase 10): executable memory only as RO gives it
// and as kaiHEN says to use it (C2).
static void jit_violation(void)
{
	violation_exit(2);
}

void host_violation(int constraint, const char *what, uint64_t addr, uint64_t len)
{
	static int said[10];

	if (constraint == 2)
		asked_wx++;
	if (nx2like) {
		log_printf("nx2like: C%d: %s at %#lx (+%#lx)\n", constraint, what, (unsigned long)addr,
			   (unsigned long)len);
		violation_exit(constraint);
	}
	if (constraint >= 0 && constraint < 10 && !said[constraint]++)
		log_printf("gx: C%d: %s at %#lx (+%#lx); refused or served as gx can (the console "
			   "would not)\n", constraint, what, (unsigned long)addr, (unsigned long)len);
}

// After every change of the host's mappings.
static void check_budgets(void)
{
	struct budget_peaks b;

	if (!nx2like)
		return;
	budget_get(&b);
	if (b.blocks > NX2_MAX_BLOCKS) {
		log_printf("nx2like: C6: %lu kernel memory blocks, more than %lu\n", b.blocks, NX2_MAX_BLOCKS);
		violation_exit(6);
	}
	if (b.code > NX2_MAX_CODE) {
		log_printf("nx2like: C2: %lu code mappings, more than %lu\n", b.code, NX2_MAX_CODE);
		violation_exit(2);
	}
}

// C4: code about to run that still reads the virtual counter. gx rewrites it
// in what it loads (gx_patch_counter); what reaches here unrewritten was made
// executable some other way (code the guest wrote itself).
static void check_counter_reads(const void *addr, size_t len)
{
	const uint32_t *w = addr;

	for (size_t i = 0; i < len / 4; i++)
		if ((w[i] & 0xFFFFFFE0u) == 0xD53BE040u) {
			log_printf("nx2like: C4: mrs x%u, cntvct_el0 at %p in code made executable\n",
				   (unsigned)(w[i] & 31), (void *)&w[i]);
			violation_exit(4);
		}
}

// ---------- memory ----------

static char *reserved;
static size_t reserved_len;
static uint64_t data_start(void);

// nx2-like: the console's widest layout (Phase 4: a launch put the stack and
// alias regions 392 GB apart). The images at the bottom of the arena, the
// data in its top NX2_ALIAS_REGION, and between them a hole of nearly 380 GB
// that gx must never touch, as the console host reports its hole.
#define NX2_ALIAS_REGION (128UL << 30)

int host_reserved_hole(int index, void **addr, size_t *len)
{
	uint64_t from = (uint64_t)reserved + NX2_IMAGE_WINDOW;

	if (!nx2like || index > 0 || !reserved)
		return 0;
	*addr = (void *)from;
	*len = data_start() - from;
	return 1;
}

// Where the arena is asked for: from 4 GB up. Left to the kernel, a 512 GB
// reservation lands at the top of the 48-bit space (0xf0f0... seen), where
// no console address ever is (Switch 2's are all below 2^39), and above
// x86-64's canonical user half (2^47): Box64's x86 programs (Phase 7) would
// hold pointers no x86 CPU could. Nothing below 4 GB, as on the console,
// where the guest's regions lie wherever the kernel put them.
#define BENCH_ARENA_HINT (4UL << 30)

void *host_reserve(size_t *len)
{
	void *p = mmap((void *)BENCH_ARENA_HINT, *len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
		       -1, 0);

	reserved = p == MAP_FAILED ? NULL : p;
	reserved_len = reserved ? *len : 0;
	if (reserved && budget_init((uint64_t)reserved, reserved_len, (uint64_t)reserved,
				    (uint64_t)reserved + (nx2like ? NX2_IMAGE_WINDOW : reserved_len)))
		return NULL;
	if (reserved && nx2like)
		log_printf("gx: layout: programs and libraries at 0 GB, data at %lu-%lu GB, window %lu GB "
			   "(the console's widest)\n", (unsigned long)((data_start() - (uint64_t)reserved) >> 30),
			   (unsigned long)(reserved_len >> 30), (unsigned long)(reserved_len >> 30));
	return reserved;
}

// Plain: data and images anywhere (upstream). nx2-like: the images in a
// window of the console's size at the start, data in the top 128 GB, with
// the widest gap the console can give between them (host_reserved_hole()).
void host_arena_window(int kind, uint64_t *start, uint64_t *end)
{
	*start = (uint64_t)reserved;
	*end = (uint64_t)reserved + reserved_len;
	if (!nx2like)
		return;
	if (kind == GX_ARENA_IMAGES)
		*end = (uint64_t)reserved + NX2_IMAGE_WINDOW;
	else
		*start = data_start();
}

static uint64_t data_start(void)
{
	return (uint64_t)reserved + reserved_len - NX2_ALIAS_REGION;
}

static int writable_and_executable(int prot)
{
	return (prot & (PROT_WRITE | PROT_EXEC)) == (PROT_WRITE | PROT_EXEC);
}

// What the console host refuses (Chromium NX host_nx.c, data_commit() and
// host_protect()): code in the data window, and memory past its pools.
static int console_refuses(void *addr, size_t len, int prot, int committing)
{
	enum budget_window w = budget_window_of((uint64_t)addr);
	struct budget_peaks b;
	static int said_code;

	if (w == BUDGET_DATA && (prot & PROT_EXEC))
		asked_code_in_data++;
	if (!nx2like)
		return 0;
	if (w == BUDGET_DATA && (prot & PROT_EXEC)) {
		if (!said_code++)
			log_printf("gx: code asked for among data at %p: the console has none outside the "
				   "images (C2); refused\n", addr);
		return 1;
	}
	if (!committing)
		return 0;
	budget_get(&b);
	if (w == BUDGET_IMAGES && b.images + len > NX2_IMAGE_POOL) {
		log_printf("gx: out of memory for programs and libraries (%lu KB asked, %lu KB left; C5)\n",
			   (unsigned long)(len >> 10), (unsigned long)((NX2_IMAGE_POOL - b.images) >> 10));
		return 1;
	}
	if (console_1 && (w == BUDGET_DATA || w == BUDGET_IMAGES) && b.data + b.images + len > NX1_POOL) {
		log_printf("gx: out of guest memory: %lu KB asked, %lu MB left of the Switch 1's pool (C5)\n",
			   (unsigned long)(len >> 10), (unsigned long)((NX1_POOL - b.data - b.images) >> 20));
		return 1;
	}
	if (w == BUDGET_DATA && b.data + len > NX2_GUEST_DATA) {
		log_printf("gx: out of guest memory: %lu KB asked, %lu MB left (C5)\n", (unsigned long)(len >> 10),
			   (unsigned long)((NX2_GUEST_DATA - b.data) >> 20));
		return 1;
	}
	return 0;
}

int host_commit(void *addr, size_t len, int prot)
{
	asked_wx += writable_and_executable(prot);
	if (writable_and_executable(prot) || console_refuses(addr, len, prot, 1) || mprotect(addr, len, prot))
		return -1;
	budget_mapped((uint64_t)addr, len, 1, prot);
	check_budgets();
	return 0;
}

int host_protect(void *addr, size_t len, int prot)
{
	asked_wx += writable_and_executable(prot);
	if (writable_and_executable(prot) || console_refuses(addr, len, prot, 0) || mprotect(addr, len, prot))
		return -1;
	if (nx2like && (prot & PROT_EXEC))
		check_counter_reads(addr, len);
	budget_mapped((uint64_t)addr, len, 1, prot);
	check_budgets();
	return 0;
}

int host_decommit(void *addr, size_t len)
{
	// A fresh mapping drops the pages, so the next commit reads zeroes.
	void *p = mmap(addr, len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0);

	if (p == MAP_FAILED)
		return -1;
	budget_mapped((uint64_t)addr, len, 0, 0);
	// Unmapping the middle of a run makes a gap: two blocks more (C6).
	check_budgets();
	return 0;
}

int host_memory_low(void)
{
	const char *low = getenv("GX_MEMORY_LOW");
	struct budget_peaks b;

	if (!nx2like)
		return low && *low == '1';
	budget_get(&b);
	if (console_1)
		return b.data + b.images > NX1_POOL / 4 * 3;
	return b.data + NX2_PHYSICAL_LOW > NX2_GUEST_DATA || b.images > NX2_IMAGE_POOL / 8 * 7;
}

// The console has no shared memory (C3): none in nx2-like mode, as there.
size_t host_shared_chunk(void) { return 16UL << 20; }

int host_shared_new(size_t len)
{
	int fd;

	asked_shared++;
	if (nx2like)
		return -1;
	fd = memfd_create("gx-shared", MFD_CLOEXEC);
	if (fd >= 0 && ftruncate(fd, len)) {
		close(fd);
		fd = -1;
	}
	return fd;
}

int host_shared_map(int handle, void *addr, size_t len, int prot)
{
	if (mmap(addr, len, prot, MAP_SHARED | MAP_FIXED, handle, 0) == MAP_FAILED)
		return -1;
	budget_mapped((uint64_t)addr, len, 1, prot);
	return 0;
}

void host_shared_unmap(int handle, void *addr, size_t len)
{
	(void)handle;
	host_decommit(addr, len);
}

void host_shared_free(int handle) { close(handle); }

void host_flush_icache(void *addr, size_t len)
{
	__builtin___clear_cache((char *)addr, (char *)addr + len);
}

// ---------- threads ----------

struct start {
	void (*fn)(void *);
	void *arg;
};

static void *thread_start(void *p)
{
	struct start s = *(struct start *)p;

	free(p);
	s.fn(s.arg);
	return NULL;
}

int host_thread_start(void (*fn)(void *), void *arg)
{
	struct start *s = malloc(sizeof(*s));
	pthread_attr_t attr;
	pthread_t t;
	int ret;

	if (!s)
		return -1;
	s->fn = fn;
	s->arg = arg;
	pthread_attr_init(&attr);
	// Host functions called for the guest run on it too (gx_hostcall).
	pthread_attr_setstacksize(&attr, 8 << 20);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	ret = pthread_create(&t, &attr, thread_start, s);
	pthread_attr_destroy(&attr);
	if (ret)
		free(s);
	return ret;
}

void host_thread_exit(void) { pthread_exit(NULL); }
void host_yield(void) { sched_yield(); }
void host_in_kernel(int in) { (void)in; }
int host_thread_priority(uint64_t thread, int level) { (void)thread; (void)level; return 0; }
uint64_t host_thread_self(void) { return (uint64_t)pthread_self(); }

uint64_t host_thread_cpu_ns(uint64_t thread)
{
	struct timespec ts = { 0 };
	clockid_t clock;

	if (pthread_getcpuclockid((pthread_t)thread, &clock) || clock_gettime(clock, &ts))
		return 0;
	return (uint64_t)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
}

struct host_lock { pthread_mutex_t m; };
struct host_cond { pthread_cond_t c; };

struct host_lock *host_lock_new(void)
{
	struct host_lock *l = malloc(sizeof(*l));

	if (!l)
		abort();
	pthread_mutex_init(&l->m, NULL);
	return l;
}

void host_lock_acquire(struct host_lock *l) { pthread_mutex_lock(&l->m); }
void host_lock_release(struct host_lock *l) { pthread_mutex_unlock(&l->m); }

struct host_cond *host_cond_new(void)
{
	struct host_cond *c = malloc(sizeof(*c));
	pthread_condattr_t attr;

	if (!c)
		abort();
	pthread_condattr_init(&attr);
	pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
	pthread_cond_init(&c->c, &attr);
	return c;
}

int host_cond_wait(struct host_cond *c, struct host_lock *l, int64_t ns)
{
	struct timespec ts;

	if (ns < 0)
		return pthread_cond_wait(&c->c, &l->m) ? 1 : 0;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	ts.tv_sec += ns / 1000000000LL;
	ts.tv_nsec += ns % 1000000000LL;
	if (ts.tv_nsec >= 1000000000L) {
		ts.tv_sec++;
		ts.tv_nsec -= 1000000000L;
	}
	return pthread_cond_timedwait(&c->c, &l->m, &ts) == ETIMEDOUT;
}

void host_cond_signal(struct host_cond *c) { pthread_cond_signal(&c->c); }

// ---------- the rest of the host layer ----------

void host_busy(int on) { (void)on; }

void host_random(void *buf, size_t len)
{
	for (size_t done = 0; done < len;) {
		ssize_t n = getrandom((char *)buf + done, len - done, 0);

		if (n > 0)
			done += n;
	}
}

uint64_t host_now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
}

uint64_t host_hwcap(int which)
{
	// HWCAP_CPUID (bit 11) would make glibc read ID registers with mrs,
	// which only a kernel that emulates them can answer.
	return which ? getauxval(AT_HWCAP2) : (getauxval(AT_HWCAP) & ~(1UL << 11));
}

// tramp.S calls these while a host call is traced: the GL call log (-G).
volatile int gx_hostcall_tracing;
void gx_hostcall_trace(void *fn) { bench_av_trace(fn); }

void *host_symbol(const char *name)
{
	return bridge_symbol(name);
}

void host_on_exec(void)
{
	// The program before has said all it will, under the old rule.
	console_flush_all();
	// The UI may have changed the switch since the start.
	if (ui_path[0])
		session_load_ui(ui_path);
	if (session_on_exec())
		log_printf("gx: the engine starts; its output %s\n",
			   session_game_log() ? "goes to the log (game log on)" : "is not kept (game log off)");
	bridge_on_exec();
}

static void bridge_log(int level, const char *text)
{
	static const char *const levels[] = { "info", "warn", "error", "?" };

	log_printf("guest %s: %s\n", levels[level & 3], text);
}

static void bridge_info(struct bridge_sys_info *out)
{
	struct budget_peaks b;

	budget_get(&b);
	out->threads = gx_thread_count();
	out->committed = gmem_committed();
	out->blocks = b.blocks;
	out->blocks_peak = b.blocks_peak;
	out->code = b.code;
	out->code_peak = b.code_peak;
	out->nx2like = nx2like;
	out->host = 1;
}

static int profile_mounted;

void host_exit(int code)
{
	console_flush_all();
	if (gx_trace)
		gmem_report();
	// Each program's counts, before a list's next program starts in place.
	bench_av_report();
	if (runlist_active()) {
		report_budgets("after the program");
		// Starts the next program in place, unless the list is done.
		runlist_exited(code);
		code = runlist_failures() ? 1 : 0;
	}
	// The engine run without a list (the bench's own runs).
	engine_log_copy();
	hostpipes_finish();
	jit_service_report("at exit");
	report_budgets("at exit");
	if (session_game_lines_dropped())
		log_printf("gx: %lu line(s) of the engine's output not kept (game log off)\n",
			   session_game_lines_dropped());
	session_end(code);
	log_printf("gx: exit %d\n", code);
	log_flush();
	if (profile_mounted) {
		long none[6] = { 0 };

		lkl_syscall(__lkl__NR_sync, none);
	}
	fflush(NULL);
	_exit(code);
}

// ---------- faults (C1) ----------

static void put_hex(const char *label, uint64_t v)
{
	char buf[96];
	int n = 0;

	while (label[n] && n < 60) {
		buf[n] = label[n];
		n++;
	}
	for (int shift = 60; shift >= 0; shift -= 4)
		buf[n++] = "0123456789abcdef"[(v >> shift) & 15];
	buf[n++] = '\n';
	if (write(2, buf, n) < 0)
		return;
}

static void put_text(const char *s)
{
	if (write(2, s, strlen(s)) < 0)
		return;
}

// Runs on a guest thread pointer: nothing here may touch host TLS before the
// thread pointer is the host's again. Writes straight to stderr: the log's
// lock may be held by the thread that faulted.
static void on_fault(int sig, siginfo_t *info, void *uctx)
{
	ucontext_t *uc = uctx;
	uint64_t pc = uc->uc_mcontext.pc, base = 0, tp, addr = (uint64_t)info->si_addr;
	int kind = gmem_describe(pc, &base);

	if (sig == SIGSEGV && !nx2like) {
		// Memory writable or executable by turns (gmem.c)? On the host's
		// thread pointer to find out.
		int fixed;

		__asm__ volatile("mrs %0, tpidr_el0" : "=r"(tp));
		for (int i = 0; i < GX_MAX_THREADS; i++)
			if (gx_tp_tab[i].guest_tp == tp && gx_tp_tab[i].thread)
				__asm__ volatile("msr tpidr_el0, %0" : : "r"(gx_tp_tab[i].thread->host_tp));
		fixed = gmem_fault(addr, addr == pc);
		__asm__ volatile("msr tpidr_el0, %0" : : "r"(tp));
		if (fixed)
			return;
	}
	if (sig == SIGSEGV && jit_service_owns_x(addr))
		put_text("nx2jit: a store to a JIT execute mapping: only RO writes there (C2)\n");
	if (nx2like)
		put_text("nx2like: C1: a fault in the guest (the console would end the process here "
			 "without a word)\n");
	put_hex("gx: fault, signal ", sig);
	put_hex("  address ", addr);
	put_hex("  pc      ", pc);
	if (kind) {
		put_hex(kind == 2 ? "  image   " : "  arena   ", base);
		put_hex("  offset  ", pc - base);
	} else {
		put_text("  (pc is in the host)\n");
	}
	put_hex("  lr      ", uc->uc_mcontext.regs[30]);
	put_hex("  sp      ", uc->uc_mcontext.sp);
	if (nx2like)
		put_text("nx2like: C1 violated (a fault ends the process without a word): ending the run\n");
	_exit(nx2like ? 101 : 128 + sig);
}

// ---------- the root and the mounts ----------

static int import_tree(const char *host, const char *guest)
{
	DIR *d = opendir(host);
	struct dirent *e;
	static char buf[1 << 16];

	if (!d) {
		log_printf("gx: cannot read %s\n", host);
		return -1;
	}
	while ((e = readdir(d))) {
		char hp[1024], gp[1024];
		struct stat st;

		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
			continue;
		snprintf(hp, sizeof(hp), "%s/%s", host, e->d_name);
		snprintf(gp, sizeof(gp), "%s/%s", guest, e->d_name);
		if (lstat(hp, &st))
			continue;
		if (S_ISDIR(st.st_mode)) {
			lkl_sys_mkdir(gp, 0755);
			import_tree(hp, gp);
		} else if (S_ISLNK(st.st_mode)) {
			char target[1024];
			ssize_t n = readlink(hp, target, sizeof(target) - 1);

			if (n > 0) {
				target[n] = 0;
				lkl_sys_symlink(target, gp);
			}
		} else if (S_ISREG(st.st_mode)) {
			int in = open(hp, O_RDONLY);
			int out = lkl_sys_open(gp, LKL_O_WRONLY | LKL_O_CREAT | LKL_O_TRUNC, st.st_mode & 0777);
			ssize_t n;

			if (in < 0 || out < 0) {
				log_printf("gx: cannot import %s (%d)\n", hp, out);
				if (in >= 0)
					close(in);
				if (out >= 0)
					lkl_sys_close(out);
				continue;
			}
			while ((n = read(in, buf, sizeof(buf))) > 0)
				lkl_sys_write(out, buf, n);
			close(in);
			lkl_sys_close(out);
		}
	}
	closedir(d);
	return 0;
}

static void populate_root(void)
{
	static const char *const dirs[] = { "/proc", "/sys", "/dev", "/tmp", "/run", "/root", "/mnt" };
	static const struct {
		const char *path;
		int minor;
	} nodes[] = {
		{ "/dev/null", 3 }, { "/dev/zero", 5 }, { "/dev/full", 7 },
		{ "/dev/random", 8 }, { "/dev/urandom", 9 },
	};

	for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++)
		lkl_sys_mkdir(dirs[i], 0755);
	lkl_sys_mount("proc", "/proc", "proc", 0, NULL);
	lkl_sys_mount("sysfs", "/sys", "sysfs", 0, NULL);
	// "tmpfs" is ramfs in a kernel without an MMU.
	lkl_sys_mount("tmpfs", "/dev", "tmpfs", 0, NULL);
	lkl_sys_mount("tmpfs", "/tmp", "tmpfs", 0, NULL);
	lkl_sys_mount("tmpfs", "/run", "tmpfs", 0, NULL);
	lkl_sys_mount("tmpfs", "/root", "tmpfs", 0, NULL);
	lkl_sys_mount("tmpfs", "/mnt", "tmpfs", 0, NULL);
	lkl_sys_mkdir("/dev/shm", 01777);
	for (size_t i = 0; i < sizeof(nodes) / sizeof(nodes[0]); i++)
		lkl_sys_mknod(nodes[i].path, LKL_S_IFCHR | 0666, 1 << 8 | nodes[i].minor);
}

// hostfs on the bench: the kernel's half is in LKL (runtime/lkl/hostfs), the
// host's half is the kernel's own fs/hostfs/hostfs_user.c compiled for this
// host (hostfs_posix.c), as hostfs_nx.c is for the console.
int hostfs_posix_init(int card);

#define MAX_MOUNTS 8
static struct {
	const char *host, *guest;
} mounts[MAX_MOUNTS];
static int mount_count;

static long make_dir(const char *path, int mode)
{
	return lkl_sys_mkdir(path, mode);
}

static int mount_host_dirs(void)
{
	// The kernel copies a whole page of mount options (copy_mount_options()),
	// and without an MMU nothing stops it at the end of a short string: the
	// options must sit in a page of their own.
	static char options[4096] __attribute__((aligned(4096)));

	for (int i = 0; i < mount_count; i++) {
		long ret;

		lkl_sys_mkdir(mounts[i].guest, 0755);
		snprintf(options, sizeof(options), "%s", mounts[i].host);
		ret = lkl_sys_mount("none", (char *)mounts[i].guest, "hostfs", 0, options);
		log_printf("gx: hostfs %s on %s: %s\n", mounts[i].host, mounts[i].guest,
			   ret ? lkl_strerror(ret) : "mounted");
		if (ret)
			return -1;
	}
	return 0;
}

// The engine's logs/ in memory, never on the card (ADR 0018); the console
// does the same.
static void mount_engine_logs(void)
{
	int ret = enginelogs_mount("/mnt/game");

	if (ret < 0)
		log_printf("gx: /mnt/game/logs in memory: %s\n", lkl_strerror(ret));
	else if (ret == 0)
		log_printf("gx: /mnt/game/logs in memory (tmpfs, %s)\n", ENGINELOGS_SIZE);
}

// ---------- the network ----------

static uint32_t host_resolver(void)
{
	FILE *f = fopen("/etc/resolv.conf", "r");
	struct in_addr addr = { 0 };
	char line[256], text[64];

	while (f && fgets(line, sizeof(line), f))
		if (sscanf(line, "nameserver %63s", text) == 1 && inet_aton(text, &addr))
			break;
	if (f)
		fclose(f);
	return addr.s_addr ? addr.s_addr : inet_addr("8.8.8.8");
}

// The guest card's address, one per install (ADR 0028; netaddr.h). Never
// logged: it identifies the install.
static const char *const netaddr_said[] = {
	"from data/net-address", "new, written to data/net-address", "new, for this run only (not written)",
};

// The NAT, and the install's card address (ADR 0028), from net_add to
// net_up: eth0 is a TAP device (ADR 0029, tapnet.h), made once the kernel
// runs.
static struct lkl_netdev *net_nat;
static uint8_t net_mac[6];

static int net_add(void)
{
	char path[1024] = "";
	enum netaddr_from from;

	// As the console keeps it in sdmc:/switch/Toontown-Rewritten-NX/data: the folder
	// mounted on /mnt/data, else an address for this run.
	for (int i = 0; i < mount_count; i++)
		if (!strcmp(mounts[i].guest, "/mnt/data"))
			snprintf(path, sizeof(path), "%s/net-address", mounts[i].host);
	from = netaddr_get(path[0] ? path : NULL, net_mac, host_random);
	log_printf("gx: the network card's address: %s\n", netaddr_said[from]);
	net_nat = nat_create(host_resolver(), 0, net_mac);
	if (!net_nat) {
		log_printf("gx: cannot start the NAT\n");
		return -1;
	}
	return 0;
}

static int net_up(void)
{
	int ifindex, ret;

	lkl_if_up(1);   // lo
	ifindex = tapnet_start(net_nat, net_mac);
	if (ifindex < 0)
		return ifindex;
	log_printf("gx: eth0 is a TAP device (ADR 0029)\n");
	ret = lkl_if_up(ifindex);
	if (!ret)
		ret = lkl_if_set_ipv4(ifindex, htonl(NAT_GUEST), NAT_PREFIX);
	if (!ret)
		ret = lkl_set_ipv4_gateway(htonl(NAT_GATEWAY));
	return ret;
}

// ---------- main ----------

static int relay;   // -P
static pthread_mutex_t relay_lock = PTHREAD_MUTEX_INITIALIZER;

static void pipe_line(const char *text)
{
	log_printf("fd%d: %s\n", GX_FD_HOST_OUT, text);
	session_protocol_line(text);
	if (relay) {
		// The protocol's lines, as the guest wrote them, to the driver.
		pthread_mutex_lock(&relay_lock);
		fputs(text, stdout);
		fputc('\n', stdout);
		fflush(stdout);
		pthread_mutex_unlock(&relay_lock);
	}
	if (protodrive_active())
		protodrive_line(text);
}

// -P: what the driver writes to our stdin goes to the guest's fd 3; its end
// is the end of fd 3.
static void relay_stdin(void *arg)
{
	char buf[4096];
	ssize_t n;

	(void)arg;
	while ((n = read(0, buf, sizeof(buf))) > 0)
		if (hostpipes_send(GX_FD_HOST_IN, buf, (size_t)n))
			break;
	hostpipes_close(GX_FD_HOST_IN);
}

static char *read_guest_text(const char *path);

static void drive_fail(const char *line)
{
	runlist_line(line);
}

// The program ended: its last lines on fd 4 first, then the script's verdict.
static int drive_finish(void)
{
	hostpipes_drain(1000000000ULL);
	return protodrive_finish();
}

static void drive_start(const char *name, const char *script)
{
	char *text = read_guest_text(script);

	if (!text || protodrive_start(name, text, drive_fail) < 0) {
		log_printf("FAIL drive %s: no script at %s\n", name, script);
		runlist_line("FAIL drive: no script");
	}
	free(text);
}

// Issue #21: what an earlier run left in the guest's TMPDIR goes.
static void empty_cache_tmp(void)
{
	unsigned long files;
	unsigned long long bytes;
	int ret = cachetmp_empty("/mnt/cache/tmp", &files, &bytes);

	if (ret == 0)
		log_printf("gx: /mnt/cache/tmp emptied: %lu file(s), %llu bytes\n", files, bytes);
	else if (ret != -LKL_ENOENT)
		log_printf("gx: /mnt/cache/tmp not emptied (%s)\n", lkl_strerror(ret));
}

// A file of the guest's root (the test list lives there, as on the console).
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

int main(int argc, char **argv)
{
	// The guest's environment (runtime/ext/guestenv.c, the console's too),
	// then -e and the host pipes' variables.
	static char *guest_env[GUESTENV_COUNT + 32];
	static struct lkl_disk root_disk;
	int env_count = GUESTENV_COUNT, arg = 1, net = 0, disk_id = -1, cpu_count = 0, pipes = 0, ret;
	const char *log_path = NULL, *list_path = NULL, *pipe_text = NULL, *sink = NULL;
	int record = 0;
	long long log_offset = -1;
	struct sigaction sa = { 0 };
	struct stat root;
	char **prog_argv;
	int prog_argc;
	const char *prog;

	// Before any thread: they all inherit the mask (stopper()).
	sigemptyset(&stop_signals);
	sigaddset(&stop_signals, SIGTERM);
	sigaddset(&stop_signals, SIGINT);
	pthread_sigmask(SIG_BLOCK, &stop_signals, NULL);
	host_thread_start(stopper, NULL);

	start_ns = 0;
	start_ns = clock_since_start();
	memcpy(guest_env, guestenv_default, sizeof(char *) * GUESTENV_COUNT);
	nx2like = getenv("GX_NX2LIKE") && *getenv("GX_NX2LIKE") == '1';
	console_1 = getenv("GX_CONSOLE") && !strcmp(getenv("GX_CONSOLE"), "1");
	for (; arg < argc && argv[arg][0] == '-'; arg++) {
		if (!strcmp(argv[arg], "-t"))
			gx_trace = 1;
		else if (!strcmp(argv[arg], "-n"))
			net = 1;
		else if (!strcmp(argv[arg], "-x"))
			nx2like = 1;
		else if (!strcmp(argv[arg], "-p"))
			pipes = 1;
		else if (!strcmp(argv[arg], "-P"))
			pipes = relay = 1;
		else if (!strcmp(argv[arg], "-R"))
			record = 1;
		else if (!strcmp(argv[arg], "-S") && arg + 1 < argc)
			sink = argv[++arg];
		else if (!strcmp(argv[arg], "-i") && arg + 1 < argc)
			pipe_text = argv[++arg];
		else if (!strcmp(argv[arg], "-e") && arg + 1 < argc && env_count < GUESTENV_COUNT + 28)
			guest_env[env_count++] = argv[++arg];
		else if (!strcmp(argv[arg], "-c") && arg + 1 < argc)
			cpu_count = atoi(argv[++arg]);
		else if (!strcmp(argv[arg], "-l") && arg + 1 < argc)
			log_path = argv[++arg];
		else if (!strcmp(argv[arg], "-L") && arg + 1 < argc)
			list_path = argv[++arg];
		else if (!strcmp(argv[arg], "-m") && arg + 1 < argc && mount_count < MAX_MOUNTS) {
			char *spec = argv[++arg], *colon = strchr(spec, ':');

			if (!colon)
				break;
			*colon = 0;
			mounts[mount_count].host = spec;
			mounts[mount_count++].guest = colon + 1;
		} else if (!bench_av_option(argc, argv, &arg))
			break;
	}
	if (argc < arg + (list_path ? 1 : 2) || argv[arg][0] == '-') {
		fprintf(stderr, "usage: gx-bench [-t] [-n] [-x] [-p] [-R] [-S ip:port] [-i text] [-c n] [-e name=value] "
				"[-m hostdir:guestdir] [-l log] [-L list] [-D WxH] [-A audio.raw] [-K script] "
				"[-k profile] [-G] [-V port] <root> [<program> [args...]]\n");
		return 2;
	}

	log_init(clock_since_start);
	if (log_path) {
		struct stat ls;

		// Where this session's lines begin (the log is appended to).
		log_offset = stat(log_path, &ls) ? 0 : (long long)ls.st_size;
	}
	if (log_open_file(log_path ? log_path : "/dev/stderr")) {
		fprintf(stderr, "gx: cannot open the log %s\n", log_path ? log_path : "/dev/stderr");
		return 1;
	}
	log_printf("gx-bench: %s, %s, LKL %s, kernel memory %s\n",
		   nx2like ? (console_1 ? "nx2-like mode with the Switch 1's memory (nx1-like)" : "nx2-like mode")
			   : "plain mode",
		   console_1 ? "under qemu-user as a Cortex-A57 (tests/bench/gx-a57.sh)" : "native aarch64 (no qemu-user)",
		   "d0f76a7", KERNEL_MEM);
	if (nx2like) {
		// The console's code: counter reads rewritten, no memory writable
		// and executable (ADR 0010).
		gx_patch_counter = 1;
		gx_refuse_wx = 1;
	}
	if (sink) {
		// -S: the log server too (tools/logserver.py), as the console's
		// data/logsink.conf does.
		char ip[64];
		const char *colon = strrchr(sink, ':');

		if (!colon || (size_t)(colon - sink) >= sizeof(ip)) {
			log_printf("gx: -S %s: not ip:port\n", sink);
			return 2;
		}
		memcpy(ip, sink, (size_t)(colon - sink));
		ip[colon - sink] = 0;
		if (log_open_tcp(ip, (uint16_t)atoi(colon + 1)))
			log_printf("gx: no log server at %s\n", sink);
	}
	session_set_logger(log_printf);
	session_set_game_log(1);
	for (int i = 0; record && i < mount_count; i++)
		if (!strcmp(mounts[i].guest, "/mnt/data")) {
			snprintf(record_path, sizeof(record_path), "%s/last-session.json", mounts[i].host);
			snprintf(ui_path, sizeof(ui_path), "%s/ui.json", mounts[i].host);
		}
	if (record && !record_path[0]) {
		log_printf("gx: -R needs a folder on /mnt/data (-m dir:/mnt/data)\n");
		return 2;
	}
	if (record) {
		session_load_ui(ui_path);
		session_begin(record_path, "bench", log_offset, ms_since_start);
		if (session_previous())
			log_printf("gx: the previous session %s after \"%s\" (its log from byte %lld)\n",
				   session_previous_silent() ? "stopped silently" : "ended",
				   session_previous_stage(), session_previous_log_offset());
		log_printf("gx: last-session record %s; game log %s\n", record_path,
			   session_game_log() ? "on" : "off");
	}
	bridge_init(bridge_log, bridge_info);
	bridge_set_secret(log_add_secret);
	nx2_max_code = ro_jit_limit_from_env(getenv("GX_KAIHEN_PROTOCOL"));
	if (nx2like)
		log_printf("nx2like: RO's JIT records: %lu (kaiHEN with HEN protocol %s)\n", nx2_max_code,
			   getenv("GX_KAIHEN_PROTOCOL") && *getenv("GX_KAIHEN_PROTOCOL") ?
			   getenv("GX_KAIHEN_PROTOCOL") : "unknown: the oldest supported");
	// Phase 10: staged JIT regions for Box64's recompiler.
	bench_jit_start(nx2like, jit_violation);
	// Phase 8: display, audio and input for the guest's shims.
	if (bench_av_start())
		return 1;

	if (stat(argv[arg], &root)) {
		log_printf("gx: cannot read %s\n", argv[arg]);
		return 1;
	}
	if (mount_count && hostfs_posix_init(nx2like))
		return 1;
	ret = lkl_init(&lkl_host_ops);
	if (!ret && net && net_add() < 0)
		return 1;
	if (!ret && S_ISREG(root.st_mode)) {
		root_disk.fd = open(argv[arg], O_RDONLY);
		disk_id = root_disk.fd < 0 ? -1 : lkl_disk_add(&root_disk);
		if (disk_id < 0) {
			log_printf("gx: cannot use %s as a disk (%d)\n", argv[arg], disk_id);
			return 1;
		}
	}
	stage_begin("kernel start");
	if (!ret)
		ret = lkl_start_kernel("mem=" KERNEL_MEM " loglevel=0");
	stage_end("kernel start", ret);
	if (ret) {
		log_printf("gx: the kernel did not start (%d)\n", ret);
		return 1;
	}
	// The kernel has no clock to read the date from and starts in 1970,
	// which no TLS certificate survives.
	{
		struct timespec now;
		struct __lkl__kernel_timespec kts;
		long params[6] = { LKL_CLOCK_REALTIME, (long)&kts };

		clock_gettime(CLOCK_REALTIME, &now);
		kts.tv_sec = now.tv_sec;
		kts.tv_nsec = now.tv_nsec;
		lkl_syscall(__lkl__NR_clock_settime, params);
	}
	if (net && (ret = net_up())) {
		log_printf("gx: cannot configure the network (%s)\n", lkl_strerror(ret));
		return 1;
	}
	if (disk_id >= 0) {
		char mnt[64];

		ret = lkl_mount_dev(disk_id, 0, "ext4", LKL_MS_RDONLY, NULL, mnt, sizeof(mnt));
		if (!ret)
			ret = lkl_sys_chroot(mnt);
		if (!ret)
			ret = lkl_sys_chdir("/");
		if (ret) {
			log_printf("gx: cannot mount %s (%s)\n", argv[arg], lkl_strerror(ret));
			return 1;
		}
		log_printf("gx: root is %s (ext4, read-only)\n", argv[arg]);
	} else if (import_tree(argv[arg], "")) {
		return 1;
	}
	populate_root();
	if (mount_host_dirs())
		return 1;
	mount_engine_logs();
	guestenv_make_dirs(make_dir);
	empty_cache_tmp();
	if (cpu_count)
		gx_set_cpus(cpu_count);
	// Descriptors 0-2 are the host console; keep the kernel from handing
	// those numbers out. With -p, 0, 3 and 4 are pipes to the host.
	if (pipes) {
		// 0, 3 and 4 are replaced below; 1 and 2 stay placeholders.
		for (int i = 0; i <= GX_FD_HOST_LAST; i++)
			if (lkl_sys_open("/tmp/.stdio", LKL_O_RDWR | LKL_O_CREAT, 0644) != i) {
				log_printf("gx: cannot hold descriptor %d (no /tmp in the root?)\n", i);
				return 1;
			}
		if ((ret = hostpipes_start(pipe_line))) {
			log_printf("gx: cannot make the host's pipes (%d)\n", ret);
			return 1;
		}
		guest_env[env_count++] = "NX2_HOST_IN=3";
		guest_env[env_count++] = "NX2_HOST_OUT=4";
		if (pipe_text) {
			hostpipes_send(0, pipe_text, strlen(pipe_text));
			hostpipes_send(GX_FD_HOST_IN, pipe_text, strlen(pipe_text));
		}
		hostpipes_close(0);
		if (relay) {
			if (host_thread_start(relay_stdin, NULL)) {
				log_printf("gx: cannot relay stdin\n");
				return 1;
			}
		} else if (pipe_text || !list_path) {
			hostpipes_close(GX_FD_HOST_IN);
		}
	} else {
		for (int i = 0; i < 3; i++)
			if (lkl_sys_open("/tmp/.stdio", LKL_O_RDWR | LKL_O_CREAT, 0644) != i) {
				// Without them the guest's first open would be fd 0,
				// which gsys.c answers for as a terminal.
				log_printf("gx: cannot hold descriptor %d (no /tmp in the root?)\n", i);
				return 1;
			}
	}

	if (gmem_init()) {
		log_printf("gx: cannot reserve the guest address space\n");
		return 1;
	}
	sa.sa_sigaction = on_fault;
	sa.sa_flags = SA_SIGINFO;
	sigaction(SIGSEGV, &sa, NULL);
	sigaction(SIGBUS, &sa, NULL);
	sigaction(SIGILL, &sa, NULL);
	sigaction(SIGTRAP, &sa, NULL);

	if (list_path && !strcmp(list_path, "auto")) {
		// What the console does (runtime/host/nx.c): the card's
		// data/nx2-test/list.txt may name the list, /etc/console.txt
		// otherwise.
		static char chosen[64];
		char *selector = read_guest_text(RUNLIST_SELECTOR);

		list_path = runlist_choose("/etc/console.txt", selector, chosen, sizeof(chosen));
		free(selector);
	}
	if (list_path) {
		char *text = read_guest_text(list_path);

		if (!text || runlist_load(text, guest_env) <= 0) {
			log_printf("gx: no programs in %s\n", list_path);
			return 1;
		}
		runlist_set_driver(drive_start, drive_finish);
		prog = runlist_first(&prog_argc, &prog_argv);
	} else {
		prog = argv[arg + 1];
		prog_argc = argc - arg - 1;
		prog_argv = argv + arg + 1;
	}
	log_printf("gx: running %s\n", prog);
	gx_exec(prog, prog_argc, prog_argv, list_path ? runlist_envp() : guest_env);
	log_printf("gx: %s could not be started\n", prog);
	if (runlist_active()) {
		runlist_exited(127);
		host_exit(1);
	}
	log_flush();
	return 1;
}
