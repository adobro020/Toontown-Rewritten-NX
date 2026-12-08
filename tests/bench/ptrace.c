// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - what gx answers to ptrace(PTRACE_TRACEME), which
// TTREngine calls once at start and exits if it fails (STATUS open question
// 6). Informational: it passes whatever the answer, and says it.
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/ptrace.h>

int main(void)
{
	long r;

	errno = 0;
	r = ptrace(PTRACE_TRACEME, 0, NULL, NULL);
	printf("ptrace(PTRACE_TRACEME) = %ld, errno %d (%s)\n", r, errno, r ? strerror(errno) : "-");
	printf("PASS\n");
	return 0;
}
