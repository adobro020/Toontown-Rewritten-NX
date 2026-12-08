// SPDX-License-Identifier: GPL-2.0-only
// Toontown-Rewritten-NX (unofficial) - deliberate violation of C1 (a fault ends the process
// without a word on the console): a read of an unmapped address. The
// nx2-like bench must end the run naming C1. Never run on the console.
#include <stdio.h>
#include <stdint.h>

int main(void)
{
	// Through a volatile, so the compiler does not see the address.
	volatile uintptr_t where = 0x10;
	volatile uint32_t *nowhere = (volatile uint32_t *)where;

	printf("v_c1: reading %p\n", (void *)nowhere);
	fflush(stdout);
	printf("v_c1: read %u (FAIL: the fault did not end the run)\n", *nowhere);
	return 1;
}
