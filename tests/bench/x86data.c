// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 images are data (architecture decision 4).
//
// Maps /data/x86-blob.elf (an ELF header of machine x86-64 followed by words
// that look like svc #0 and mrs cntvct_el0, tests/bench/lib/make_x86_blob.py)
// with PROT_READ | PROT_EXEC three ways, and checks that every byte is what
// the file holds: gx must not patch it. The ways: a mapping gx places; a
// mapping at a fixed address inside a reservation the program made (how
// loaders such as Box64's map a program's segments); and an mprotect to
// PROT_READ | PROT_EXEC after a PROT_READ mapping. gx's log says where each
// went (the bench script checks they stayed out of the window of images).
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static int failures;

static uint64_t fnv1a(const unsigned char *p, size_t n)
{
	uint64_t h = 1469598103934665603ULL;

	for (size_t i = 0; i < n; i++)
		h = (h ^ p[i]) * 1099511628211ULL;
	return h;
}

static void check(const char *how, const unsigned char *mapped, const unsigned char *file, size_t n)
{
	uint64_t a = fnv1a(file, n), b = fnv1a(mapped, n);

	printf("%s: file %016llx, mapped %016llx: %s\n", how, (unsigned long long)a, (unsigned long long)b,
	       a == b && !memcmp(mapped, file, n) ? "identical" : "CHANGED");
	if (a != b || memcmp(mapped, file, n)) {
		printf("FAIL: %s changed the bytes\n", how);
		failures++;
	}
}

int main(void)
{
	const char *path = "/data/x86-blob.elf";
	int fd = open(path, O_RDONLY);
	unsigned char *file, *m;
	size_t len, svc = 0, cnt = 0;
	off_t end;

	if (fd < 0 || (end = lseek(fd, 0, SEEK_END)) <= 0) {
		printf("FAIL: cannot open %s\n", path);
		return 1;
	}
	len = (size_t)end;
	file = malloc(len);
	if (!file || pread(fd, file, len, 0) != (ssize_t)len) {
		printf("FAIL: cannot read %s\n", path);
		return 1;
	}
	for (size_t i = 64; i + 4 <= len; i += 4) {
		uint32_t w;

		memcpy(&w, file + i, 4);
		svc += w == 0xD4000001u;
		cnt += (w & 0xFFFFFFE0u) == 0xD53BE040u;
	}
	printf("%s: %zu bytes, machine %u, %zu svc #0 patterns, %zu cntvct_el0 patterns\n", path, len,
	       file[18] | file[19] << 8, svc, cnt);
	if (!svc || !cnt)
		failures++;

	m = mmap(NULL, len, PROT_READ | PROT_EXEC, MAP_PRIVATE, fd, 0);
	if (m == MAP_FAILED) {
		printf("FAIL: mmap PROT_READ|PROT_EXEC\n");
		failures++;
	} else {
		printf("placed: at %p\n", (void *)m);
		check("placed", m, file, len);
		munmap(m, len);
	}

	{
		size_t span = len + (64 << 10);
		unsigned char *r = mmap(NULL, span, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

		m = r == MAP_FAILED ? MAP_FAILED
				    : mmap(r + 4096, len, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_FIXED, fd, 0);
		if (m == MAP_FAILED) {
			printf("FAIL: mmap MAP_FIXED in a reservation\n");
			failures++;
		} else {
			printf("fixed: at %p (reservation at %p)\n", (void *)m, (void *)r);
			check("fixed", m, file, len);
		}
		if (r != MAP_FAILED)
			munmap(r, span);
	}

	m = mmap(NULL, len, PROT_READ, MAP_PRIVATE, fd, 0);
	if (m == MAP_FAILED || mprotect(m, len, PROT_READ | PROT_EXEC)) {
		printf("FAIL: mmap PROT_READ then mprotect PROT_READ|PROT_EXEC\n");
		failures++;
	} else {
		printf("mprotect: at %p\n", (void *)m);
		check("mprotect", m, file, len);
		munmap(m, len);
	}
	close(fd);
	free(file);
	printf("%s\n", failures ? "FAIL" : "PASS");
	return failures ? 1 : 0;
}
