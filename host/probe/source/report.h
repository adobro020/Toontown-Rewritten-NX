// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) probe - results, the report files, and the one
// directory on the SD card this program may touch (CLAUDE.md rule 6).
#pragma once

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PROBE_ROOT "sdmc:/switch/Toontown-Rewritten-NX2"
// The commit the probe was built from (host/probe/Makefile; no build date,
// so the same commit gives the same bytes).
#ifndef PROBE_COMMIT
#define PROBE_COMMIT "unknown"
#endif

// Builds PROBE_ROOT "/" rel into out. rel must be relative, without "..",
// ":" or backslashes; anything else ends the program before it can reach a
// file (rule 6: no path outside our directory is ever formed). Returns out.
const char *probe_path(char *out, size_t cap, const char *rel);
// Creates PROBE_ROOT and its logs/, cache/, data/ directories.
int probe_dirs(void);

// ---- a JSON value under construction (heap-backed) ----
typedef struct {
    char *p;
    size_t len, cap;
    bool need_comma;
} jbuf;

void jb_init(jbuf *b);
void jb_free(jbuf *b);
void jb_raw(jbuf *b, const char *s);
void jb_obj(jbuf *b);              // {
void jb_end(jbuf *b);              // }
void jb_arr(jbuf *b);              // [
void jb_arr_end(jbuf *b);          // ]
void jb_key(jbuf *b, const char *k);
void jb_str(jbuf *b, const char *s);
void jb_strf(jbuf *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void jb_int(jbuf *b, long long v);
void jb_uint(jbuf *b, unsigned long long v);
void jb_hex(jbuf *b, unsigned long long v);   // as a "0x..." string
void jb_num(jbuf *b, double v);
void jb_bool(jbuf *b, bool v);
// key: value shorthands
void jk_str(jbuf *b, const char *k, const char *s);
void jk_int(jbuf *b, const char *k, long long v);
void jk_uint(jbuf *b, const char *k, unsigned long long v);
void jk_hex(jbuf *b, const char *k, unsigned long long v);
void jk_num(jbuf *b, const char *k, double v);
void jk_bool(jbuf *b, const char *k, bool v);
void jk_rc(jbuf *b, const char *k, uint32_t rc);   // result code as "0x..."

// ---- results ----
typedef enum {
    V_PASS,       // matches what the architecture expects
    V_FAIL,       // contradicts it
    V_MEASURED,   // a number with no expectation of its own
    V_NOT_RUN,    // with a reason, always
} verdict;

// Starts the session: reads and bumps logs/probe-session.txt, opens
// logs/probe-results.jsonl (append). mode is "handheld" or "docked".
void results_open(const char *mode, const char *variant);
int results_session(void);
const char *results_mode(void);
// Records one probe's outcome. value is a JSON object (may be NULL), taken
// over and freed. expected: what the architecture document says, or NULL.
// Each line is flushed and synced at once: the next probe may end the
// process (C1).
void result(const char *probe, verdict v, jbuf *value, double duration_ms, const char *expected,
            const char *reason_fmt, ...) __attribute__((format(printf, 6, 7)));
// Writes logs/probe-report.json with this session's results.
void results_write_report(void);
int results_count(int *pass, int *fail, int *measured, int *not_run);

// ---- the marker of a destructive probe (C1) ----
// Written and synced just before the risky step; removed if the step
// returns. If it is still there at the next start, the process ended
// during the step.
// ended: the verdict if the process does not come back from the step.
void marker_set(const char *probe, verdict ended, const char *expected);
void marker_clear(void);
// At start: if a marker is left, records the outcome of that probe (with
// the last line of the log) and removes it. Returns whether one was found.
bool marker_conclude(void);

// Time, for durations and the log prefix.
uint64_t now_ns(void);
double ms_since(uint64_t start_ns);
