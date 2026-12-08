// SPDX-License-Identifier: GPL-2.0-only
// Toontown-Rewritten-NX (unofficial) - deliberate violation of C2 (never writable and
// executable): an anonymous mapping asked for with PROT_WRITE | PROT_EXEC.
// The nx2-like bench must end the run naming C2.
#include <stdio.h>
#include <sys/mman.h>

int main(void)
{
	void *p;

	printf("v_c2: mmap PROT_READ|PROT_WRITE|PROT_EXEC\n");
	fflush(stdout);
	p = mmap(NULL, 65536, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	printf("v_c2: got %p (FAIL: the request did not end the run)\n", p);
	return 1;
}
