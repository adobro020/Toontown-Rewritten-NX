// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - empties the guest's TMPDIR at start (issue #21).
//
// TMPDIR is /mnt/cache/tmp, on the SD card (ADR 0011 §6: tmpfs would eat the
// kernel's 256 MB). A process that ends without cleaning up leaves its files
// there: a fault ends it silently (C1), HOME or sleep may stop it, and the
// launcher's downloads can be hundreds of MB. Before the first program the
// host empties that one folder, which is inside the app's own (rule 6), and
// logs a count and a size. Through the kernel's calls, so the same code runs
// on the bench (hostfs over a host folder) and the console (hostfs_nx).
#include <string.h>
#include <lkl.h>
#include "cachetmp.h"

#define DEPTH_MAX 16

struct dirent64 {
	unsigned long long d_ino;
	long long d_off;
	unsigned short d_reclen;
	unsigned char d_type;
	char d_name[];
};

static int empty(const char *dir, int depth, unsigned long *files, unsigned long long *bytes)
{
	char buf[2048], path[512];
	long params[6] = { LKL_AT_FDCWD, (long)dir, LKL_O_RDONLY, 0 };
	long fd = lkl_syscall(__lkl__NR_openat, params), n;
	int ret = 0;

	if (fd < 0)
		return (int)fd;
	// Read the whole folder before removing: hostfs's positions in a folder
	// that changes are not to be trusted.
	for (;;) {
		long gp[6] = { fd, (long)buf, sizeof(buf) };
		int removed = 0;

		n = lkl_syscall(__lkl__NR_getdents64, gp);
		if (n <= 0)
			break;
		for (long off = 0; off < n;) {
			struct dirent64 *d = (struct dirent64 *)(buf + off);
			struct lkl_stat st;
			long sp[6] = { LKL_AT_FDCWD, (long)path, (long)&st, LKL_AT_SYMLINK_NOFOLLOW };

			off += d->d_reclen;
			if (!strcmp(d->d_name, ".") || !strcmp(d->d_name, ".."))
				continue;
			if (strlen(dir) + strlen(d->d_name) + 2 > sizeof(path))
				continue;
			strcpy(path, dir);
			strcat(path, "/");
			strcat(path, d->d_name);
			if (lkl_syscall(__lkl__NR_newfstatat, sp))
				continue;
			if ((st.st_mode & 0170000) == 0040000) {
				long up[6] = { LKL_AT_FDCWD, (long)path, LKL_AT_REMOVEDIR };

				if (depth < DEPTH_MAX)
					empty(path, depth + 1, files, bytes);
				if (!lkl_syscall(__lkl__NR_unlinkat, up))
					removed++;
			} else {
				long up[6] = { LKL_AT_FDCWD, (long)path, 0 };

				if (!lkl_syscall(__lkl__NR_unlinkat, up)) {
					(*files)++;
					*bytes += (unsigned long long)st.st_size;
					removed++;
				}
			}
		}
		if (removed) {
			// Start the folder again from the top.
			long lp[6] = { fd, 0, 0 };

			lkl_syscall(__lkl__NR_lseek, lp);
		}
	}
	lkl_sys_close((int)fd);
	if (n < 0)
		ret = (int)n;
	return ret;
}

int cachetmp_empty(const char *dir, unsigned long *files, unsigned long long *bytes)
{
	*files = 0;
	*bytes = 0;
	return empty(dir, 0, files, bytes);
}
