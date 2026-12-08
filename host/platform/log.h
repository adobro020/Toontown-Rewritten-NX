// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the host log.
//
// One log, several sinks (a file under sdmc:/switch/Toontown-Rewritten-NX/logs/, an
// optional TCP connection to the Mac, and a memory sink for tests). Every
// byte reaches every sink only through the redaction filter (CLAUDE.md rule
// 4): passwords, tokens and the play cookie never leave this file in clear.
//
// Lines are assembled before they are filtered, so a secret written in two
// pieces ("password=hun", "ter2\n") is still caught. A line longer than the
// line buffer is passed on in pieces; the filter keeps enough of the tail of
// each piece back to catch a secret that straddles two pieces (log.c).
//
// Because a fault ends the process without a word (C1), the file sink is
// flushed after every line and synced to the card after every stage marker:
// the last line on the card names the stage that was running.
//
// The same source builds for the console (libounce) and for macOS/Linux,
// where the unit tests run (tests/unit/c/test_log.c).
#pragma once

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// A line longer than this is passed on in pieces (see above).
#define LOG_LINE_MAX 1024
// Longest value that log_add_secret() accepts, and longest key name the
// filter knows. Both bound how much of a piece is held back.
#define LOG_SECRET_MAX 512
#define LOG_SECRETS 64
// What replaces a secret.
#define LOG_REDACTED "[REDACTED]"

typedef enum {
    LOG_SINK_FILE = 1,
    LOG_SINK_TCP = 2,
    LOG_SINK_MEMORY = 4,
} log_sink_kind;

// Time since start, in nanoseconds, for the line prefix. NULL: no prefix.
typedef uint64_t (*log_clock_fn)(void);

// Starts the log. No sink is open yet; text written before a sink opens is
// filtered and dropped. clock may be NULL.
void log_init(log_clock_fn clock);
// Closes every sink and forgets every registered secret (wiping it).
void log_shutdown(void);

// Opens (appends to) the file sink. Returns 0 or -1. The directory must
// exist. Only paths the caller built from its own root reach here.
int log_open_file(const char *path);
// Connects the TCP sink to an IPv4 address (dotted quad) and port. Returns 0
// or -1. A send that fails closes the sink; logging goes on without it. On
// the console the socket service must be initialised first.
int log_open_tcp(const char *ipv4, uint16_t port);
// Memory sink for tests: every filtered byte is appended to buf (always
// NUL-terminated, truncated at cap - 1).
void log_open_memory(char *buf, size_t cap);
void log_close(log_sink_kind kinds);

// Registers a value that must never appear in any sink, wherever it shows
// up in the text (for example a password the user typed). Returns 0, or -1
// if it is empty, too long, or the table is full. Every registered value is
// wiped from memory by log_forget_secrets() and log_shutdown().
int log_add_secret(const char *value);
void log_forget_secrets(void);

// Raw writes: text is assembled into lines, filtered, then sent to every
// open sink. Nothing is printed until the line ends (or the line buffer is
// full), so prefer whole lines.
void log_write(const char *data, size_t len);
void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void log_vprintf(const char *fmt, va_list ap);
// Syncs the file sink to the storage device. An unfinished line stays in
// the filter until its newline comes (passing half a line on could split a
// secret into two halves that neither match).
void log_flush(void);

// The tap (ADR 0031): the loading screen's view of the log, the last
// LOG_TAP_LINES whole lines after the filter (redacted as in every sink),
// each cut at LOG_TAP_WIDTH - 1 bytes. Lines are numbered from 1.
// log_tap_read() copies the line numbered *seq into out and moves *seq on;
// *seq 0 means "from now on": it is set past the last line and nothing is
// copied. A line the ring no longer holds is skipped to the oldest it does.
// Returns 1, or 0 when there is no new line. Any thread.
#define LOG_TAP_LINES 64
#define LOG_TAP_WIDTH 160
int log_tap_read(uint64_t *seq, char *out, size_t cap);

// Breadcrumbs around a risky step (C1). stage_begin writes and syncs
// "STAGE <name> begin" before the step; stage_end writes and syncs
// "STAGE <name> end rc=<rc>". A crash during the step leaves the begin
// marker as the last line.
void stage_begin(const char *name);
void stage_end(const char *name, long rc);

// ---- The filter on its own, for tests and for other sinks --------------
//
// A streaming redactor: feed it bytes in any pieces, it calls out() with the
// filtered text. One per sink chain; not thread-safe on its own.
typedef void (*log_out_fn)(void *ctx, const char *data, size_t len);

typedef struct {
    char buf[LOG_LINE_MAX];
    size_t len;
    // Inside a key's value that ran past the end of a piece: drop bytes up
    // to the value's end. quote is the closing quote, 0 for an unquoted
    // value, '\n' for a value that runs to the end of the line.
    bool in_value;
    bool escaped;   // the last byte dropped was a backslash in a quoted value
    char quote;
    char prev;      // last byte before buf[0], for word boundaries (0: none)
    log_out_fn out;
    void *ctx;
} log_redactor;

void log_redactor_init(log_redactor *r, log_out_fn out, void *ctx);
void log_redactor_feed(log_redactor *r, const char *data, size_t len);
// Ends the current line as if a newline had come (without adding one).
void log_redactor_finish(log_redactor *r);

#ifdef __cplusplus
}
#endif
