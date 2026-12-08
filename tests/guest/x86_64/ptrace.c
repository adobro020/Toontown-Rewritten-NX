// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: what ptrace(PTRACE_TRACEME) returns
// to an x86-64 program through Box64 and gx (STATUS open question 6:
// TTREngine calls it once at start and exits if it fails). Informational:
// it passes whatever the answer, and says it. Both the libc call and the
// raw syscall (101), as the engine may make either.
#include <errno.h>
#include <string.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <unistd.h>
#include "x64test.h"

int main(void)
{
	errno = 0;
	long r = ptrace(PTRACE_TRACEME, 0, NULL, NULL);
	printf("ptrace(PTRACE_TRACEME) = %ld, errno %d (%s)\n", r, errno, r ? strerror(errno) : "-");
	errno = 0;
	long s = syscall(SYS_ptrace, PTRACE_TRACEME, 0, 0, 0);
	printf("syscall(SYS_ptrace, PTRACE_TRACEME) = %ld, errno %d (%s)\n", s, errno, s ? strerror(errno) : "-");
	return x64_done();
}
