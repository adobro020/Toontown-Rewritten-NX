// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the scripted protocol driver (protodrive.c): the
// host's side of the launcher protocol (docs/protocol.md) following a script,
// for the console's test build and its rehearsal on the bench.
#pragma once

// Starts a script (its text) for the program called name; the guest's lines
// on fd 4 then go to protodrive_line(). fail() hears a failure ("FAIL ..."),
// once. Returns the number of steps, or -1.
int protodrive_start(const char *name, const char *script, void (*fail)(const char *line));
int protodrive_active(void);
// A line the guest wrote to fd 4 (the host pipe's reader thread).
void protodrive_line(const char *line);
// The program ended: 0 if the script reached "end" (or had no steps left
// but expects), -1 otherwise (and fail() is told). Stops the script.
int protodrive_finish(void);
