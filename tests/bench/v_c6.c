// SPDX-License-Identifier: GPL-2.0-only
// Toontown-Rewritten-NX (unofficial) - deliberate violation of C6 (the kernel stops serving
// the process at about ten thousand memory blocks): 4 KB pieces mapped one
// after the other, then every other one given back, which leaves a gap
// between each two. The nx2-like bench must end the run naming C6.
#include <stdio.h>
#include <sys/mman.h>

#define PIECES 12000

static void *piece[PIECES];

int main(void)
{
	int n;

	for (n = 0; n < PIECES; n++) {
		piece[n] = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (piece[n] == MAP_FAILED)
			break;
		*(volatile char *)piece[n] = 1;
	}
	printf("v_c6: %d pieces mapped; giving every other one back\n", n);
	fflush(stdout);
	for (int i = 0; i < n; i += 2)
		munmap(piece[i], 4096);
	printf("v_c6: done (FAIL: the blocks did not end the run)\n");
	return 1;
}
