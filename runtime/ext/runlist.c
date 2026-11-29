// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - a list of guest programs run one after the other in
// one process (work item 8): the console's test build, and the bench's run of
// the same list (so the path the console takes is tested first, CLAUDE.md
// "test tiers").
//
// gx runs one program per process: when it exits, the host exits. With a
// list, host_exit() asks runlist_exited() instead, which records the result
// and starts the next program in place (gx_next_program(), the second half of
// execve), until the list is done.
//
// List file: one program per line, "<name> <path> [arguments...]"; blank lines
// and lines starting with '#' are skipped. A program passes when it exits 0,
// printed a line that is exactly "PASS" and none that starts with "FAIL".
#include <stdlib.h>
#include <string.h>
#include "gx.h"
#include "gxext.h"
#include "runlist.h"

#define MAX_PROGRAMS 64
#define MAX_ARGS 16

static struct program {
	char *name;
	char *argv[MAX_ARGS + 1];
	int argc;
	int passed_line, failed_line, code, done;
} programs[MAX_PROGRAMS];
static int count, current = -1;
static char **environment;
static uint64_t started_ns;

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
		while ((word = strtok_r(NULL, " \t", &save)) && p->argc < MAX_ARGS)
			p->argv[p->argc++] = word;
		if (!p->argc) {
			free(line);
			continue;
		}
		count++;
	}
	return count;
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
	started_ns = host_now_ns();
	host_log("TEST %s begin: %s\n", programs[0].name, programs[0].argv[0]);
	host_stage(programs[0].name, 1, 0);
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
	host_stage(p->name, 0, code);
	host_log("TEST %s %s (exit %d, %lu ms)\n", p->name,
		 !code && p->passed_line && !p->failed_line ? "PASS" : "FAIL", code,
		 (unsigned long)((host_now_ns() - started_ns) / 1000000));
	if (++current < count) {
		p = &programs[current];
		started_ns = host_now_ns();
		host_log("TEST %s begin: %s\n", p->name, p->argv[0]);
		host_stage(p->name, 1, 0);
		gx_next_program(p->argc, p->argv, environment);
		// gx_next_program() only returns if the program could not be
		// loaded: that one fails, and the list goes on.
		runlist_exited(127);
		return;
	}
	for (int i = 0; i < count; i++)
		passed += !programs[i].code && programs[i].passed_line && !programs[i].failed_line;
	host_log("tests done: %d passed, %d failed, of %d\n", passed, count - passed, count);
	current = -1;
}

int runlist_failures(void)
{
	int failed = 0;

	for (int i = 0; i < count; i++)
		failed += !(programs[i].done && !programs[i].code && programs[i].passed_line &&
			    !programs[i].failed_line);
	return failed;
}
