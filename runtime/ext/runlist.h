// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - programs run one after the other in one process
// (runlist.c).
#pragma once

#include <stddef.h>

// Parses the list (the text of the file). envp is the environment every
// program gets; it must outlive the list. Returns the number of programs.
int runlist_load(const char *text, char **envp);
int runlist_active(void);
// The first program: its path, and its argc/argv. NULL if the list is empty.
const char *runlist_first(int *argc, char ***argv);
// Every line the guest prints on stdout or stderr.
void runlist_line(const char *line);
// The program exited with code: records it, and starts the next one in place
// (does not return then). Returns when the list is done.
void runlist_exited(int code);
// The host's hook after each program's TEST line and before the next one
// starts (the engine's log, enginelogs.c).
void host_program_ended(const char *name);
// The environment of the program running now (the first one's, for gx_exec).
char **runlist_envp(void);
// The host's protocol driver for programs with a script (protodrive.c):
// start(name, script path) as each such program begins, finish() as it ends
// (nonzero: the script did not reach its end, the program fails).
void runlist_set_driver(void (*start)(const char *name, const char *script), int (*finish)(void));
// Which list to run: the default (a path in the root image), or
// /etc/console-<name>.txt when selector (the text of the card's
// data/nx2-test/list.txt, or NULL) names one. A test run's choice (Phase 7:
// "x86_64"); names are 1-32 of [a-z0-9_-], anything else is refused and
// logged. Returns default_path or out.
const char *runlist_choose(const char *default_path, const char *selector, char *out, size_t len);
#define RUNLIST_SELECTOR "/mnt/data/nx2-test/list.txt"
// Programs that did not pass (after the list is done).
int runlist_failures(void);
