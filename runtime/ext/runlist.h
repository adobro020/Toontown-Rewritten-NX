// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - programs run one after the other in one process
// (runlist.c).
#pragma once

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
// The environment of the program running now (the first one's, for gx_exec).
char **runlist_envp(void);
// The host's protocol driver for programs with a script (protodrive.c):
// start(name, script path) as each such program begins, finish() as it ends
// (nonzero: the script did not reach its end, the program fails).
void runlist_set_driver(void (*start)(const char *name, const char *script), int (*finish)(void));
// Programs that did not pass (after the list is done).
int runlist_failures(void);
