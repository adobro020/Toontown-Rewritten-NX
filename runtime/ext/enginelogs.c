// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the engine's logs/ folder in memory (Phase 9,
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
// enginelogs_dump() (Phase 11) writes those files into the host log after the
// engine exits, through the same filter as its stdout and only when the game
// log is on: the log file is where the engine puts its Python tracebacks. A
// fault (C1) loses them as before; nothing is ever written to the card's
// game/ folder.
//
// Through the kernel's calls, so the console and the bench share it.
#include <stdio.h>
#include <string.h>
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

struct dirent64 {
	unsigned long long d_ino;
	long long d_off;
	unsigned short d_reclen;
	unsigned char d_type;
	char d_name[];
};

#define LINE_MAX_DUMP 1024

struct liner {
	void (*out)(const char *fmt, ...);
	const char *name;
	char line[LINE_MAX_DUMP + 1];
	size_t len;
	int skip_partial;   // after a seek into the middle: drop up to the first newline
};

static void emit(struct liner *l)
{
	l->line[l->len] = 0;
	// A line of the file is one line of the log: no control characters.
	for (size_t i = 0; i < l->len; i++)
		if ((unsigned char)l->line[i] < 0x20 && l->line[i] != '\t')
			l->line[i] = ' ';
	l->out("[game log %s] %s\n", l->name, l->line);
	l->len = 0;
}

static void feed(struct liner *l, const char *buf, long n)
{
	for (long i = 0; i < n; i++) {
		char c = buf[i];

		if (l->skip_partial) {
			if (c == '\n')
				l->skip_partial = 0;
			continue;
		}
		if (c == '\n') {
			emit(l);
			continue;
		}
		if (c == '\r')
			continue;
		l->line[l->len++] = c;
		if (l->len == LINE_MAX_DUMP)
			emit(l);   // a long line goes out in pieces
	}
}

// Reads [from, to) of fd into the liner.
static void copy_range(int fd, unsigned long long from, unsigned long long to, struct liner *l)
{
	char buf[4096];
	long sp[6] = { fd, (long)from, 0 /* SEEK_SET */ };

	if (lkl_syscall(__lkl__NR_lseek, sp) < 0)
		return;
	while (from < to) {
		unsigned long long want = to - from < sizeof(buf) ? to - from : sizeof(buf);
		long n = lkl_sys_read(fd, buf, (size_t)want);

		if (n <= 0)
			break;
		feed(l, buf, n);
		from += (unsigned long long)n;
	}
}

static void dump_file(const char *path, const char *name, unsigned long long size,
		      void (*out)(const char *fmt, ...))
{
	static struct liner l;
	long op[6] = { LKL_AT_FDCWD, (long)path, LKL_O_RDONLY, 0 };
	int fd = (int)lkl_syscall(__lkl__NR_openat, op);

	if (fd < 0) {
		out("gx: the game's log %s: %s\n", name, lkl_strerror(fd));
		return;
	}
	memset(&l, 0, sizeof(l));
	l.out = out;
	l.name = name;
	out("gx: the game's log %s: %llu bytes, through the filter%s\n", name, size,
	    size > ENGINELOGS_DUMP_HEAD + ENGINELOGS_DUMP_TAIL ? " (its start and its end)" : "");
	if (size <= ENGINELOGS_DUMP_HEAD + ENGINELOGS_DUMP_TAIL) {
		copy_range(fd, 0, size, &l);
	} else {
		copy_range(fd, 0, ENGINELOGS_DUMP_HEAD, &l);
		if (l.len)
			emit(&l);
		out("gx: the game's log %s: %llu bytes left out here\n", name,
		    size - ENGINELOGS_DUMP_HEAD - ENGINELOGS_DUMP_TAIL);
		l.skip_partial = 1;
		copy_range(fd, size - ENGINELOGS_DUMP_TAIL, size, &l);
	}
	if (l.len)
		emit(&l);
	lkl_sys_close(fd);
}

int enginelogs_dump(const char *game, void (*out)(const char *fmt, ...))
{
	char dir[256], path[512], buf[2048];
	long fd, n;
	int files = 0;

	if (snprintf(dir, sizeof(dir), "%s/logs", game) >= (int)sizeof(dir))
		return 0;
	{
		long params[6] = { LKL_AT_FDCWD, (long)dir, LKL_O_RDONLY | LKL_O_DIRECTORY, 0 };

		fd = lkl_syscall(__lkl__NR_openat, params);
	}
	if (fd < 0) {
		out("gx: the game's logs/: %s\n", lkl_strerror((int)fd));
		return 0;
	}
	for (;;) {
		long gp[6] = { fd, (long)buf, sizeof(buf) };

		n = lkl_syscall(__lkl__NR_getdents64, gp);
		if (n <= 0)
			break;
		for (long off = 0; off < n;) {
			struct dirent64 *d = (struct dirent64 *)(buf + off);
			struct lkl_stat st;

			off += d->d_reclen;
			if (d->d_name[0] == '.')
				continue;
			if (snprintf(path, sizeof(path), "%s/%s", dir, d->d_name) >= (int)sizeof(path))
				continue;
			if (lkl_sys_stat(path, &st) || (st.st_mode & 0170000) != 0100000)
				continue;
			dump_file(path, d->d_name, (unsigned long long)st.st_size, out);
			files++;
		}
	}
	lkl_sys_close((int)fd);
	if (!files)
		out("gx: the game's logs/ is empty\n");
	return files;
}
