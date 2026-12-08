// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: file I/O on the game/ folder (the SD
// card's sdmc:/switch/Toontown-Rewritten-NX/game/, mounted at /mnt/game by the host; a
// host folder on the bench). The engine reads its multifiles there with
// read and lseek (Phase 2: 292,000 of each to the title screen) and writes
// settings.json and its logs. Writes a 4 MB file, reads it back in pieces
// at random offsets with lseek+read and pread, appends, renames, lists the
// folder, stats, and removes everything it made.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "x64test.h"

#define SIZE (4 << 20)

static uint8_t at(size_t i) { return (uint8_t)(i * 2654435761u >> 13); }

int main(int argc, char **argv)
{
	const char *dir = argc > 1 ? argv[1] : "/mnt/game";
	char path[600], path2[600], sub[512];
	static uint8_t buf[SIZE], back[65536];

	snprintf(sub, sizeof(sub), "%.400s/x64-files-test", dir);
	snprintf(path, sizeof(path), "%s/data.bin", sub);
	snprintf(path2, sizeof(path2), "%s/renamed.bin", sub);
	CHECK(mkdir(sub, 0755) == 0 || errno == EEXIST, "mkdir %s: %s", sub, strerror(errno));
	for (size_t i = 0; i < SIZE; i++)
		buf[i] = at(i);

	int fd = open(path, O_CREAT | O_TRUNC | O_WRONLY, 0644);
	CHECK(fd >= 0, "create %s: %s", path, strerror(errno));
	if (fd < 0)
		return x64_done();
	for (size_t off = 0; off < SIZE; off += 100000) {
		size_t n = SIZE - off < 100000 ? SIZE - off : 100000;
		CHECK(write(fd, buf + off, n) == (ssize_t)n, "write at %zu", off);
	}
	CHECK(fsync(fd) == 0, "fsync");
	close(fd);

	struct stat st;
	CHECK(stat(path, &st) == 0 && st.st_size == SIZE, "stat size %lld", (long long)st.st_size);
	fd = open(path, O_RDONLY);
	CHECK(fd >= 0, "open for reading");
	uint64_t r = 12345;
	long bad = 0;
	for (int i = 0; i < 2000; i++) {   /* the engine's pattern: lseek then read */
		r = r * 6364136223846793005ULL + 1;
		size_t off = (r >> 20) % (SIZE - 4096), n = 1 + (r >> 8) % 4096;
		if (lseek(fd, (off_t)off, SEEK_SET) != (off_t)off || read(fd, back, n) != (ssize_t)n) {
			bad++;
			continue;
		}
		bad += memcmp(back, buf + off, n) != 0;
	}
	CHECK(bad == 0, "%ld of 2000 lseek+read pieces wrong", bad);
	CHECK(pread(fd, back, 65536, SIZE - 65536) == 65536 && !memcmp(back, buf + SIZE - 65536, 65536),
	      "pread of the last 64 KB");
	CHECK(lseek(fd, 0, SEEK_END) == SIZE, "SEEK_END");
	close(fd);

	fd = open(path, O_WRONLY | O_APPEND);
	CHECK(fd >= 0 && write(fd, "tail", 4) == 4, "append");
	close(fd);
	CHECK(stat(path, &st) == 0 && st.st_size == SIZE + 4, "size after append %lld", (long long)st.st_size);
	CHECK(rename(path, path2) == 0, "rename: %s", strerror(errno));
	CHECK(access(path, F_OK) != 0 && access(path2, R_OK) == 0, "renamed file where it should be");

	DIR *d = opendir(sub);
	int found = 0, entries = 0;
	CHECK(d != NULL, "opendir %s", sub);
	for (struct dirent *e; d && (e = readdir(d));) {
		entries++;
		found += !strcmp(e->d_name, "renamed.bin");
	}
	if (d)
		closedir(d);
	CHECK(found == 1 && entries == 3, "listing: %d entries, renamed.bin %d time(s)", entries, found);
	CHECK(unlink(path2) == 0, "unlink: %s", strerror(errno));
	CHECK(rmdir(sub) == 0, "rmdir: %s", strerror(errno));
	printf("files: 4 MB written and read back in %s, 2000 random pieces\n", dir);
	return x64_done();
}
