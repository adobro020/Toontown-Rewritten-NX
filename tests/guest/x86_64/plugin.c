// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the x86-64 library the dlopen test opens
// (libx64plugin.so). It has a constructor, its own data and TLS, and calls
// back into the program that opened it.
#include <stdio.h>

int plugin_loaded;
static __thread int plugin_tls = 5;
static int calls;

__attribute__((constructor)) static void plugin_init(void) { plugin_loaded = 42; }

int plugin_mul(int a, int b)
{
	calls++;
	return a * b + plugin_tls++ - 5 - (calls - 1);
}

int plugin_apply(int (*cb)(int), int v) { return cb(v) + 1; }

const char *plugin_name(void) { return "x64plugin"; }
