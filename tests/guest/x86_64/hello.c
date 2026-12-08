// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: the smallest program, built dynamic
// (x64-hello) and static (x64-hello-static). Box64 wraps the dynamic one's
// libc to the guest's aarch64 glibc; the static one carries its own x86-64
// libc, so every libc call is emulated and its syscalls go through Box64's
// syscall translation (src/emu/x64syscall.c) to gx.
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/utsname.h>

int main(int argc, char **argv)
{
	struct utsname u;

	if (uname(&u)) {
		printf("FAIL uname\n");
		return 1;
	}
	printf("hello from x86-64: %s, machine %s, pid %d\n", argc > 0 ? argv[0] : "?", u.machine, (int)getpid());
	if (strcmp(u.machine, "x86_64")) {
		printf("FAIL machine is %s, wanted x86_64\n", u.machine);
		return 1;
	}
	printf("PASS\n");
	return 0;
}
