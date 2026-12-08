// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the last-session record and the game log switch
// (session.h; Phase 9, ADR 0019).
//
// Called from any thread (the pipe reader, guest threads in the GL service,
// the NAT's thread): one spin lock around the state. Writes are a handful
// per session.
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "log.h"
#include "session.h"

#define NOT_REACHED UINT64_MAX

static const char *const names[SESSION_STAGES] = { "start", "login", "patch", "handoff", "window", "frame",
						   "network" };

static atomic_flag lock = ATOMIC_FLAG_INIT;
static char path[256], build[64], previous[1024];
static int have_previous, previous_silent;
static char previous_stage[16], previous_build[64];
static int previous_exit;
static long long previous_offset = -1, log_offset = -1;
static uint64_t stage_ms[SESSION_STAGES];
static uint64_t (*clock_ms)(void);
static int handoff_seen, handed_off, game_log, began;
static unsigned long dropped;
static void (*say)(const char *fmt, ...);

void session_set_logger(void (*fn)(const char *fmt, ...))
{
	say = fn;
}

static void lock_take(void)
{
	while (atomic_flag_test_and_set_explicit(&lock, memory_order_acquire))
		;
}

static void lock_give(void)
{
	atomic_flag_clear_explicit(&lock, memory_order_release);
}

const char *session_stage_name(enum session_stage s)
{
	return s < SESSION_STAGES ? names[s] : "?";
}

size_t session_format(char *out, size_t cap, const char *b, long long offset, const uint64_t *ms, int ended,
		      int code)
{
	size_t n = 0;
	int w;

#define PUT(...)                                                        \
	do {                                                            \
		w = snprintf(out + n, n < cap ? cap - n : 0, __VA_ARGS__); \
		if (w > 0)                                              \
			n += (size_t)w;                                 \
	} while (0)
	PUT("{\"version\":1,\"build\":\"%s\",\"log_offset\":%lld,\"stages\":{", b, offset);
	for (int i = 0, first = 1; i < SESSION_STAGES; i++) {
		if (ms[i] == NOT_REACHED)
			continue;
		PUT("%s\"%s\":%" PRIu64, first ? "" : ",", names[i], ms[i]);
		first = 0;
	}
	if (ended)
		PUT("},\"ended\":true,\"exit\":%d}\n", code);
	else
		PUT("},\"ended\":false}\n");
#undef PUT
	if (n >= cap && cap)
		out[cap - 1] = 0;
	return n < cap ? n : (cap ? cap - 1 : 0);
}

// Locked. A new file, then it replaces the record: a write cut short by a
// fault leaves the previous record whole.
static void write_record(int ended, int code)
{
	char text[512], tmp[sizeof(path) + 8];
	size_t n;
	FILE *f;

	if (!path[0])
		return;
	n = session_format(text, sizeof(text), build, log_offset, stage_ms, ended, code);
	snprintf(tmp, sizeof(tmp), "%s.new", path);
	f = fopen(tmp, "wb");
	if (!f)
		return;
	if (fwrite(text, 1, n, f) != n) {
		fclose(f);
		remove(tmp);
		return;
	}
	fclose(f);
	remove(path);
	rename(tmp, path);
}

// A number after "key": in a record's text, or -1.
static long long number_after(const char *text, const char *key)
{
	char pat[32];
	const char *p;

	snprintf(pat, sizeof(pat), "\"%s\":", key);
	p = strstr(text, pat);
	if (!p)
		return -1;
	p += strlen(pat);
	if (*p < '0' || *p > '9')
		return -1;
	return strtoll(p, NULL, 10);
}

static void read_previous(void)
{
	FILE *f = fopen(path, "rb");
	size_t n;
	long long best = -1;
	const char *stages;

	have_previous = 0;
	previous_silent = 0;
	previous_stage[0] = 0;
	previous_build[0] = 0;
	previous_exit = 0;
	previous_offset = -1;
	if (!f)
		return;
	n = fread(previous, 1, sizeof(previous) - 1, f);
	fclose(f);
	previous[n] = 0;
	if (!n || !strstr(previous, "\"version\":1"))
		return;
	have_previous = 1;
	previous_silent = !strstr(previous, "\"ended\":true");
	previous_offset = number_after(previous, "log_offset");
	{
		const char *e = strstr(previous, "\"exit\":"), *b = strstr(previous, "\"build\":\"");

		if (e)
			previous_exit = (int)strtol(e + 7, NULL, 10);
		if (b) {
			size_t n = strcspn(b + 9, "\"");

			snprintf(previous_build, sizeof(previous_build), "%.*s", (int)(n < 40 ? n : 40), b + 9);
		}
	}
	stages = strstr(previous, "\"stages\":{");
	for (int i = 0; stages && i < SESSION_STAGES; i++) {
		long long ms = number_after(stages, names[i]);

		// The stage reached last; on a tie the later one in the list.
		if (ms >= 0 && ms >= best) {
			best = ms;
			snprintf(previous_stage, sizeof(previous_stage), "%s", names[i]);
		}
	}
}

void session_begin(const char *record_path, const char *build_id, long long offset, uint64_t (*now_ms)(void))
{
	lock_take();
	snprintf(path, sizeof(path), "%s", record_path ? record_path : "");
	snprintf(build, sizeof(build), "%.40s", build_id ? build_id : "?");
	for (char *p = build; *p; p++)
		if (*p == '"' || *p == '\\' || (unsigned char)*p < 0x20)
			*p = '?';
	clock_ms = now_ms;
	log_offset = offset;
	read_previous();
	for (int i = 0; i < SESSION_STAGES; i++)
		stage_ms[i] = NOT_REACHED;
	stage_ms[SESSION_START] = clock_ms ? clock_ms() : 0;
	handoff_seen = handed_off = 0;
	dropped = 0;
	began = 1;
	write_record(0, 0);
	lock_give();
}

const char *session_previous(void)
{
	return have_previous ? previous : NULL;
}

int session_previous_silent(void)
{
	return have_previous && previous_silent;
}

const char *session_previous_stage(void)
{
	return previous_stage;
}

int session_previous_exit(void)
{
	return have_previous && !previous_silent ? previous_exit : 0;
}

// The furthest stage, as the user reads it.
static const char *stage_words(const char *stage)
{
	static const char *const words[SESSION_STAGES] = {
		"the app started",
		"logging in",
		"the game was up to date",
		"the game started",
		"the game opened its window",
		"the game showed its first frame",
		"the game reached the network",
	};

	for (int i = 0; i < SESSION_STAGES; i++)
		if (!strcmp(stage, names[i]))
			return words[i];
	return "the app started";
}

size_t session_previous_words(char *out, size_t cap)
{
	const char *after;
	int w;

	if (!cap)
		return 0;
	out[0] = 0;
	if (!have_previous || (!previous_silent && previous_exit == 0))
		return 0;
	after = stage_words(previous_stage);
	if (previous_silent)
		w = snprintf(out, cap,
			     "The last session stopped without a word after %s (build %s). The console may have "
			     "run out of memory, or the program met something it could not handle.",
			     after, previous_build);
	else if (previous_exit == SESSION_EXIT_CLOSED)
		w = snprintf(out, cap, "The last session was closed by the system (the HOME menu or the power "
				       "button) after %s (build %s).", after, previous_build);
	else
		w = snprintf(out, cap, "The last session ended with code %d after %s (build %s).", previous_exit,
			     after, previous_build);
	return w < 0 ? 0 : (size_t)w < cap ? (size_t)w : cap - 1;
}

long long session_previous_log_offset(void)
{
	return previous_offset;
}

long long session_log_offset(void)
{
	return log_offset;
}

void session_stage(enum session_stage s)
{
	uint64_t ms = 0;
	int now = 0;

	if (s >= SESSION_STAGES)
		return;
	lock_take();
	if (began && stage_ms[s] == NOT_REACHED) {
		ms = stage_ms[s] = clock_ms ? clock_ms() : 0;
		write_record(0, 0);
		now = 1;
	}
	lock_give();
	if (now && say)
		say("session: %s at %" PRIu64 " ms\n", names[s], ms);
}

void session_protocol_line(const char *line)
{
	if (!line || !strstr(line, "\"type\":"))
		return;
	if (strstr(line, "\"type\":\"stage\"") && strstr(line, "\"stage\":\"login\"")) {
		session_stage(SESSION_LOGIN);
	} else if (strstr(line, "\"type\":\"handoff\"")) {
		lock_take();
		handoff_seen = 1;
		lock_give();
		session_stage(SESSION_PATCH);
	}
}

int session_on_exec(void)
{
	int now;

	lock_take();
	now = handoff_seen && !handed_off;
	if (now)
		handed_off = 1;
	lock_give();
	if (now)
		session_stage(SESSION_HANDOFF);
	return now;
}

static void after_handoff(enum session_stage s)
{
	int ok;

	lock_take();
	ok = handed_off && stage_ms[s] == NOT_REACHED;
	lock_give();
	if (ok)
		session_stage(s);
}

void session_gl_window(void)
{
	after_handoff(SESSION_WINDOW);
}

void session_gl_frame(void)
{
	after_handoff(SESSION_FRAME);
}

void session_net_connect(void)
{
	after_handoff(SESSION_NETWORK);
}

// gx's NAT (patch 0017) calls this for every connection or datagram the
// guest starts, with its lock held: nothing here takes the NAT's lock.
void host_net_out(int proto, uint32_t remote, uint16_t port);
void host_net_out(int proto, uint32_t remote, uint16_t port)
{
	(void)proto;
	(void)remote;
	(void)port;
	session_net_connect();
}

void session_end(int code)
{
	lock_take();
	if (began)
		write_record(1, code);
	began = 0;
	lock_give();
}

void session_set_game_log(int on)
{
	lock_take();
	game_log = !!on;
	lock_give();
}

int session_handed_off(void)
{
	int h;

	lock_take();
	h = handed_off;
	lock_give();
	return h;
}

int session_game_log(void)
{
	return game_log;
}

int session_keep_console_line(void)
{
	int keep;

	lock_take();
	keep = !handed_off || game_log;
	if (!keep)
		dropped++;
	lock_give();
	return keep;
}

unsigned long session_game_lines_dropped(void)
{
	return dropped;
}

int session_load_ui(const char *ui_path)
{
	char text[512];
	size_t n = 0;
	FILE *f = ui_path ? fopen(ui_path, "rb") : NULL;

	if (f) {
		n = fread(text, 1, sizeof(text) - 1, f);
		fclose(f);
	}
	text[n] = 0;
	session_set_game_log(session_parse_game_log(text));
	return game_log;
}

struct report_out {
	FILE *f;
	int failed;
};

static void report_write(void *ctx, const char *data, size_t len)
{
	struct report_out *o = ctx;

	if (fwrite(data, 1, len, o->f) != len)
		o->failed = 1;
}

int session_save_report(const char *log_path, const char *out_path)
{
	static const char head[] = "Toontown-Rewritten-NX (unofficial) - report on the previous session\nrecord: ",
			  mid[] = "--- its log ---\n";
	long long from, to = log_offset;
	struct report_out o = { 0 };
	log_redactor r;
	char buf[4096];
	FILE *in;
	long long at;

	if (!have_previous || (from = previous_offset) < 0 || to < from)
		return -1;
	in = fopen(log_path, "rb");
	if (!in)
		return -1;
	o.f = fopen(out_path, "wb");
	if (!o.f) {
		fclose(in);
		return -1;
	}
	// Everything goes through the redaction filter once more: the log was
	// filtered when it was written, and the report is for other eyes (rule
	// 4; a key the filter learnt later is caught here too).
	log_redactor_init(&r, report_write, &o);
	log_redactor_feed(&r, head, sizeof(head) - 1);
	log_redactor_feed(&r, previous, strlen(previous));
	log_redactor_feed(&r, mid, sizeof(mid) - 1);
	if (fseek(in, (long)from, SEEK_SET) == 0) {
		for (at = from; at < to;) {
			size_t want = (size_t)(to - at < (long long)sizeof(buf) ? to - at : (long long)sizeof(buf));
			size_t got = fread(buf, 1, want, in);

			if (!got)
				break;
			log_redactor_feed(&r, buf, got);
			at += (long long)got;
		}
	}
	log_redactor_finish(&r);
	fclose(in);
	if (fclose(o.f) || o.failed) {
		remove(out_path);
		return -1;
	}
	return 0;
}

int session_parse_game_log(const char *text)
{
	const char *p = text ? strstr(text, "\"game_log\"") : NULL;

	// On unless the player turned it off: the owner's decision of
	// 2026-12-02 (ADR 0019). The lines still pass the redaction filter.
	if (!p)
		return 1;
	p += strlen("\"game_log\"");
	while (*p == ' ' || *p == '\t' || *p == ':')
		p++;
	return !strncmp(p, "true", 4);
}
