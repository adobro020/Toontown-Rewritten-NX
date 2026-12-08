// SPDX-License-Identifier: GPL-2.0-only
// Toontown-Rewritten-NX (unofficial) - deliberate violation of C3 (no shared memory): one
// file mapped MAP_SHARED twice at once, which needs memory the kernel maps at
// two addresses. The nx2-like bench must end the run naming C3.
#define _GNU_SOURCE
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

int main(void)
{
	int fd = memfd_create("v_c3", 0);
	char *a, *b;

	if (fd < 0 || ftruncate(fd, 65536)) {
		printf("FAIL: memfd\n");
		return 1;
	}
	a = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	printf("v_c3: first view at %p; mapping a second\n", (void *)a);
	fflush(stdout);
	b = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	printf("v_c3: second view at %p (FAIL: the request did not end the run)\n", (void *)b);
	return 1;
}
