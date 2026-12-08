// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - folders of the host mounted with hostfs (work item
// 8: the console mounts data/, game/ and cache/ of its folder on the SD
// card). Writes a file into /mnt/data, reads it back, lists the folder, and
// checks that the guest cannot mount hostfs itself (rule 6: only the host
// chooses which folders of the card the guest sees).
//
// Phase 4: the listing must show the file (issue #16: the console listed
// none; an opendir failure is now printed with its errno), and a folder made
// with mkdir must be usable at once: a file made in it, listed, removed, the
// folder removed; then a symbolic link (hostfs kept the new name negative,
// runtime/lkl/hostfs-names.patch).
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

static int fail(const char *what, const char *path)
{
	printf("check: %s %s: FAILED (%s)\n", what, path, strerror(errno));
	return 1;
}

// A folder made here is usable at once: a file in it, listed, removed, the
// folder removed; a symbolic link made, read, removed.
static int made_folder(const char *dir)
{
	char sub[256], file[300], link[256], target[64] = { 0 };
	int failures = 0, seen = 0;
	struct dirent *e;
	FILE *f;
	DIR *d;

	snprintf(sub, sizeof(sub), "%s/mounts-test.d", dir);
	snprintf(file, sizeof(file), "%s/inside.txt", sub);
	snprintf(link, sizeof(link), "%s/mounts-test.link", dir);
	if (mkdir(sub, 0755))
		return fail("mkdir", sub);
	f = fopen(file, "w");
	if (!f)
		return fail("a file in the new folder", file);
	fputs("inside\n", f);
	fclose(f);
	d = opendir(sub);
	if (!d)
		failures += fail("opendir", sub);
	while (d && (e = readdir(d)))
		seen |= !strcmp(e->d_name, "inside.txt");
	if (d)
		closedir(d);
	if (!seen) {
		printf("check: the new folder lists its file: FAILED\n");
		failures++;
	}
	if (unlink(file))
		failures += fail("unlink", file);
	if (rmdir(sub))
		failures += fail("rmdir", sub);
	if (symlink("mounts-test.d", link))
		failures += fail("symlink", link);
	else if (readlink(link, target, sizeof(target) - 1) < 0 || strcmp(target, "mounts-test.d"))
		failures += fail("readlink", link);
	if (unlink(link) && errno != ENOENT)
		failures += fail("unlink", link);
	printf("%s: a new folder: made, a file in it, listed, removed; a link: %s\n", dir,
	       failures ? "FAILED" : "ok");
	return failures;
}

int main(int argc, char **argv)
{
	const char *dir = argc > 1 ? argv[1] : "/mnt/data";
	char path[256], back[64] = { 0 };
	int failures = 0, entries = 0, seen = 0;
	struct dirent *e;
	FILE *f;
	DIR *d;

	snprintf(path, sizeof(path), "%s/mounts-test.txt", dir);
	f = fopen(path, "w");
	if (!f || fputs("through hostfs\n", f) < 0 || fclose(f)) {
		printf("FAIL: write %s: %s\n", path, strerror(errno));
		return 1;
	}
	f = fopen(path, "r");
	if (!f || !fgets(back, sizeof(back), f) || strcmp(back, "through hostfs\n"))
		failures++;
	if (f)
		fclose(f);
	d = opendir(dir);
	if (!d)
		printf("check: opendir %s: FAILED (%s)\n", dir, strerror(errno));
	while (d && (e = readdir(d))) {
		entries++;
		if (!strcmp(e->d_name, "mounts-test.txt"))
			seen = 1;
	}
	if (d)
		closedir(d);
	printf("%s: wrote and read back a file, %d entries listed\n", dir, entries);
	if (!seen) {
		printf("check: the listing shows the file: FAILED\n");
		failures++;
	}
	failures += made_folder(dir);
	if (unlink(path))
		failures++;
	mkdir("/mnt/escape", 0755);
	if (mount("none", "/mnt/escape", "hostfs", 0, "/") == 0 || errno != EPERM) {
		printf("FAIL: the guest mounted hostfs (errno %d)\n", errno);
		failures++;
	} else {
		printf("a mount of hostfs by the guest: refused (EPERM)\n");
	}
	printf("%s\n", failures ? "FAIL" : "PASS");
	return failures ? 1 : 0;
}
