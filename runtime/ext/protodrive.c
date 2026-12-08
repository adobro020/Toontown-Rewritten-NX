// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the scripted protocol driver (protodrive.h).
//
// The same script language as tools/drive.py, so one script runs on the Mac,
// in the bench's driver and here (the console has no driver of its own: its
// test build answers the adapter itself and logs every step):
//
//   # comment
//   expect <type> [<fragment>...]   a message of that type whose line holds
//                                   every fragment (fragments are split on
//                                   spaces outside double quotes)
//   send <json>                     a line to the guest's fd 3
//   answer <json value>             {"type":"answer","id":<last>,"value":...}
//   cancel                          {"type":"answer","id":<last>,"cancel":true}
//   end                             the guest exits next
//
// While an expect waits, status, progress, accounts, settings, ready, result,
// hello, link, queue, plan and stage lines that do not match are passed over (the
// same list as tools/drive.py's PASSIVE; tests/unit/test_drive_lists.py); any other line
// fails the script. After a failure (or "end") fd 3 is closed: the adapter
// sees the host gone and exits instead of waiting for ever.
//
// Answers are never logged (a script answers secret prompts): the log says
// "answer (<n> bytes)", and each answer joins the log's redaction filter.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gx.h"
#include "hostpipes.h"
#include "log.h"
#include "protodrive.h"

#define MAX_STEPS 128
#define MAX_FRAGS 8

enum op { OP_EXPECT, OP_SEND, OP_ANSWER, OP_CANCEL, OP_END };

static struct step {
	enum op op;
	char *arg;               // expect: the type; send/answer: the text
	char *frag[MAX_FRAGS];   // expect: fragments
	int nfrag, line;
} steps[MAX_STEPS];
static int count, at, active, failed, ended;
static long last_id = -1;
static char *text_copy;
static const char *prog_name = "?";
static void (*on_fail)(const char *line);

static const char *const passive[] = { "status", "progress", "accounts", "settings", "ready",
				       "result", "hello", "link", "queue", "plan", "stage", "news" };

static void fail(const char *fmt, const char *a, const char *b)
{
	char line[512];

	if (failed)
		return;
	failed = 1;
	snprintf(line, sizeof(line), "FAIL drive %s: ", prog_name);
	snprintf(line + strlen(line), sizeof(line) - strlen(line), fmt, a, b);
	host_log("%s\n", line);
	if (on_fail)
		on_fail(line);
	hostpipes_close(GX_FD_HOST_IN);
}

// Splits s in place on spaces outside double quotes (with \ escapes).
static int split(char *s, char **out, int max)
{
	int n = 0, quoted = 0;
	char *w = NULL;

	for (char *p = s;; p++) {
		if (!*p || (*p == ' ' && !quoted)) {
			if (w && n < max)
				out[n++] = w;
			w = NULL;
			if (!*p)
				break;
			*p = 0;
			continue;
		}
		if (!w)
			w = p;
		if (*p == '\\' && p[1])
			p++;
		else if (*p == '"')
			quoted = !quoted;
	}
	return n;
}

int protodrive_start(const char *name, const char *script, void (*fail_fn)(const char *line))
{
	char *save = NULL, *line;
	int number = 0;

	free(text_copy);
	memset(steps, 0, sizeof(steps));
	count = at = failed = ended = 0;
	last_id = -1;
	prog_name = name;
	on_fail = fail_fn;
	text_copy = strdup(script);
	if (!text_copy)
		return -1;
	for (line = strtok_r(text_copy, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
		struct step *s = &steps[count];
		char *rest;

		number++;
		if (*line && line[strlen(line) - 1] == '\r')
			line[strlen(line) - 1] = 0;
		while (*line == ' ' || *line == '\t')
			line++;
		if (!*line || *line == '#')
			continue;
		rest = line + strcspn(line, " ");
		if (*rest)
			*rest++ = 0;
		while (*rest == ' ')
			rest++;
		if (count == MAX_STEPS)
			return -1;
		s->line = number;
		if (!strcmp(line, "expect")) {
			char *words[MAX_FRAGS + 1];
			int n = split(rest, words, MAX_FRAGS + 1);

			if (n < 1)
				return -1;
			s->op = OP_EXPECT;
			s->arg = words[0];
			for (int i = 1; i < n; i++)
				s->frag[s->nfrag++] = words[i];
		} else if (!strcmp(line, "send")) {
			s->op = OP_SEND;
			s->arg = rest;
		} else if (!strcmp(line, "answer")) {
			s->op = OP_ANSWER;
			s->arg = rest;
		} else if (!strcmp(line, "cancel")) {
			s->op = OP_CANCEL;
		} else if (!strcmp(line, "end")) {
			s->op = OP_END;
		} else {
			host_log("drive %s: line %d: unknown word %s\n", name, number, line);
			return -1;
		}
		count++;
	}
	active = 1;
	host_log("drive %s: script of %d steps\n", name, count);
	return count;
}

int protodrive_active(void)
{
	return active;
}

static void send_text(const char *text)
{
	size_t n = strlen(text);
	char *buf = malloc(n + 2);

	if (!buf)
		return;
	memcpy(buf, text, n);
	buf[n] = '\n';
	if (hostpipes_send(GX_FD_HOST_IN, buf, n + 1))
		fail("cannot write to the guest's fd 3%s%s", "", "");
	free(buf);
}

// The steps after an expect that matched: sends until the next expect.
static void run_sends(void)
{
	char line[1024];

	while (!failed && at < count && steps[at].op != OP_EXPECT) {
		struct step *s = &steps[at];

		if (s->op == OP_END) {
			host_log("drive %s: step %d end: the guest exits next\n", prog_name, s->line);
			ended = 1;
			at++;
			hostpipes_close(GX_FD_HOST_IN);
			return;
		}
		if ((s->op == OP_ANSWER || s->op == OP_CANCEL) && last_id < 0) {
			fail("nothing asked to answer%s%s", "", "");
			return;
		}
		if (s->op == OP_SEND) {
			host_log("drive %s: step %d send %s\n", prog_name, s->line, s->arg);
			send_text(s->arg);
		} else if (s->op == OP_ANSWER) {
			// The value as a secret: a script answers password prompts.
			if (s->arg[0] == '"') {
				char value[LOG_SECRET_MAX + 1];
				size_t n = strlen(s->arg);

				if (n >= 2 && n - 2 <= LOG_SECRET_MAX) {
					memcpy(value, s->arg + 1, n - 2);
					value[n - 2] = 0;
					if (n - 2 >= 4)
						log_add_secret(value);
				}
			}
			snprintf(line, sizeof(line), "{\"type\":\"answer\",\"id\":%ld,\"value\":%s}", last_id, s->arg);
			host_log("drive %s: step %d answer to %ld (%zu bytes)\n", prog_name, s->line, last_id,
				 strlen(s->arg));
			send_text(line);
		} else {
			snprintf(line, sizeof(line), "{\"type\":\"answer\",\"id\":%ld,\"cancel\":true}", last_id);
			host_log("drive %s: step %d cancel %ld\n", prog_name, s->line, last_id);
			send_text(line);
		}
		at++;
	}
}

static int is_type(const char *line, const char *type)
{
	char want[64];

	snprintf(want, sizeof(want), "\"type\":\"%s\"", type);
	return strstr(line, want) != NULL;
}

void protodrive_line(const char *line)
{
	struct step *s;
	int ok = 1;

	if (!active || failed)
		return;
	if (at == 0 && count && steps[0].op != OP_EXPECT)
		run_sends();
	if (at >= count) {
		return;
	}
	s = &steps[at];
	if (!is_type(line, s->arg))
		ok = 0;
	for (int i = 0; ok && i < s->nfrag; i++)
		ok = strstr(line, s->frag[i]) != NULL;
	if (!ok) {
		for (size_t i = 0; i < sizeof(passive) / sizeof(passive[0]); i++)
			if (is_type(line, passive[i]))
				return;
		fail("line %s: expected %s, got another message", s->arg, "");
		return;
	}
	{
		const char *id = strstr(line, "\"id\":");

		if (id && (is_type(line, "prompt") || is_type(line, "handoff")))
			last_id = strtol(id + 5, NULL, 10);
	}
	host_log("drive %s: step %d expect %s: ok\n", prog_name, s->line, s->arg);
	at++;
	run_sends();
}

int protodrive_finish(void)
{
	int ok;

	if (!active)
		return 0;
	active = 0;
	ok = !failed && (ended || at >= count);
	if (!ok && !failed) {
		char where[16];

		snprintf(where, sizeof(where), "%d", at < count ? steps[at].line : -1);
		fail("the program ended at script line %s, before the end%s", where, "");
	}
	host_log("drive %s: %s (%d of %d steps)\n", prog_name, ok ? "script done" : "script FAILED", at, count);
	return ok ? 0 : -1;
}
