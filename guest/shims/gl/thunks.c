// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the GL functions of libGL.so.1 (thunks.h): one stub
// per function of gl_list.h (gen_list.py), its slot filled from the host when
// the library is loaded, and the spare stubs of glXGetProcAddress.
//
// No GL header here: the stubs' symbols are the GL functions' own names,
// declared below only as addresses (the table nx2gl_lookup() searches).
#define _GNU_SOURCE
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "thunks.h"
#include "glshim.h"

__attribute__((visibility("hidden"))) void *nx2gl_hostcall;

#define GL_THUNK(n)                                                           \
	__attribute__((visibility("hidden"))) void *nx2gl_slot_##n;           \
	__asm__(".globl " #n "\n");                                           \
	NX2_STUB(#n, "nx2gl_slot_" #n)
#define GL_OWN(n)                                                             \
	__attribute__((visibility("hidden"))) void *nx2gl_slot_##n;           \
	__asm__(".globl nx2_host_" #n "\n.hidden nx2_host_" #n "\n");         \
	NX2_STUB("nx2_host_" #n, "nx2gl_slot_" #n)
#include "gl_list.h"
#undef GL_THUNK
#undef GL_OWN

// The functions a program gets by name: the stub, or the shim's own (glx.c).
#define GL_THUNK(n) extern char nx2gl_fn_##n[] __asm__(#n);
#define GL_OWN(n) extern char nx2gl_fn_##n[] __asm__(#n);
#include "gl_list.h"
#undef GL_THUNK
#undef GL_OWN

struct entry {
	const char *name;
	void **slot;
	void *fn;
};
#define GL_THUNK(n) { #n, &nx2gl_slot_##n, nx2gl_fn_##n },
#define GL_OWN(n) { #n, &nx2gl_slot_##n, nx2gl_fn_##n },
static const struct entry table[] = {
#include "gl_list.h"
};
#undef GL_THUNK
#undef GL_OWN
#define ENTRIES (sizeof(table) / sizeof(table[0]))

static int bound;
static size_t missing_count;
static char missing_names[400];

const char *nx2gl_missing_names(void)
{
	return missing_names;
}

// Before the constructors of what links this (they may call GL).
__attribute__((constructor(101))) static void bind_slots(void)
{
	long entry = syscall(GX_SYS_HOSTCALL, 0);
	long missing = syscall(GX_SYS_HOSTCALL, 1);

	// Under plain Linux (no gx) both fail: no host, no GL (glx.c says so).
	if (entry <= 0 || missing <= 0)
		return;
	nx2gl_hostcall = (void *)entry;
	for (size_t i = 0; i < ENTRIES; i++) {
		void *fn = (void *)syscall(GX_SYS_HOST_SYMBOL, table[i].name);

		if (!fn) {
			size_t len = strlen(missing_names), add = strlen(table[i].name);

			if (len + add + 2 < sizeof(missing_names)) {
				if (len)
					missing_names[len++] = ' ';
				memcpy(missing_names + len, table[i].name, add + 1);
			}
			missing_count++;
		}
		*table[i].slot = fn ? fn : (void *)missing;
	}
	bound = 1;
}

int nx2gl_bound(size_t *functions, size_t *missing)
{
	*functions = ENTRIES;
	*missing = missing_count;
	return bound;
}

static int by_name(const void *key, const void *e)
{
	return strcmp(key, ((const struct entry *)e)->name);
}

// ---- spare stubs for glXGetProcAddress ----
#define SPARE 512
#define SPARE_SIZE 20
__attribute__((visibility("hidden"))) void *nx2gl_spare_slots[SPARE];
extern const char nx2gl_spare[] __attribute__((visibility("hidden")));
__asm__(".text\n"
	".balign 4\n"
	".hidden nx2gl_spare\n"
	"nx2gl_spare:\n"
	".set nx2gl_off, 0\n"
	".rept 512\n"
	"	adrp x16, nx2gl_spare_slots + nx2gl_off\n"
	"	ldr x16, [x16, :lo12:nx2gl_spare_slots + nx2gl_off]\n"
	"	adrp x17, nx2gl_hostcall\n"
	"	ldr x17, [x17, :lo12:nx2gl_hostcall]\n"
	"	br x17\n"
	".set nx2gl_off, nx2gl_off + 8\n"
	".endr\n");

static pthread_mutex_t spare_lock = PTHREAD_MUTEX_INITIALIZER;
static char *spare_names[SPARE];
static size_t spare_count;

void *nx2gl_lookup(const char *name)
{
	const struct entry *e;
	void *found = NULL, *fn;

	if (!bound || !name || name[0] != 'g' || name[1] != 'l')
		return NULL;
	e = bsearch(name, table, ENTRIES, sizeof(table[0]), by_name);
	if (e)
		return e->fn;
	pthread_mutex_lock(&spare_lock);
	for (size_t i = 0; i < spare_count && !found; i++)
		if (!strcmp(spare_names[i], name))
			found = (void *)(nx2gl_spare + i * SPARE_SIZE);
	if (!found && spare_count < SPARE && (fn = (void *)syscall(GX_SYS_HOST_SYMBOL, name)) &&
	    (spare_names[spare_count] = strdup(name))) {
		nx2gl_spare_slots[spare_count] = fn;
		found = (void *)(nx2gl_spare + spare_count * SPARE_SIZE);
		spare_count++;
	}
	pthread_mutex_unlock(&spare_lock);
	return found;
}
