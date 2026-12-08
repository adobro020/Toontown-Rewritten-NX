// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: self-modifying code (Phase 10,
// docs/jit-design.md §7). Box64's recompiler cannot write-protect pages on
// the console (a write fault ends the process, C1), so code in anonymous
// writable memory is checked on every entry instead. What must work:
//   - code rewritten in place in memory mapped read, write and execute;
//   - the W^X way JITs do it: write, mprotect to read and execute, run,
//     mprotect back to write, rewrite;
//   - many small functions in one buffer, all rewritten;
//   - a function with a loop, rewritten;
//   - a function another thread rewrites while this one calls it.
// What is documented as not noticed (§7, limit 1): code in a writable,
// executable *file* mapping, rewritten through that mapping. The test runs
// it and reports which code ran ("smc: file-backed ... the rewritten code
// ran: no"), without judging: natively and under the interpreter the new
// code runs; under the recompiler the old one does, and tests/bench/box64.sh
// checks that it is still so.
//
//   smc [<directory for the file mapping>]     (default /tmp)
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "x64test.h"

typedef uint32_t (*fn_t)(void);

// mov eax, v; ret
static void emit_const(uint8_t *p, uint32_t v)
{
	p[0] = 0xB8;
	memcpy(p + 1, &v, 4);
	p[5] = 0xC3;
}

// mov ecx, n; xor eax, eax; L: add eax, a; dec ecx; jnz L; ret  -> a * n
static void emit_loop(uint8_t *p, uint32_t a, uint32_t n)
{
	static const uint8_t tail[] = { 0xFF, 0xC9, 0x75, 0xF7, 0xC3 };

	p[0] = 0xB9;
	memcpy(p + 1, &n, 4);
	p[5] = 0x31;
	p[6] = 0xC0;
	p[7] = 0x05;
	memcpy(p + 8, &a, 4);
	memcpy(p + 12, tail, sizeof(tail));
}

static uint8_t *rwx(size_t len)
{
	void *p = mmap(NULL, len, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	return p == MAP_FAILED ? NULL : p;
}

static void in_place(void)
{
	uint8_t *code = rwx(4096);
	int bad = 0;

	CHECK(code != NULL, "mmap(rwx): %s", strerror(errno));
	if (!code)
		return;
	for (uint32_t i = 0; i < 2000; i++) {
		emit_const(code, i * 7 + 1);
		if (((fn_t)code)() != i * 7 + 1)
			bad++;
	}
	CHECK(bad == 0, "in place: %d of 2000 calls ran old code", bad);
	munmap(code, 4096);
}

static void w_xor_x(void)
{
	uint8_t *code = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	int bad = 0;

	CHECK(code != MAP_FAILED, "mmap(rw): %s", strerror(errno));
	if (code == MAP_FAILED)
		return;
	for (uint32_t i = 0; i < 300; i++) {
		CHECK(!mprotect(code, 4096, PROT_READ | PROT_WRITE), "mprotect(rw): %s", strerror(errno));
		emit_const(code, 0x1000 + i);
		CHECK(!mprotect(code, 4096, PROT_READ | PROT_EXEC), "mprotect(rx): %s", strerror(errno));
		if (((fn_t)code)() != 0x1000 + i)
			bad++;
	}
	CHECK(bad == 0, "W^X: %d of 300 calls ran old code", bad);
	munmap(code, 4096);
}

static void many(void)
{
	enum { N = 1024, STRIDE = 64 };
	uint8_t *code = rwx(N * STRIDE);
	int bad = 0;

	CHECK(code != NULL, "mmap(rwx): %s", strerror(errno));
	if (!code)
		return;
	for (int round = 0; round < 3; round++) {
		for (uint32_t k = 0; k < N; k++)
			emit_const(code + k * STRIDE, k * 1000 + round);
		for (uint32_t k = 0; k < N; k++)
			if (((fn_t)(code + k * STRIDE))() != k * 1000 + (uint32_t)round)
				bad++;
	}
	CHECK(bad == 0, "1024 functions, 3 rounds: %d calls ran old code", bad);
	munmap(code, N * STRIDE);
}

static void loop(void)
{
	uint8_t *code = rwx(4096);
	int bad = 0;

	if (!code)
		return;
	for (uint32_t i = 1; i <= 200; i++) {
		emit_loop(code, i, 50);
		if (((fn_t)code)() != i * 50)
			bad++;
	}
	CHECK(bad == 0, "a loop, rewritten 200 times: %d calls ran old code", bad);
	munmap(code, 4096);
}

// Another thread rewrites; this one calls. Each value is one byte repeated
// (an aligned store of four equal bytes), so whatever this thread runs is
// made of bytes the writer wrote.
static uint8_t *shared;
static volatile int writer_done;

static void *writer(void *arg)
{
	struct timespec ts = { 0, 200000 };

	(void)arg;
	for (uint32_t b = 1; b <= 100; b++) {
		__atomic_store_n((uint32_t *)(shared + 4), b * 0x01010101u, __ATOMIC_RELEASE);
		nanosleep(&ts, NULL);
	}
	__atomic_store_n(&writer_done, 1, __ATOMIC_RELEASE);
	return NULL;
}

static void cross_thread(void)
{
	pthread_t t;
	uint32_t v, last = 0, changes = 0;
	long calls = 0, odd = 0;

	shared = rwx(4096);
	if (!shared)
		return;
	// nop x3; mov eax, imm32 (aligned at +4); ret
	memcpy(shared, (const uint8_t[]){ 0x90, 0x90, 0x90, 0xB8, 1, 1, 1, 1, 0xC3 }, 9);
	CHECK(!pthread_create(&t, NULL, writer, NULL), "pthread_create");
	while (!__atomic_load_n(&writer_done, __ATOMIC_ACQUIRE)) {
		v = ((fn_t)shared)();
		calls++;
		if (v != last)
			changes++;
		last = v;
		if ((v & 0xFF) == 0 || (v & 0xFF) > 100)
			odd++;
	}
	pthread_join(t, NULL);
	v = ((fn_t)shared)();
	CHECK(v == 100 * 0x01010101u, "after the writer: %#x, not %#x", v, 100 * 0x01010101u);
	CHECK(odd == 0, "%ld of %ld calls returned bytes the writer never wrote", odd, calls);
	CHECK(changes > 1, "the caller saw %u changes in %ld calls", changes, calls);
	printf("smc: cross-thread: %ld calls, %u changes seen, last %#x\n", calls, changes, v);
	munmap(shared, 4096);
}

static void file_backed(const char *dir)
{
	char path[512];
	uint8_t page[4096] = { 0 };
	int fd;
	uint8_t *code;
	uint32_t before, after;

	snprintf(path, sizeof(path), "%s/x64-smc-%d.bin", dir, (int)getpid());
	fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
	CHECK(fd >= 0, "open(%s): %s", path, strerror(errno));
	if (fd < 0)
		return;
	emit_const(page, 111);
	CHECK(write(fd, page, sizeof(page)) == (ssize_t)sizeof(page), "write: %s", strerror(errno));
	code = mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE, fd, 0);
	close(fd);
	unlink(path);
	CHECK(code != MAP_FAILED, "mmap(%s, rwx): %s", path, strerror(errno));
	if (code == MAP_FAILED)
		return;
	before = ((fn_t)code)();
	CHECK(before == 111, "file-backed code: %u, not 111", before);
	emit_const(code, 222);
	after = ((fn_t)code)();
	CHECK(after == 111 || after == 222, "file-backed code after the rewrite: %u", after);
	printf("smc: file-backed writable text, rewritten through its mapping: the rewritten code ran: %s\n",
	       after == 222 ? "yes" : "no (documented: docs/jit-design.md section 7, limit 1)");
	munmap(code, 4096);
}

int main(int argc, char **argv)
{
	in_place();
	w_xor_x();
	many();
	loop();
	cross_thread();
	file_backed(argc > 1 ? argv[1] : "/tmp");
	return x64_done();
}
