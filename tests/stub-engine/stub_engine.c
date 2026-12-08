// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the stub engine: what the launcher adapter's
// handoff starts in tests instead of Box64 + TTREngine (Phase 5).
//
//   stub-engine <engine path>
//
// Reports whether TTR_GAMESERVER and TTR_PLAYCOOKIE are present (never
// their values), its working directory and its arguments; under gx, the
// runtime's counters (guest threads and committed memory, nx2host.h), so a
// test can see the interpreter's threads and memory are gone after execve.
// One JSON line to NX2_HOST_OUT (the protocol's descriptor, inherited
// across execve), the same facts as text lines on stdout, then "PASS" or
// "FAIL ..." (runlist.c on the console). The same source builds for macOS
// (no nx2host: -DSTUB_NO_NX2HOST) and for the aarch64 guest.
#define _GNU_SOURCE
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifndef STUB_NO_NX2HOST
#include "nx2host.h"
#endif

// A JSON string of a path: our paths have no quotes or controls, but be safe.
static void json_str(char *out, size_t cap, const char *s)
{
	size_t n = 0;

	out[n++] = '"';
	for (; *s && n + 8 < cap; s++) {
		if (*s == '"' || *s == '\\')
			out[n++] = '\\';
		if ((unsigned char)*s < 0x20)
			continue;
		out[n++] = *s;
	}
	out[n++] = '"';
	out[n] = 0;
}

int main(int argc, char **argv)
{
	char cwd[PATH_MAX] = "?", jcwd[PATH_MAX + 8], jarg0[PATH_MAX + 8], jarg1[PATH_MAX + 8];
	char line[4 * PATH_MAX + 512], counters[160] = "null";
	const char *game = getenv("NX2_GAME"), *out_fd = getenv("NX2_HOST_OUT");
	int gameserver = getenv("TTR_GAMESERVER") != NULL && *getenv("TTR_GAMESERVER");
	int playvar = getenv("TTR_PLAYCOOKIE") != NULL && *getenv("TTR_PLAYCOOKIE");
	long threads = -1;
	unsigned long long committed = 0;
	int ok, cwd_ok, arg_ok, threads_ok = 1;
	size_t n;

	if (!getcwd(cwd, sizeof(cwd)))
		strcpy(cwd, "?");
	if (!game)
		game = "/mnt/game";
#ifndef STUB_NO_NX2HOST
	{
		struct nx2host_info info;

		if (nx2host_version() >= 1 && nx2host_info(&info) == 0) {
			threads = info.threads;
			committed = (unsigned long long)info.committed;
			snprintf(counters, sizeof(counters), "{\"threads\":%ld,\"committed\":%llu}", threads, committed);
			threads_ok = threads == 1;
		}
	}
#endif
	{
		char real_game[PATH_MAX];

		cwd_ok = realpath(game, real_game) && !strcmp(cwd, real_game);
		n = strlen(real_game);
		arg_ok = cwd_ok && argc == 2 && !strncmp(argv[1], real_game, n) && !strcmp(argv[1] + n, "/TTREngine");
	}
	json_str(jcwd, sizeof(jcwd), cwd);
	json_str(jarg0, sizeof(jarg0), argc > 0 ? argv[0] : "");
	json_str(jarg1, sizeof(jarg1), argc > 1 ? argv[1] : "");
	snprintf(line, sizeof(line),
		 "{\"type\":\"engine\",\"gameserver_set\":%s,\"playvar_set\":%s,\"cwd\":%s,\"argc\":%d,"
		 "\"argv0\":%s,\"argv1\":%s,\"runtime\":%s}\n",
		 gameserver ? "true" : "false", playvar ? "true" : "false", jcwd, argc, jarg0, jarg1, counters);
	if (out_fd) {
		int fd = atoi(out_fd);
		size_t len = strlen(line), done = 0;

		while (done < len) {
			ssize_t w = write(fd, line + done, len - done);

			if (w <= 0)
				break;
			done += (size_t)w;
		}
	}
	printf("stub-engine: TTR_GAMESERVER %s, TTR_PLAYCOOKIE %s\n", gameserver ? "present" : "missing",
	       playvar ? "present" : "missing");
	printf("stub-engine: working directory %s (%s)\n", cwd, cwd_ok ? "the install directory" : "NOT the install directory");
	printf("stub-engine: %d arguments: %s %s\n", argc, argc > 0 ? argv[0] : "", argc > 1 ? argv[1] : "");
	if (threads >= 0)
		printf("stub-engine: runtime: %ld guest thread(s), %llu KB committed\n", threads, committed >> 10);
	ok = gameserver && playvar && cwd_ok && arg_ok && threads_ok;
	if (ok)
		printf("PASS\n");
	else
		printf("FAIL stub-engine:%s%s%s%s%s\n", gameserver ? "" : " no TTR_GAMESERVER",
		       playvar ? "" : " no TTR_PLAYCOOKIE", cwd_ok ? "" : " wrong working directory",
		       arg_ok ? "" : " wrong arguments", threads_ok ? "" : " interpreter threads left");
	fflush(stdout);
	return ok ? 0 : 1;
}
