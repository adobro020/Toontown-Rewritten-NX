// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - descriptors the host gives the guest (hostpipes.c).
#pragma once

#include <stddef.h>
#include <stdint.h>

#define GX_FD_HOST_IN 3    // host -> guest
#define GX_FD_HOST_OUT 4   // guest -> host
// Every descriptor up to this one is the host's to give: a test list closes
// the others between programs.
#define GX_FD_HOST_LAST 4

// Makes fds 0, 3 and 4 pipes to the host; line() gets each line the guest
// writes to fd 4. Returns 0 or a negative error.
int hostpipes_start(void (*line)(const char *text));
// Writes to the guest's fd 0 or 3. Returns 0 or -1.
int hostpipes_send(int guest_fd, const char *text, size_t len);
// Whether fd is one of the host's ends (never closed for the guest).
int hostpipes_owns(int fd);
// The last exit: every line the guest wrote to fd 4 is passed on first.
void hostpipes_finish(void);
// Waits (at most ns) until every line the guest wrote to fd 4 has been
// passed on: before a program's result is judged.
void hostpipes_drain(uint64_t ns);
// End of input on fd 0 or 3.
void hostpipes_close(int guest_fd);
