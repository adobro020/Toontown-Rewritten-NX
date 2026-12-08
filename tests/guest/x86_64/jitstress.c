// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: the recompiler under load (Phase 10,
// docs/jit-design.md §12). Eight threads, for a given time:
//   - each writes small functions of three shapes (constant, multiply, a
//     loop) into its own memory, calls them, rewrites them, and calls the
//     ones written before again: new blocks all the time, each published
//     by one thread and entered by it, old ones tested on every entry;
//   - thread 0 also rewrites a shared function that the others call, so
//     code published by one thread is entered by others (the epoch sync);
//   - each opens and closes an x86-64 library now and then (Box64 frees the
//     library's code when it goes: the allocator gives chunks back and
//     reuses them). One thread at a time: Box64 v0.4.4's loader of x86-64
//     libraries crashes under concurrent dlopen and dlclose, with the
//     interpreter too (IsSameLib, librarian/library.c), which is not what
//     this test is about.
// Every call's result is checked. The last line says how much was done.
//
//   jitstress [seconds [library]]    (default 10 s, no library)
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include "x64test.h"

#define THREADS 8
#define SLOTS 512
#define STRIDE 32

typedef uint32_t (*fn_t)(void);

struct slot {
	uint32_t expect;
	int used;
};

struct worker {
	int id;
	uint8_t *code;
	struct slot slots[SLOTS];
	uint64_t calls, writes, bad, shared_calls, shared_odd, libs, lib_bad;
	uint32_t rng;
};

static double seconds;
static const char *library;
static uint8_t *shared;
static volatile int stop;
static uint64_t shared_writes;

static uint32_t next(uint32_t *s)
{
	*s ^= *s << 13;
	*s ^= *s >> 17;
	*s ^= *s << 5;
	return *s;
}

static double now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

// Writes one of three shapes at p, returns what it computes.
static uint32_t emit(uint8_t *p, uint32_t r)
{
	uint32_t a = r >> 8, b = (r & 0x3F) + 1;

	switch (r % 3) {
	case 0:   // mov eax, a; add eax, b; ret
		p[0] = 0xB8;
		memcpy(p + 1, &a, 4);
		p[5] = 0x05;
		memcpy(p + 6, &b, 4);
		p[10] = 0xC3;
		return a + b;
	case 1:   // mov eax, a; imul eax, eax, b; ret
		p[0] = 0xB8;
		memcpy(p + 1, &a, 4);
		p[5] = 0x69;
		p[6] = 0xC0;
		memcpy(p + 7, &b, 4);
		p[11] = 0xC3;
		return a * b;
	default:  // mov ecx, b; xor eax, eax; L: add eax, a; dec ecx; jnz L; ret
		p[0] = 0xB9;
		memcpy(p + 1, &b, 4);
		p[5] = 0x31;
		p[6] = 0xC0;
		p[7] = 0x05;
		memcpy(p + 8, &a, 4);
		memcpy(p + 12, (const uint8_t[]){ 0xFF, 0xC9, 0x75, 0xF7, 0xC3 }, 5);
		return a * b;
	}
}

static int twice(int v) { return 2 * v; }
static pthread_mutex_t library_lock = PTHREAD_MUTEX_INITIALIZER;

static void library_cycle(struct worker *w)
{
	void *h;
	int (*apply)(int (*)(int), int);

	pthread_mutex_lock(&library_lock);
	h = dlopen(library, RTLD_NOW | RTLD_LOCAL);
	if (!h) {
		w->lib_bad++;
		pthread_mutex_unlock(&library_lock);
		return;
	}
	// plugin_apply(cb, v) is cb(v) + 1: into the library and back
	apply = (int (*)(int (*)(int), int))dlsym(h, "plugin_apply");
	if (!apply || apply(twice, 20 + w->id) != 41 + 2 * w->id)
		w->lib_bad++;
	dlclose(h);
	pthread_mutex_unlock(&library_lock);
	w->libs++;
}

static void *run(void *arg)
{
	struct worker *w = arg;
	double end = now() + seconds;
	uint64_t round = 0;

	while (!stop) {
		uint32_t r = next(&w->rng), k = r % SLOTS;
		uint8_t *p = w->code + k * STRIDE;

		w->slots[k].expect = emit(p, next(&w->rng));
		w->slots[k].used = 1;
		w->writes++;
		if (((fn_t)p)() != w->slots[k].expect)
			w->bad++;
		w->calls++;
		// some written before, still what they were
		for (int j = 0; j < 4; j++) {
			uint32_t o = next(&w->rng) % SLOTS;

			if (!w->slots[o].used)
				continue;
			if (((fn_t)(w->code + o * STRIDE))() != w->slots[o].expect)
				w->bad++;
			w->calls++;
		}
		if (w->id == 0 && round % 64 == 0) {
			uint32_t b = (uint32_t)(shared_writes % 100) + 1;

			__atomic_store_n((uint32_t *)(shared + 4), b * 0x01010101u, __ATOMIC_RELEASE);
			shared_writes++;
		} else if (w->id != 0) {
			uint32_t v = ((fn_t)shared)();

			w->shared_calls++;
			if ((v & 0xFF) == 0 || (v & 0xFF) > 100)
				w->shared_odd++;
		}
		if (library && round % 4096 == (uint64_t)w->id * 512)
			library_cycle(w);
		if (++round % 1024 == 0 && now() >= end)
			break;
	}
	return NULL;
}

int main(int argc, char **argv)
{
	static struct worker workers[THREADS];
	pthread_t t[THREADS];
	double t0 = now();
	uint64_t calls = 0, writes = 0, bad = 0, scalls = 0, sodd = 0, libs = 0, lbad = 0;

	seconds = argc > 1 ? atof(argv[1]) : 10;
	library = argc > 2 ? argv[2] : NULL;
	shared = mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	CHECK(shared != MAP_FAILED, "mmap(rwx): %s", strerror(errno));
	if (shared == MAP_FAILED)
		return x64_done();
	memcpy(shared, (const uint8_t[]){ 0x90, 0x90, 0x90, 0xB8, 1, 1, 1, 1, 0xC3 }, 9);
	for (int i = 0; i < THREADS; i++) {
		workers[i].id = i;
		workers[i].rng = 0x9E3779B9u * (uint32_t)(i + 1);
		workers[i].code = mmap(NULL, SLOTS * STRIDE, PROT_READ | PROT_WRITE | PROT_EXEC,
				       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		CHECK(workers[i].code != MAP_FAILED, "mmap(rwx): %s", strerror(errno));
		if (workers[i].code == MAP_FAILED)
			return x64_done();
	}
	for (int i = 0; i < THREADS; i++)
		CHECK(!pthread_create(&t[i], NULL, run, &workers[i]), "pthread_create %d", i);
	// thread 0 decides the end (its own clock), the others follow
	pthread_join(t[0], NULL);
	stop = 1;
	for (int i = 1; i < THREADS; i++)
		pthread_join(t[i], NULL);
	for (int i = 0; i < THREADS; i++) {
		calls += workers[i].calls;
		writes += workers[i].writes;
		bad += workers[i].bad;
		scalls += workers[i].shared_calls;
		sodd += workers[i].shared_odd;
		libs += workers[i].libs;
		lbad += workers[i].lib_bad;
	}
	CHECK(bad == 0, "%lu of %lu calls returned what the code no longer computes", (unsigned long)bad,
	      (unsigned long)calls);
	CHECK(sodd == 0, "%lu of %lu calls of the shared function returned bytes never written", (unsigned long)sodd,
	      (unsigned long)scalls);
	CHECK(lbad == 0, "%lu library cycles failed", (unsigned long)lbad);
	CHECK(writes > 1000, "only %lu functions written", (unsigned long)writes);
	printf("jitstress: %.0f s, %d threads, %lu calls, %lu functions written, %lu shared rewrites, "
	       "%lu shared calls, %lu library cycles\n", now() - t0, THREADS, (unsigned long)calls,
	       (unsigned long)writes, (unsigned long)shared_writes, (unsigned long)scalls, (unsigned long)libs);
	return x64_done();
}
