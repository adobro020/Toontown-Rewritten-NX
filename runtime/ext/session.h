// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the last-session record and the game log switch
// (session.c; Phase 9, ADR 0019).
//
// A fault ends the process without a word (C1), and HOME, sleep and the
// power button can end it too. The record is a small file in data/,
// rewritten at each stage the session reaches, so the next start can say
// how far the previous one got and offer to keep its log as a report:
//
//   start     the host is up (always)
//   login     the login API said yes (the adapter's "stage" message)
//   patch     the game is up to date (the adapter's "handoff" message: the
//             launcher starts the game only after its patcher is done)
//   handoff   the engine replaced the interpreter (the execve after it)
//   window    the engine's window and GL context exist (the GL service)
//   frame     the engine showed its first frame (the first swap)
//   network   the engine opened its first connection (gx's NAT)
//
// and, at the end, "ended" with the exit code. A record without "ended"
// is a session that stopped silently. Every write goes to a new file that
// then replaces the old one: a torn write leaves the previous record.
//
// The game log: after the handoff the guest's stdout and stderr are the
// engine's. They reach the host log only when the player turned "Keep the
// game's log" on (data/ui.json "game_log"; on unless turned off), and then
// through the redaction filter like every line; otherwise they are counted,
// not kept.
#pragma once

#include <stddef.h>
#include <stdint.h>

enum session_stage {
	SESSION_START,
	SESSION_LOGIN,
	SESSION_PATCH,
	SESSION_HANDOFF,
	SESSION_WINDOW,
	SESSION_FRAME,
	SESSION_NETWORK,
	SESSION_STAGES
};

// The record file and how the host writes it (the console's sdmc: stdio,
// the bench's host folder). now_ms: milliseconds since the host started.
// build: the build's commit; log_offset: where this session's lines begin
// in the log file (its size before the first line), for a report. Reads
// the previous record first (session_previous()), then writes "start".
void session_begin(const char *path, const char *build, long long log_offset, uint64_t (*now_ms)(void));
// Where each stage is said in the log ("session: frame at N ms"); optional.
void session_set_logger(void (*say)(const char *fmt, ...));
// The previous session's record as it was found (NUL-terminated JSON), or
// NULL if there was none.
const char *session_previous(void);
// 1 if the previous record has no "ended": it stopped silently.
int session_previous_silent(void);
// The exit code a host records when the system closed the app (the HOME
// menu's close, the power menu) while the game ran.
#define SESSION_EXIT_CLOSED (-1)
// The previous session's exit code, if it ended (else 0).
int session_previous_exit(void);
// What the next start tells the user about the previous session, in words,
// when it did not end cleanly (silent, closed by the system, or an exit code
// other than 0); returns 0 and out is "" when there is nothing to tell.
size_t session_previous_words(char *out, size_t cap);
// Its last stage's name ("frame", ...) and its log offset; "" and -1 if none.
const char *session_previous_stage(void);
long long session_previous_log_offset(void);
long long session_log_offset(void);
const char *session_stage_name(enum session_stage s);

// Stages. Each is recorded once, at its first time; the file is rewritten.
void session_stage(enum session_stage s);
// A protocol line the guest wrote on fd 4 (the "stage" and "handoff"
// messages move the record).
void session_protocol_line(const char *line);
// The host's execve hook (host_on_exec): after a handoff this is the
// engine's start. Returns 1 then, 0 for any other exec.
int session_on_exec(void);
// Whether the engine has been started (the handoff's execve happened).
int session_handed_off(void);
// From the GL service and the NAT; ignored before the handoff.
void session_gl_window(void);
void session_gl_frame(void);
void session_net_connect(void);
// The process is ending with this code (host_exit; before leave()).
void session_end(int code);

// The game log switch, read from data/ui.json by the host when the session
// begins and again at the handoff (the UI may have changed it).
void session_set_game_log(int on);
int session_game_log(void);
// Whether a line of the guest's fd 1 or 2 goes to the host log now: always
// before the handoff, after it only with the game log on. Lines not kept
// are counted (session_game_lines_dropped()).
int session_keep_console_line(void);
unsigned long session_game_lines_dropped(void);
// "game_log" in a ui.json text, 1 when the key is missing (the default is
// on); no JSON library: the host has none on the bench, and the file is the
// UI's, one line.
int session_parse_game_log(const char *ui_json);
// Reads ui.json at this host path and sets the switch from it (off if the
// file is missing). Returns the switch.
int session_load_ui(const char *ui_path);
// The report the next start offers (the UI's "Save a report"): the previous
// record, then the previous session's lines of the log at log_path (from its
// offset to this session's), through the redaction filter again, to
// out_path. 0, or -1 if there is no previous session or a file failed.
int session_save_report(const char *log_path, const char *out_path);
// The record's text for these values (for tests): fills out, returns its
// length.
size_t session_format(char *out, size_t cap, const char *build, long long log_offset, const uint64_t *stage_ms,
		      int ended, int code);
