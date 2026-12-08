// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the last-session record and the game log switch
// (runtime/ext/session.c; Phase 9, ADR 0019): which stages it records and
// when, what the next start reads from it (a clean end, a silent one, a torn
// file), which of the guest's lines reach the log, and the report, which
// holds the previous session's lines only and passes them through the
// redaction filter again.
#define _DARWIN_C_SOURCE
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "session.h"

void host_net_out(int proto, uint32_t remote, uint16_t port);

static int failures;
static uint64_t now = 1000;
static char dir[256], rec[300], logf[300], report[300];

static uint64_t clock_ms(void)
{
	return now;
}

#define CHECK(cond, ...)                                     \
	do {                                                 \
		if (!(cond)) {                               \
			printf("FAIL line %d: ", __LINE__);  \
			printf(__VA_ARGS__);                 \
			printf("\n");                        \
			failures++;                          \
		}                                            \
	} while (0)

static char *slurp(const char *path)
{
	static char buf[16384];
	FILE *f = fopen(path, "rb");
	size_t n = 0;

	buf[0] = 0;
	if (!f)
		return NULL;
	n = fread(buf, 1, sizeof(buf) - 1, f);
	fclose(f);
	buf[n] = 0;
	return buf;
}

static void put(const char *path, const char *text, const char *mode)
{
	FILE *f = fopen(path, mode);

	if (!f)
		return;
	fputs(text, f);
	fclose(f);
}

static long file_size(const char *path)
{
	FILE *f = fopen(path, "rb");
	long n;

	if (!f)
		return 0;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fclose(f);
	return n;
}

// A whole session that reaches the playground and quits from the game.
static void full_session(void)
{
	session_begin(rec, "abc1234", file_size(logf), clock_ms);
	session_set_game_log(0);
	CHECK(session_keep_console_line(), "a line before the handoff is kept");
	// Before the handoff the GL service and the network belong to the
	// launcher (none of the engine's stages yet).
	session_gl_window();
	session_gl_frame();
	host_net_out(6, 0x0100007f, 443);
	now = 2000;
	session_protocol_line("{\"type\":\"stage\",\"stage\":\"login\"}");
	now = 3000;
	session_protocol_line("{\"type\":\"progress\",\"file\":\"x\"}");
	CHECK(session_on_exec() == 0, "an exec before the handoff is not the engine's");
	session_protocol_line("{\"type\":\"handoff\",\"engine\":\"/mnt/game/TTREngine\"}");
	now = 4000;
	CHECK(session_on_exec() == 1, "the exec after the handoff is the engine's");
	CHECK(session_on_exec() == 0, "only once");
	CHECK(!session_keep_console_line(), "game log off: the engine's line is not kept");
	CHECK(!session_keep_console_line(), "nor the next");
	CHECK(session_game_lines_dropped() == 2, "two lines counted, got %lu", session_game_lines_dropped());
	session_set_game_log(1);
	CHECK(session_keep_console_line(), "game log on: kept");
	now = 5000;
	session_gl_window();
	now = 6000;
	session_gl_frame();
	session_gl_frame();
	now = 7000;
	host_net_out(17, 0x08080808, 53);
	now = 8000;
	host_net_out(6, 0x0100007f, 7198);
}

int main(void)
{
	char *text;
	char tmpl[] = "/tmp/test_session.XXXXXX";

	if (!mkdtemp(tmpl)) {
		printf("FAIL no temporary folder\n");
		return 1;
	}
	snprintf(dir, sizeof(dir), "%s", tmpl);
	snprintf(rec, sizeof(rec), "%s/last-session.json", dir);
	snprintf(logf, sizeof(logf), "%s/runtime.log", dir);
	snprintf(report, sizeof(report), "%s/report.txt", dir);

	// The first start: nothing before it.
	put(logf, "an older session's line, password=old-secret\n", "wb");
	full_session();
	CHECK(session_previous() == NULL, "no previous record on the first start");
	CHECK(!session_previous_silent(), "no previous: not silent");
	CHECK(session_save_report(logf, report) < 0, "no report without a previous session");
	text = slurp(rec);
	CHECK(text && strstr(text, "\"build\":\"abc1234\""), "the build: %s", text ? text : "(none)");
	CHECK(text && strstr(text, "\"stages\":{\"start\":1000,\"login\":2000,\"patch\":3000,\"handoff\":4000,"
				   "\"window\":5000,\"frame\":6000,\"network\":7000}"),
	      "the stages: %s", text ? text : "(none)");
	CHECK(text && strstr(text, "\"ended\":false"), "not ended yet: %s", text ? text : "(none)");
	// This session's lines in the log, one with the engine's login token.
	put(logf, "[1] Successful login: tok-123456\n[1] the engine says hello\n", "ab");
	session_end(0);
	text = slurp(rec);
	CHECK(text && strstr(text, "\"ended\":true,\"exit\":0}"), "ended: %s", text ? text : "(none)");
	CHECK(access(rec, F_OK) == 0 && access(dir, F_OK) == 0, "the record is there");
	{
		char tmp[320];

		snprintf(tmp, sizeof(tmp), "%s.new", rec);
		CHECK(access(tmp, F_OK) != 0, "no .new left behind");
	}

	// The next start reads it: a clean end at the last stage.
	now = 100;
	session_begin(rec, "abc1234", file_size(logf), clock_ms);
	CHECK(session_previous() != NULL, "a previous record");
	CHECK(!session_previous_silent(), "it ended cleanly");
	CHECK(!strcmp(session_previous_stage(), "network"), "its last stage: %s", session_previous_stage());
	CHECK(session_previous_log_offset() == 45, "its log offset: %lld", session_previous_log_offset());
	{
		char words[512];

		CHECK(session_previous_words(words, sizeof(words)) == 0 && !words[0], "a clean end: nothing to tell");
	}
	// The report: the previous session's lines only, filtered again.
	put(logf, "[1] this session's line\n", "ab");
	CHECK(session_save_report(logf, report) == 0, "a report");
	text = slurp(report);
	CHECK(text && strstr(text, "report on the previous session"), "its head: %s", text ? text : "(none)");
	CHECK(text && strstr(text, "\"ended\":true"), "the record in it: %s", text ? text : "(none)");
	CHECK(text && strstr(text, "Successful login: [REDACTED]"), "the token filtered: %s",
	      text ? text : "(none)");
	CHECK(text && !strstr(text, "tok-123456"), "no token in the report");
	CHECK(text && strstr(text, "the engine says hello"), "its lines: %s", text ? text : "(none)");
	CHECK(text && !strstr(text, "older session") && !strstr(text, "old-secret"), "not an older session's");
	CHECK(text && !strstr(text, "this session's line"), "not this session's");

	// A start that ends silently after the first frame (a fault, C1).
	now = 150;
	session_set_game_log(0);
	session_protocol_line("{\"type\":\"handoff\"}");
	session_on_exec();
	session_gl_window();
	session_gl_frame();
	now = 10;   // the next start: its own clock
	session_begin(rec, "abc1234", file_size(logf), clock_ms);
	CHECK(session_previous_silent(), "it stopped silently: %s", session_previous() ? session_previous() : "");
	CHECK(!strcmp(session_previous_stage(), "frame"), "after the first frame: %s", session_previous_stage());
	{
		char words[512];

		CHECK(session_previous_words(words, sizeof(words)) > 0 &&
			      strstr(words, "stopped without a word after the game showed its first frame (build abc1234)"),
		      "silent, in words: %s", words);
	}
	CHECK(session_keep_console_line(), "a new session starts before its handoff");

	// An exit code other than 0, and a close by the system.
	session_end(3);
	session_begin(rec, "abc1234", 0, clock_ms);
	{
		char words[512];

		CHECK(session_previous_exit() == 3, "exit 3: %d", session_previous_exit());
		session_previous_words(words, sizeof(words));
		CHECK(strstr(words, "ended with code 3 after the app started"), "code 3, in words: %s", words);
	}
	session_end(SESSION_EXIT_CLOSED);
	session_begin(rec, "abc1234", 0, clock_ms);
	{
		char words[512];

		session_previous_words(words, sizeof(words));
		CHECK(strstr(words, "closed by the system"), "closed, in words: %s", words);
		CHECK(session_previous_words(words, 8) == 7 && strlen(words) == 7, "cut to the buffer");
	}
	// A torn or foreign file is no record.
	session_end(3);
	put(rec, "{\"vers", "wb");
	session_begin(rec, "abc1234", 0, clock_ms);
	CHECK(session_previous() == NULL, "a torn file is no record");
	CHECK(!strcmp(session_previous_stage(), ""), "no stage");
	CHECK(session_previous_log_offset() == -1, "no offset");
	session_end(0);

	// The build id cannot break the JSON.
	session_begin(rec, "a\"b\\c\nd", 0, clock_ms);
	text = slurp(rec);
	CHECK(text && strstr(text, "\"build\":\"a?b?c?d\""), "a quoted build id: %s", text ? text : "(none)");
	session_end(0);

	// The switch in ui.json.
	CHECK(session_parse_game_log("{\"notice\":1,\"game_log\":true}") == 1, "true");
	CHECK(session_parse_game_log("{\"notice\":1, \"game_log\" : true }") == 1, "with spaces");
	CHECK(session_parse_game_log("{\"notice\":1,\"game_log\":false}") == 0, "false");
	CHECK(session_parse_game_log("{\"notice\":1}") == 1, "missing: on by default");
	CHECK(session_parse_game_log("") == 1 && session_parse_game_log(NULL) == 1, "no file: on by default");
	{
		char ui[300];

		snprintf(ui, sizeof(ui), "%s/ui.json", dir);
		CHECK(session_load_ui(ui) == 1, "no ui.json: on (the default)");
		put(ui, "{\"notice\":2,\"game_log\":false}\n", "wb");
		CHECK(session_load_ui(ui) == 0 && session_game_log() == 0, "ui.json off");
		put(ui, "{\"notice\":2,\"game_log\":true}\n", "wb");
		CHECK(session_load_ui(ui) == 1 && session_game_log() == 1, "ui.json on");
		remove(ui);
	}

	{
		char cmd[400];

		snprintf(cmd, sizeof(cmd), "rm -rf '%s'", dir);
		if (system(cmd) != 0)
			printf("note: %s left behind\n", dir);
	}
	printf("session: %d failures\n", failures);
	return failures ? 1 : 0;
}
