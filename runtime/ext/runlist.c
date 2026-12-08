// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - a list of guest programs run one after the other in
// one process (work item 8): the console's test build, and the bench's run of
// the same list (so the path the console takes is tested first, CLAUDE.md
// "test tiers").
//
// gx runs one program per process: when it exits, the host exits. With a
// list, host_exit() asks runlist_exited() instead, which records the result
// and starts the next program in place (gx_next_program(), the second half of
// execve), until the list is done.
//
// List file: one program per line,
//   <name> [@<script>] [NAME=VALUE...] <path> [arguments...]
// blank lines and lines starting with '#' are skipped. @<script> is a guest
// path of a protocol script the host's driver follows while the program runs
// (runtime/ext/protodrive.c, Phase 5); NAME=VALUE words are added to that
// program's environment. A program passes when it exits 0, printed a line
// that is exactly "PASS" and none that starts with "FAIL", and its script (if
// any) reached its end.
//
// A program named "play" is the game, not a test (Phase 9: the console's
// list, /etc/console.txt): it passes when it exits 0, and its output is
// never read for PASS or FAIL (what the engine prints decides nothing).
#include <stdlib.h>
#include <string.h>
#include "gx.h"
#include "gxext.h"
#include "runlist.h"

#define MAX_PROGRAMS 64
#define MAX_ARGS 16
#define MAX_ENV_EXTRA 8

static struct program {
	char *name;
	char *script;
	char *argv[MAX_ARGS + 1];
	char **envp;
	int argc;
	int passed_line, failed_line, code, done;
} programs[MAX_PROGRAMS];
static int count, current = -1;
static char **environment;
static uint64_t started_ns;
static void (*driver_start)(const char *name, const char *script);
static int (*driver_finish)(void);

void runlist_set_driver(void (*start)(const char *name, const char *script), int (*finish)(void))
{
	driver_start = start;
	driver_finish = finish;
}

static int is_play(const struct program *p)
{
	return !strcmp(p->name, "play");
}

static int program_passed(const struct program *p)
{
	if (is_play(p))
		return p->done && !p->code && !p->failed_line;
	return p->done && !p->code && p->passed_line && !p->failed_line;
}

static void begin(struct program *p)
{
	started_ns = host_now_ns();
	host_log("TEST %s begin: %s%s%s\n", p->name, p->argv[0], p->script ? " with script " : "",
		 p->script ? p->script : "");
	host_stage(p->name, 1, 0);
	if (p->script && driver_start)
		driver_start(p->name, p->script);
}

// The base environment and the program's own NAME=VALUE words, which
// replace a base variable of the same name (glibc's getenv takes the first
// of two, Python's os.environ the last: there must be one).
static char **program_env(char **extra, int n)
{
	int base = 0, k = 0;
	char **env;

	if (!n)
		return environment;
	while (environment[base])
		base++;
	env = calloc(base + n + 1, sizeof(char *));
	if (!env)
		return environment;
	for (int i = 0; i < base; i++) {
		size_t len = strcspn(environment[i], "=");
		int replaced = 0;

		for (int j = 0; j < n && !replaced; j++)
			replaced = !strncmp(environment[i], extra[j], len + 1);
		if (!replaced)
			env[k++] = environment[i];
	}
	memcpy(env + k, extra, n * sizeof(char *));
	return env;
}

int runlist_load(const char *text, char **envp)
{
	const char *at = text;

	environment = envp;
	while (*at && count < MAX_PROGRAMS) {
		const char *end = strchr(at, '\n');
		size_t len = end ? (size_t)(end - at) : strlen(at);
		char *line = malloc(len + 1), *save = NULL, *word;
		struct program *p = &programs[count];

		if (!line)
			return -1;
		memcpy(line, at, len);
		line[len] = 0;
		at += len + (end ? 1 : 0);
		if (len && line[len - 1] == '\r')
			line[len - 1] = 0;
		word = strtok_r(line, " \t", &save);
		if (!word || word[0] == '#') {
			free(line);
			continue;
		}
		p->name = word;   // the line's memory lives as long as the list
		{
			char *extra[MAX_ENV_EXTRA];
			int n_extra = 0;

			while ((word = strtok_r(NULL, " \t", &save))) {
				if (!p->argc && word[0] == '@' && !p->script)
					p->script = word + 1;
				else if (!p->argc && word[0] != '/' && strchr(word, '=') && n_extra < MAX_ENV_EXTRA)
					extra[n_extra++] = word;
				else if (p->argc < MAX_ARGS)
					p->argv[p->argc++] = word;
			}
			p->envp = program_env(extra, n_extra);
		}
		if (!p->argc) {
			free(line);
			continue;
		}
		count++;
	}
	return count;
}

char **runlist_envp(void)
{
	return current >= 0 ? programs[current].envp : environment;
}

int runlist_active(void)
{
	return current >= 0;
}

const char *runlist_first(int *argc, char ***argv)
{
	if (!count)
		return NULL;
	current = 0;
	begin(&programs[0]);
	*argc = programs[0].argc;
	*argv = programs[0].argv;
	return programs[0].argv[0];
}

void runlist_line(const char *line)
{
	struct program *p;

	if (current < 0)
		return;
	p = &programs[current];
	if (is_play(p))
		return;
	if (!strcmp(line, "PASS"))
		p->passed_line = 1;
	else if (!strncmp(line, "FAIL", 4))
		p->failed_line = 1;
}

void runlist_exited(int code)
{
	struct program *p;
	int passed = 0;

	if (current < 0)
		return;
	p = &programs[current];
	p->code = code;
	p->done = 1;
	if (p->script && driver_finish && driver_finish())
		p->failed_line = 1;
	host_stage(p->name, 0, code);
	host_log("TEST %s %s (exit %d, %lu ms)\n", p->name, program_passed(p) ? "PASS" : "FAIL", code,
		 (unsigned long)((host_now_ns() - started_ns) / 1000000));
	host_program_ended(p->name);
	if (++current < count) {
		p = &programs[current];
		begin(p);
		gx_next_program(p->argc, p->argv, p->envp);
		// gx_next_program() only returns if the program could not be
		// loaded: that one fails, and the list goes on.
		runlist_exited(127);
		return;
	}
	for (int i = 0; i < count; i++)
		passed += program_passed(&programs[i]);
	host_log("tests done: %d passed, %d failed, of %d\n", passed, count - passed, count);
	current = -1;
}

const char *runlist_choose(const char *default_path, const char *selector, char *out, size_t len)
{
	size_t n;

	if (!selector)
		return default_path;
	n = strcspn(selector, "\r\n");
	for (size_t i = 0; i < n; i++)
		if (!((selector[i] >= 'a' && selector[i] <= 'z') || (selector[i] >= '0' && selector[i] <= '9') ||
		      selector[i] == '_' || selector[i] == '-'))
			n = 0;
	if (n < 1 || n > 32 || len < n + 32) {
		host_log("gx: %s does not name a list (1-32 of a-z 0-9 _ -); running %s\n", RUNLIST_SELECTOR,
			 default_path);
		return default_path;
	}
	memcpy(out, "/etc/console-", 13);
	memcpy(out + 13, selector, n);
	memcpy(out + 13 + n, ".txt", 5);
	host_log("gx: %s chose %s\n", RUNLIST_SELECTOR, out);
	return out;
}

int runlist_failures(void)
{
	int failed = 0;

	for (int i = 0; i < count; i++)
		failed += !program_passed(&programs[i]);
	return failed;
}
