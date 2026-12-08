// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: dlopen of an x86-64 library. Box64
// loads libx64plugin.so itself (it is no library it wraps), runs its
// constructor, resolves symbols through the wrapped dlsym, calls into it
// and lets it call back; then a library Box64 does wrap (libm), by name;
// then dlclose and a missing library's error.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <string.h>
#include "x64test.h"

static int twice(int v) { return 2 * v; }

int main(int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : "/opt/Toontown-Rewritten-NX/tests/x86_64/libx64plugin.so";
	void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
	CHECK(h != NULL, "dlopen(%s): %s", path, dlerror());
	if (!h)
		return x64_done();
	int *loaded = dlsym(h, "plugin_loaded");
	int (*mul)(int, int) = (int (*)(int, int))dlsym(h, "plugin_mul");
	int (*apply)(int (*)(int), int) = (int (*)(int (*)(int), int))dlsym(h, "plugin_apply");
	const char *(*name)(void) = (const char *(*)(void))dlsym(h, "plugin_name");
	CHECK(loaded && *loaded == 42, "the constructor ran");
	CHECK(mul && mul(6, 7) == 42 && mul(3, 3) == 9, "plugin_mul");
	CHECK(apply && apply(twice, 20) == 41, "plugin_apply called back");
	CHECK(name && !strcmp(name(), "x64plugin"), "plugin_name");
	CHECK(dlsym(h, "no_such_symbol") == NULL, "a missing symbol is NULL");
	Dl_info info;
	CHECK(dladdr((void *)mul, &info) && info.dli_fname && strstr(info.dli_fname, "x64plugin"),
	      "dladdr names the library");
	CHECK(dlclose(h) == 0, "dlclose");

	void *m = dlopen("libm.so.6", RTLD_NOW);
	double (*cbrt_)(double) = m ? (double (*)(double))dlsym(m, "cbrt") : NULL;
	CHECK(cbrt_ && cbrt_(27.0) > 2.999999999999 && cbrt_(27.0) < 3.000000000001, "cbrt from the wrapped libm");
	if (m)
		dlclose(m);
	CHECK(dlopen("libdoes-not-exist.so.9", RTLD_NOW) == NULL, "a missing library fails");
	printf("dlopen: x86-64 library loaded, called, called back, closed\n");
	return x64_done();
}
