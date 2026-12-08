// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the bench's display, audio and input (Phase 8): the
// machine half of the host's GL, audio and input services (host/bridge/av.h)
// for gx-bench.
//
//   display  Mesa's EGL without a display (EGL_PLATFORM_SURFACELESS_MESA,
//            llvmpipe): the window is a pbuffer of -D WxH (1280x720 by
//            default). Frames are seen through the GL shim's captures.
//   audio    a device clocked by the host's monotonic clock: every 10 ms it
//            takes 480 frames from the mixer, and with -A <file> appends
//            them to the file (int16 stereo, 48 kHz, raw): the "file sink"
//            the audio tests read back.
//   input    -K <script>: events at times, from the guest's first poll (so a
//            program's start-up time does not matter). Lines:
//              <ms> key <keysym name> down|up
//              <ms> pad <A|B|X|Y|L|R|ZL|ZR|Plus|Minus|LStick|RStick|Up|Down|Left|Right> down|up
//              <ms> stick <L|R> <x> <y>        (-1..1, held until changed)
//              <ms> motion <x> <y>             (touch, an absolute pointer)
//              <ms> rel <dx> <dy>              (a mouse's movement)
//              <ms> button <1-7> down|up
//              <ms> text <utf-8 text to the end of the line>
//              <ms> mode <w> <h>
//            The pad goes through the controller profile (-k <profile>, or
//            the built-in one), at 120 Hz, as on the console.
//   -G       the GL call log: every host GL call named in the log (slow).
//   -V port  the live view (bench_view.c): the window in a browser page, and
//            the browser's keyboard and mouse into the input service.
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "av.h"
#include "bench_av.h"
#include "gx.h"
#include "log.h"

static uint32_t disp_w = 1280, disp_h = 720, disp_serial = 1;
static const char *audio_path, *script_path, *profile_path;
static int gl_trace, view_port;

int bench_av_option(int argc, char **argv, int *arg)
{
	const char *o = argv[*arg];

	if (!strcmp(o, "-G")) {
		gl_trace = 1;
		return 1;
	}
	if (*arg + 1 >= argc)
		return 0;
	if (!strcmp(o, "-D")) {
		unsigned w, h;

		if (sscanf(argv[*arg + 1], "%ux%u", &w, &h) != 2 || w < 64 || h < 64 || w > 7680 || h > 4320)
			return 0;
		disp_w = w;
		disp_h = h;
	} else if (!strcmp(o, "-A")) {
		audio_path = argv[*arg + 1];
	} else if (!strcmp(o, "-K")) {
		script_path = argv[*arg + 1];
	} else if (!strcmp(o, "-k")) {
		profile_path = argv[*arg + 1];
	} else if (!strcmp(o, "-V")) {
		view_port = atoi(argv[*arg + 1]);
		if (view_port <= 0 || view_port > 65535)
			return 0;
	} else {
		return 0;
	}
	(*arg)++;
	return 1;
}

static void mode(uint32_t *w, uint32_t *h, uint32_t *hz, uint32_t *docked, uint32_t *serial)
{
	*w = disp_w;
	*h = disp_h;
	*hz = 60;
	*docked = 0;
	*serial = disp_serial;
}

static int want_frame(void)
{
	return view_port && bench_view_want();
}

static const struct gl_platform bench_gl = { 1, NULL, mode, NULL, want_frame, bench_view_frame };

// ---- audio: the clocked file sink ----
static FILE *sink;

static void audio_device(void *arg)
{
	static int16_t frames[480 * 2];
	struct timespec next;

	(void)arg;
	clock_gettime(CLOCK_MONOTONIC, &next);
	for (;;) {
		next.tv_nsec += 10000000;
		if (next.tv_nsec >= 1000000000) {
			next.tv_nsec -= 1000000000;
			next.tv_sec++;
		}
		while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR)
			;
		audio_service_mix(frames, 480);
		if (sink) {
			fwrite(frames, sizeof(frames), 1, sink);
			fflush(sink);
		}
	}
}

// ---- input: the script ----
static const char *const pad_names[NX2_PAD_BUTTONS] = {
	"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "Plus", "Minus", "LStick", "RStick", "Up", "Down", "Left", "Right",
};

static uint64_t now_ns(void)
{
	return host_now_ns();
}

static void sleep_until(uint64_t ns)
{
	uint64_t t;

	while ((t = now_ns()) < ns) {
		uint64_t d = ns - t > 8333333 ? 8333333 : ns - t;
		struct timespec ts = { 0, (long)d };

		nanosleep(&ts, NULL);
	}
}

static void input_script(void *arg)
{
	FILE *f = arg;
	char line[512];
	uint64_t buttons = 0, start, polls = 0, ev = 0, dropped = 0, tick;
	int32_t lx = 0, ly = 0, rx = 0, ry = 0;
	int lineno = 0;

	// From the guest's first look at input.
	while (!polls) {
		struct timespec ts = { 0, 5000000 };

		nanosleep(&ts, NULL);
		input_service_stats(&polls, &ev, &dropped);
	}
	start = tick = now_ns();
	log_printf("input: script starts (the guest polled)\n");
	while (fgets(line, sizeof(line), f)) {
		char what[16] = "", a[64] = "", b[64] = "", c[16] = "";
		unsigned long ms;
		int n;

		lineno++;
		line[strcspn(line, "\r\n")] = 0;
		if (!line[0] || line[0] == '#')
			continue;
		n = sscanf(line, "%lu %15s %63s %63s %15s", &ms, what, a, b, c);
		if (n < 2) {
			log_printf("input: script line %d not understood\n", lineno);
			continue;
		}
		// The pad at 120 Hz until the event's time (held sticks move the
		// pointer meanwhile).
		while (tick + 8333333 < start + ms * 1000000ULL) {
			tick += 8333333;
			sleep_until(tick);
			input_service_pad(buttons, lx, ly, rx, ry, tick);
		}
		sleep_until(start + ms * 1000000ULL);
		if (!strcmp(what, "key") && n >= 4) {
			struct nx2host_input_event e = { NX2_EV_KEY, (uint16_t)!strcmp(b, "down"), input_keysym(a), 0, 0,
							 0 };

			if (!e.code)
				log_printf("input: script line %d: no key %s\n", lineno, a);
			else
				input_service_push(&e);
		} else if (!strcmp(what, "pad") && n >= 4) {
			int i;

			for (i = 0; i < NX2_PAD_BUTTONS && strcmp(pad_names[i], a); i++)
				;
			if (i == NX2_PAD_BUTTONS) {
				log_printf("input: script line %d: no pad button %s\n", lineno, a);
				continue;
			}
			if (!strcmp(b, "down"))
				buttons |= 1ULL << i;
			else
				buttons &= ~(1ULL << i);
			input_service_pad(buttons, lx, ly, rx, ry, now_ns());
		} else if (!strcmp(what, "stick") && n >= 5) {
			int32_t x = (int32_t)(atof(b) * 32767), y = (int32_t)(atof(c) * 32767);

			if (a[0] == 'L') {
				lx = x;
				ly = y;
			} else {
				rx = x;
				ry = y;
			}
			input_service_pad(buttons, lx, ly, rx, ry, now_ns());
		} else if ((!strcmp(what, "motion") || !strcmp(what, "rel")) && n >= 4) {
			struct nx2host_input_event e = { what[0] == 'm' ? NX2_EV_MOTION : NX2_EV_RELATIVE, 0, 0, atoi(a),
							 atoi(b), 0 };

			input_service_push(&e);
		} else if (!strcmp(what, "button") && n >= 4) {
			struct nx2host_input_event e = { NX2_EV_BUTTON, (uint16_t)!strcmp(b, "down"),
							 (uint32_t)atoi(a), 0, 0, 0 };

			input_service_push(&e);
		} else if (!strcmp(what, "text")) {
			const char *t = strstr(line, "text ");

			input_service_text(t ? t + 5 : "");
		} else if (!strcmp(what, "mode") && n >= 4) {
			disp_w = (uint32_t)atoi(a);
			disp_h = (uint32_t)atoi(b);
			disp_serial++;
			input_service_mode(disp_w, disp_h);
		} else {
			log_printf("input: script line %d not understood\n", lineno);
		}
	}
	fclose(f);
	log_printf("input: script done (%d lines)\n", lineno);
	// The pad stays still from here; the keyboard request would open the
	// console's applet: here it is only logged.
	for (;;) {
		struct timespec ts = { 0, 8333333 };

		nanosleep(&ts, NULL);
		if (input_service_wants_keyboard())
			log_printf("input: the software keyboard was asked for (the console opens it here)\n");
	}
}

// ---- the call log ----
extern volatile int gx_hostcall_tracing;

void bench_av_trace(void *fn)
{
	const char *name = gl_name(fn);

	log_printf("gl call %s\n", name ? name : "?");
}

static char *read_file(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	char *buf = NULL;
	long n;

	if (!f)
		return NULL;
	if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) >= 0 && n < (1 << 20) && !fseek(f, 0, SEEK_SET) &&
	    (buf = malloc((size_t)n + 1)) && fread(buf, 1, (size_t)n, f) == (size_t)n) {
		buf[n] = 0;
		*len = (size_t)n;
	} else {
		free(buf);
		buf = NULL;
	}
	fclose(f);
	return buf;
}

int bench_av_start(void)
{
	char *profile = NULL;
	size_t profile_len = 0;
	FILE *script = NULL;

	if (profile_path && !(profile = read_file(profile_path, &profile_len))) {
		log_printf("input: cannot read the profile %s\n", profile_path);
		return -1;
	}
	gl_service_init(&bench_gl);
	audio_service_init();
	input_service_init(profile, profile_len, disp_w, disp_h);
	free(profile);
	if (gl_trace)
		gx_hostcall_tracing = 1;
	if (audio_path && !(sink = fopen(audio_path, "wb"))) {
		log_printf("audio: cannot write %s\n", audio_path);
		return -1;
	}
	if (host_thread_start(audio_device, NULL))
		return -1;
	if (view_port && bench_view_start(view_port))
		return -1;
	if (script_path) {
		if (!(script = fopen(script_path, "r"))) {
			log_printf("input: cannot read the script %s\n", script_path);
			return -1;
		}
		if (host_thread_start(input_script, script))
			return -1;
	}
	return 0;
}

void bench_av_report(void)
{
	struct nx2host_audio_stats a;
	uint64_t polls, events, dropped;

	audio_service_stats(&a);
	input_service_stats(&polls, &events, &dropped);
	log_printf("av: %llu frames shown; audio %llu frames played, %llu underruns (%llu frames of silence); "
		   "input %llu polls, %llu events, %llu dropped\n",
		   (unsigned long long)gl_frames(), (unsigned long long)a.played, (unsigned long long)a.underruns,
		   (unsigned long long)a.silent, (unsigned long long)polls, (unsigned long long)events,
		   (unsigned long long)dropped);
	if (sink)
		fflush(sink);
	if (view_port)
		bench_view_report();
}
