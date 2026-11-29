// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - folders of the host mounted with hostfs (work item
// 8: the console mounts data/, game/ and cache/ of its folder on the SD
// card). Writes a file into /mnt/data, reads it back, lists the folder, and
// checks that the guest cannot mount hostfs itself (rule 6: only the host
// chooses which folders of the card the guest sees).
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	const char *dir = argc > 1 ? argv[1] : "/mnt/data";
	char path[256], back[64] = { 0 };
	int failures = 0, entries = 0;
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
	while (d && (e = readdir(d)))
		entries++;
	if (d)
		closedir(d);
	printf("%s: wrote and read back a file, %d entries listed\n", dir, entries);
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
