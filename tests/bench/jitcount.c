// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - how many code mappings gx's loader can make (STATUS
// open question 15).
//
//   jitcount <max>
//
// Maps the code segment of /lib/libjitprobe.so again and again, each mapping
// at its own address (what ld.so does for every library), until the mapping
// is refused or <max> are made, then gives them all back. On the console
// each one is a call to RO's MapJitCode at an address gx chose in its window
// of images; Phase 1 found the kernel refuses about the 271st small JIT region
// RO places at random. The program prints how many it made, what gx counts
// (sys.info), and passes either way: the count is the result.
#include <elf.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "nx2host.h"

int main(int argc, char **argv)
{
	int max = argc > 1 ? atoi(argv[1]) : 100, made = 0, fd;
	Elf64_Ehdr eh;
	Elf64_Phdr ph[16];
	off_t off = 0;
	size_t len = 0;
	void **maps;
	struct nx2host_info before, at_most;

	fd = open("/lib/libjitprobe.so", O_RDONLY);
	if (fd < 0 || pread(fd, &eh, sizeof(eh), 0) != sizeof(eh) || eh.e_phnum > 16 ||
	    pread(fd, ph, eh.e_phnum * sizeof(ph[0]), eh.e_phoff) != (ssize_t)(eh.e_phnum * sizeof(ph[0]))) {
		printf("FAIL: cannot read /lib/libjitprobe.so\n");
		return 1;
	}
	for (int i = 0; i < eh.e_phnum; i++)
		if (ph[i].p_type == PT_LOAD && (ph[i].p_flags & PF_X)) {
			off = ph[i].p_offset & ~4095UL;
			len = ph[i].p_filesz + (ph[i].p_offset & 4095);
		}
	maps = calloc(max, sizeof(void *));
	if (!len || !maps) {
		printf("FAIL: no code segment\n");
		return 1;
	}
	nx2host_info(&before);
	printf("jitcount: code segment %zu bytes at file offset %#lx; before: %u code mappings, %llu blocks\n",
	       len, (unsigned long)off, before.code, (unsigned long long)before.blocks);
	fflush(stdout);
	for (; made < max; made++) {
		maps[made] = mmap(NULL, len, PROT_READ | PROT_EXEC, MAP_PRIVATE, fd, off);
		if (maps[made] == MAP_FAILED)
			break;
		if (made % 50 == 49) {
			nx2host_info(&at_most);
			printf("jitcount: %d made, gx counts %u code mappings, %llu blocks\n", made + 1,
			       at_most.code, (unsigned long long)at_most.blocks);
			fflush(stdout);
		}
	}
	nx2host_info(&at_most);
	printf("jitcount: %d of %d mappings made (%s); gx counted %u code mappings at most, %llu blocks at most\n",
	       made, max, made < max ? "refused after that" : "none refused", at_most.code_peak,
	       (unsigned long long)at_most.blocks_peak);
	for (int i = 0; i < made; i++)
		munmap(maps[i], len);
	nx2host_info(&at_most);
	printf("jitcount: all given back: %u code mappings now, %llu blocks\n", at_most.code,
	       (unsigned long long)at_most.blocks);
	close(fd);
	printf("PASS\n");
	return 0;
}
