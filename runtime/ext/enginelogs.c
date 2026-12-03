// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - the engine's logs/ folder in memory (Phase 9,
// ADR 0018, STATUS question 9).
//
// TTREngine writes its log to logs/ beside itself, and on logging in that
// log gets "Successful login: <token>": a token the game server issued. The
// install folder is on the SD card, which every homebrew program can read,
// and rule 4 says a secret never reaches a file. The engine may not be
// changed (rule 2), so its logs/ folder is a tmpfs inside the kernel: the
// log never reaches the card. An exit-time scrub would not do: a fault ends
// the process silently (C1) and would leave the file behind. The cost is
// the engine's own log, which is gone at exit; the game log switch (ADR
// 0019) keeps its stdout, through the redaction filter, when the player
// wants it.
//
// Through the kernel's calls, so the console and the bench share it.
#include <stdio.h>
#include <lkl.h>
#include "enginelogs.h"

int enginelogs_mount(const char *game)
{
	// The kernel copies a whole page of mount options (copy_mount_options())
	// and, without an MMU, nothing stops it at the end of a short string:
	// the options sit in a page of their own (as in the hosts' hostfs mounts).
	static char options[4096] __attribute__((aligned(4096)));
	char path[256];
	struct lkl_stat st;
	long ret;

	if (lkl_sys_stat(game, &st) || (st.st_mode & 0170000) != 0040000)
		return 1;
	if (snprintf(path, sizeof(path), "%s/logs", game) >= (int)sizeof(path))
		return -LKL_ENAMETOOLONG;
	lkl_sys_mkdir(path, 0755);
	snprintf(options, sizeof(options), "size=%s,mode=0755", ENGINELOGS_SIZE);
	ret = lkl_sys_mount("tmpfs", path, "tmpfs", LKL_MS_NOSUID | LKL_MS_NODEV, options);
	return (int)ret;
}
