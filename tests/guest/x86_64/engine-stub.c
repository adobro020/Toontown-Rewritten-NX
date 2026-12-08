// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - an x86-64 program in TTREngine's place (Phase 9):
// what the fake TTR API's fixture serves as TTREngine in the full-path
// tests (tests/bench/engine.sh), so the whole start runs without game files
// (rule 1: CI has none): the launcher's patcher writes it to the install
// folder, the launcher sets its execute bits, the adapter's handoff execs
// Box64 with it, and it does what the engine does with what it is given:
//
//   - reads TTR_GAMESERVER and TTR_PLAYCOOKIE, as the engine does, and says
//     only whether they are there ("Using gameServer from launcher: <addr>"
//     as the engine prints it; the address is no secret);
//   - opens an X window with a GLX context and shows NX2_STUB_FRAMES frames
//     (default 3): the runtime's "window created" and "first frame" stages;
//   - connects to the game server and sends "COOKIE <cookie>\n"; the stub
//     server answers "TOKEN <token>\n", a login token as TTR's server issues
//     one, and the program writes "Successful login: <token>" to stdout and
//     to logs/stub-engine.log in its working folder, as the engine writes
//     its token (docs/recon/engine-91bff107.md §5, STATUS question 9): the
//     test checks neither reaches the card or a log;
//   - writes the cookie and a Python-style traceback to that log file too,
//     as the engine's log can hold both: the host copies the file into its
//     log after the exit (enginelogs_dump, Phase 11), and the test checks
//     the traceback is there and the cookie and token are redacted;
//   - checks its working folder is the install folder and argv[0] is
//     TTREngine there (Box64 puts the program's path in argv[0]);
//   - exits 0 with "PASS" (or NX2_STUB_EXIT's code, for the life-cycle test).
//
// Linked like the engine: libOpenGL + libGLX + libX11.
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <limits.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include "display/x64gl.h"

static int connect_to(const char *hostport)
{
	char host[256];
	const char *colon = strrchr(hostport, ':');
	struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *res = NULL;
	int fd = -1;

	if (!colon || (size_t)(colon - hostport) >= sizeof(host))
		return -1;
	memcpy(host, hostport, (size_t)(colon - hostport));
	host[colon - hostport] = 0;
	if (getaddrinfo(host, colon + 1, &hints, &res) != 0 || !res)
		return -1;
	fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd >= 0 && connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
		close(fd);
		fd = -1;
	}
	freeaddrinfo(res);
	return fd;
}

// One line from the socket, without its newline.
static int read_line(int fd, char *buf, size_t cap)
{
	size_t n = 0;

	while (n + 1 < cap) {
		ssize_t r = read(fd, buf + n, 1);

		if (r <= 0)
			return -1;
		if (buf[n] == '\n')
			break;
		n++;
	}
	buf[n] = 0;
	return (int)n;
}

int main(int argc, char **argv)
{
	const char *server = getenv("TTR_GAMESERVER"), *cookie = getenv("TTR_PLAYCOOKIE");
	const char *frames_env = getenv("NX2_STUB_FRAMES"), *exit_env = getenv("NX2_STUB_EXIT");
	char cwd[PATH_MAX] = "?", line[512], token[512] = "";
	struct x64gl g;
	int frames = frames_env ? atoi(frames_env) : 3, fd;
	FILE *log;

	setvbuf(stdout, NULL, _IOLBF, 0);
	if (!getcwd(cwd, sizeof(cwd)))
		strcpy(cwd, "?");
	// The engine's own first words without a cookie (engine doc §4).
	if (!cookie || !*cookie) {
		printf("Hey there! If you want to play, please log in using the launcher!\n");
		return 1;
	}
	CHECK(server && *server, "TTR_GAMESERVER is not set");
	printf("engine-stub: TTR_GAMESERVER present, TTR_PLAYCOOKIE present, cwd %s, argv[0] %s, argc %d\n", cwd,
	       argc > 0 ? argv[0] : "?", argc);
	{
		size_t n = strlen(cwd);

		CHECK(argc >= 1 && !strncmp(argv[0], cwd, n) && !strcmp(argv[0] + n, "/TTREngine"),
		      "argv[0] %s is not TTREngine in %s", argc > 0 ? argv[0] : "?", cwd);
	}
	printf("Using gameServer from launcher: %s\n", server ? server : "");
	// The engine makes logs/ beside itself and writes its log there.
	mkdir("logs", 0755);
	log = fopen("logs/stub-engine.log", "a");
	CHECK(log != NULL, "logs/stub-engine.log: %s", strerror(errno));

	if (frames > 0 && x64gl_open(&g, "engine-stub", ExposureMask | StructureNotifyMask) == 0) {
		for (int i = 0; i < frames; i++) {
			glClearColor(0.2f, 0.5f * (float)(i + 1) / (float)frames, 0.8f, 1.0f);
			glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
			glXSwapBuffers(g.dpy, g.win);
		}
		printf("engine-stub: %d frames shown\n", frames);
	}

	fd = server ? connect_to(server) : -1;
	CHECK(fd >= 0, "cannot connect to the game server %s", server ? server : "");
	if (fd >= 0) {
		int len = snprintf(line, sizeof(line), "COOKIE %s\n", cookie);

		CHECK(len > 0 && write(fd, line, (size_t)len) == len, "cannot send to the game server");
		if (read_line(fd, line, sizeof(line)) > 6 && !strncmp(line, "TOKEN ", 6))
			snprintf(token, sizeof(token), "%s", line + 6);
		CHECK(token[0], "the game server sent no token");
		close(fd);
	}
	if (token[0]) {
		printf("Successful login: %s\n", token);
		if (log)
			fprintf(log, "Successful login: %s\n", token);
	}
	if (log) {
		// The value alone, with no key the filter knows: only the host's
		// table of registered secrets can catch it.
		fprintf(log, "engine-stub: connected with the play cookie %s\n", cookie);
		fprintf(log, "Traceback (most recent call last):\n");
		fprintf(log, "  File \"engine-stub.py\", line 1, in <module>\n");
		fprintf(log, "RuntimeError: engine-stub: a test exception for the log copy\n");
	}
	if (log)
		fclose(log);
	if (exit_env)
		return atoi(exit_env);
	return x64_done();
}
