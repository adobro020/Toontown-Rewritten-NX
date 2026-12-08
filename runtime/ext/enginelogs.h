// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the engine's logs/ folder in memory (enginelogs.c;
// Phase 9, ADR 0018).
#pragma once

// The size of the folder's file system: the engine's log over a long
// session, with room to spare; it comes out of the kernel's memory.
#define ENGINELOGS_SIZE "16m"

// Mounts a tmpfs on <game>/logs (a guest path), making the folder first.
// Returns 0, 1 if <game> is not there (no game folder in this run), or a
// negative error.
int enginelogs_mount(const char *game);

// How much of each log file enginelogs_dump() writes: its first HEAD bytes
// and its last TAIL bytes (the start-up, and what came before the end).
#define ENGINELOGS_DUMP_HEAD (256u << 10)
#define ENGINELOGS_DUMP_TAIL (768u << 10)

// After the engine has exited: every file in <game>/logs written to out (the
// host log, a sink of the redaction filter: rule 4), one "[game log <file>]"
// line per line of the file. The engine's Python tracebacks are only there
// (Phase 11: the first console run's "Handling Python exception" said
// nothing more on stdout). Returns the number of files.
int enginelogs_dump(const char *game, void (*out)(const char *fmt, ...));
