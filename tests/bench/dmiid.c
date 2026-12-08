// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the firmware identity a program reads (ADR 0030):
// LKL's SMBIOS table names gx as the system, as a virtual machine's names
// its hypervisor, and holds no identifier.
//   - sys_vendor and bios_vendor "Toontown-Rewritten-NX (unofficial)", product_name and
//     bios_version "gx";
//   - no product_uuid (the table's UUID is all zero: none), no serial
//     number, no board.
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static int failures;

static void check(int ok, const char *what)
{
	printf("%s  %s\n", ok ? "  ok" : "FAIL", what);
	if (!ok)
		failures++;
}

static int is(const char *name, const char *want)
{
	char path[128], line[128] = "";
	FILE *f;

	snprintf(path, sizeof(path), "/sys/class/dmi/id/%s", name);
	f = fopen(path, "r");
	if (!f)
		return 0;
	if (!fgets(line, sizeof(line), f))
		line[0] = 0;
	fclose(f);
	line[strcspn(line, "\n")] = 0;
	return !strcmp(line, want);
}

static int absent(const char *name)
{
	char path[128];
	struct stat st;

	snprintf(path, sizeof(path), "/sys/class/dmi/id/%s", name);
	return stat(path, &st) != 0;
}

int main(void)
{
	check(is("sys_vendor", "Toontown-Rewritten-NX (unofficial)"), "sys_vendor is \"Toontown-Rewritten-NX (unofficial)\"");
	check(is("product_name", "gx"), "product_name is \"gx\"");
	check(is("bios_vendor", "Toontown-Rewritten-NX (unofficial)"), "bios_vendor is \"Toontown-Rewritten-NX (unofficial)\"");
	check(is("bios_version", "gx"), "bios_version is \"gx\"");
	check(absent("product_uuid"), "no product_uuid");
	check(is("product_serial", ""), "no serial number");
	check(absent("board_vendor") && absent("board_name"), "no board");
	printf(failures ? "FAIL\n" : "PASS\n");
	return failures != 0;
}
