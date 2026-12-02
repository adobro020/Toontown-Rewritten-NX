// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - runlist_choose() (runtime/ext/runlist.c): the
// console reads which test list to run from a file on the SD card
// (data/nx2-test/list.txt, Phase 7). Whatever the file says, the result is
// the default list or /etc/console-<name>.txt with a plain name: never a
// path of the file's making.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "gx.h"
#include "gxext.h"
#include "runlist.h"

// What runlist.c calls of the host and of gx, not exercised here.
void host_log(const char *fmt, ...) { (void)fmt; }
void host_stage(const char *name, int begin, long rc) { (void)name; (void)begin; (void)rc; }
uint64_t host_now_ns(void) { return 0; }
void host_exit(int code) { _exit(code); }
void gx_next_program(int argc, char **argv, char **envp) { (void)argc; (void)argv; (void)envp; }

static int failures;
static void expect(const char *selector, const char *want)
{
	char out[64];
	const char *got = runlist_choose("/etc/console.txt", selector, out, sizeof(out));

	if (strcmp(got, want)) {
		printf("FAIL selector \"%s\": got %s, wanted %s\n", selector ? selector : "(none)", got, want);
		failures++;
	}
}

int main(void)
{
	expect(NULL, "/etc/console.txt");
	expect("x86_64", "/etc/console-x86_64.txt");
	expect("x86_64\n", "/etc/console-x86_64.txt");
	expect("x86_64\r\nmore lines\n", "/etc/console-x86_64.txt");
	expect("flow", "/etc/console-flow.txt");
	expect("", "/etc/console.txt");
	expect("\n", "/etc/console.txt");
	expect("../../etc/passwd", "/etc/console.txt");
	expect("/etc/passwd", "/etc/console.txt");
	expect("x86 64", "/etc/console.txt");
	expect("X86_64", "/etc/console.txt");
	expect("a.txt", "/etc/console.txt");
	expect("0123456789abcdef0123456789abcdef", "/etc/console-0123456789abcdef0123456789abcdef.txt");
	expect("0123456789abcdef0123456789abcdef0", "/etc/console.txt");   // 33 characters
	printf("runlist_choose: %d failures\n", failures);
	return failures != 0;
}
