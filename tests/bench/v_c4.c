// SPDX-License-Identifier: GPL-2.0-only
// Toontown-Rewritten-NX (unofficial) - deliberate violation of C4 (reading cntvct_el0 ends
// the process): code the program writes itself, with W^X done right (mapped
// read/execute, made writable, written, made read/execute again), that reads
// the virtual counter. gx's loader rewrites such reads only in what it loads;
// the nx2-like bench must end the run naming C4 when this is made executable.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

int main(void)
{
	static const uint32_t code[] = {
		0xD53BE040u,   // mrs x0, cntvct_el0
		0xD65F03C0u,   // ret
	};
	uint8_t *p = mmap(NULL, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	if (p == MAP_FAILED || mprotect(p, 4096, PROT_READ | PROT_WRITE)) {
		printf("FAIL: could not get code memory to write\n");
		return 1;
	}
	memcpy(p, code, sizeof(code));
	printf("v_c4: making the counter read executable\n");
	fflush(stdout);
	if (mprotect(p, 4096, PROT_READ | PROT_EXEC)) {
		printf("FAIL: mprotect refused\n");
		return 1;
	}
	__builtin___clear_cache((char *)p, (char *)p + sizeof(code));
	printf("v_c4: counter %llu (FAIL: the code ran)\n",
	       (unsigned long long)((uint64_t (*)(void))(uintptr_t)p)());
	return 1;
}
