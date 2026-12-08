// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - unit tests of the host's input and audio services
// (host/bridge/input.c, audio.c; Phase 8): the controller profile, the
// sticks' keys and pointer, text, the queue; the mixer, its clipping and
// what counts as an underrun. Built by tests/unit/test_av_c.py with the
// host compiler and sanitizers; gx and the bridge's registry are stubbed.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "av.h"
#include "bridge.h"
#include "gx.h"

static int failures, checks;
#define CHECK(cond, ...)                                                    \
	do {                                                                \
		checks++;                                                   \
		if (!(cond)) {                                              \
			failures++;                                         \
			printf("FAIL %s:%d: ", __FILE__, __LINE__);         \
			printf(__VA_ARGS__);                                \
			printf("\n");                                       \
		}                                                           \
	} while (0)

// ---- stubs of gx and the registry ----
struct host_lock {
	int held;
};
struct host_lock *host_lock_new(void) { return calloc(1, sizeof(struct host_lock)); }
void host_lock_acquire(struct host_lock *l) { l->held++; }
void host_lock_release(struct host_lock *l) { l->held--; }
static uint64_t now = 1000000000ULL;
uint64_t host_now_ns(void) { return now; }
void log_printf(const char *fmt, ...)
{
	(void)fmt;
}
static bridge_handler handlers[8][64];
int bridge_register(uint32_t ns, uint32_t fn, uint32_t version, bridge_handler h)
{
	(void)version;
	handlers[ns][fn] = h;
	return 0;
}
int bridge_on_exec_register(uint32_t ns, void (*fn)(void)) { (void)ns; (void)fn; return 0; }
int bridge_guest_memory(const void *p, size_t len, int write) { (void)p; (void)len; (void)write; return 1; }

static struct nx2host_input_event evs[NX2HOST_INPUT_MAX];

static long poll_all(void)
{
	return handlers[NX2HOST_INPUT][NX2HOST_INPUT_POLL](NULL, 0, evs, sizeof(evs));
}

static void test_profile_and_pad(void)
{
	static const char custom[] =
		"{\"format\": \"Toontown-Rewritten-NX-controls\", \"version\": 1, \"name\": \"test\","
		" \"buttons\": {\"A\": \"key:space\", \"B\": \"mouse:3\", \"X\": \"keyboard\"},"
		" \"left_stick\": {\"as\": \"keys\", \"up\": \"w\", \"down\": \"s\", \"left\": \"a\", \"right\": \"d\","
		"  \"threshold\": 0.5},"
		" \"right_stick\": {\"as\": \"pointer\", \"speed\": 1000, \"deadzone\": 0.1}}";
	long n;

	CHECK(input_service_init(custom, sizeof(custom) - 1, 1280, 720) == 0, "the custom profile parses");
	poll_all();
	// A: space down, then up.
	input_service_pad(NX2_PAD_A, 0, 0, 0, 0, now);
	input_service_pad(0, 0, 0, 0, 0, now);
	n = poll_all();
	CHECK(n == 2 && evs[0].type == NX2_EV_KEY && evs[0].code == 0x20 && evs[0].flags == 1 && evs[1].flags == 0,
	      "A gives space down/up (n=%ld)", n);
	// B: mouse button 3 at the pointer (the screen's middle at start).
	input_service_pad(NX2_PAD_B, 0, 0, 0, 0, now);
	n = poll_all();
	CHECK(n == 1 && evs[0].type == NX2_EV_BUTTON && evs[0].code == 3 && evs[0].x == 640 && evs[0].y == 360,
	      "B gives button 3 at 640,360 (n=%ld code %u at %d,%d)", n, evs[0].code, evs[0].x, evs[0].y);
	input_service_pad(0, 0, 0, 0, 0, now);
	poll_all();
	// X: the keyboard is asked for, no event.
	input_service_pad(NX2_PAD_X, 0, 0, 0, 0, now);
	CHECK(poll_all() == 0 && input_service_wants_keyboard() == 1 && input_service_wants_keyboard() == 0,
	      "X asks for the keyboard once");
	input_service_pad(0, 0, 0, 0, 0, now);
	// Left stick up: w past the threshold, kept above half of it, let go below.
	input_service_pad(0, 0, 20000, 0, 0, now);
	n = poll_all();
	CHECK(n == 1 && evs[0].code == 'w' && evs[0].flags == 1, "stick up presses w");
	input_service_pad(0, 0, 10000, 0, 0, now);
	CHECK(poll_all() == 0, "between half the threshold and it: still held, no event");
	input_service_pad(0, 0, 5000, 0, 0, now);
	n = poll_all();
	CHECK(n == 1 && evs[0].code == 'w' && evs[0].flags == 0, "below half: w released");
	// Right stick at full tilt to the right for 13 ticks of 8.33 ms (108 ms)
	// at 1000 px/s: about 108 px of motion, in steps.
	{
		int32_t x0 = 640, x1 = 640;

		for (int i = 0; i <= 12; i++) {
			now += 8333333;
			input_service_pad(0, 0, 0, 32767, 0, now);
		}
		n = poll_all();
		CHECK(n > 0 && evs[n - 1].type == NX2_EV_MOTION, "the right stick moves the pointer");
		if (n > 0)
			x1 = evs[n - 1].x;
		CHECK(x1 - x0 >= 104 && x1 - x0 <= 112, "about 108 px in 108 ms: %d", x1 - x0);
		// In the dead zone: nothing.
		now += 8333333;
		input_service_pad(0, 0, 0, 2000, 0, now);
		now += 8333333;
		input_service_pad(0, 0, 0, 2000, 0, now);
		CHECK(poll_all() == 0, "the dead zone moves nothing");
	}
}

static void test_pointer_text_queue(void)
{
	struct nx2host_input_event e = { NX2_EV_MOTION, 0, 0, 5000, -20, 0 };
	uint64_t polls, events, dropped0, dropped;
	long n;

	input_service_push(&e);
	n = poll_all();
	CHECK(n == 1 && evs[0].x == 1279 && evs[0].y == 0, "motion is clamped to the screen: %d,%d", evs[0].x, evs[0].y);
	e.type = NX2_EV_RELATIVE;
	e.x = -79;
	e.y = 10;
	input_service_push(&e);
	n = poll_all();
	CHECK(n == 1 && evs[0].type == NX2_EV_MOTION && evs[0].x == 1200 && evs[0].y == 10,
	      "a relative move in absolute mode is motion: %d,%d", evs[0].x, evs[0].y);
	input_service_text("h\xc3\xa9!\xe2\x82\xac");
	n = poll_all();
	CHECK(n == 8 && evs[0].code == 'h' && evs[2].code == 0xe9 && evs[4].code == '!' &&
		      evs[6].code == (0x1000000 | 0x20ac) && evs[0].flags == 1 && evs[1].flags == 0,
	      "text: h, e-acute, !, euro as press/release pairs (n=%ld)", n);
	// Two sources holding button 1 (a Joy-Con's shoulder as mouse and as
	// ZR): one press, one release.
	{
		struct nx2host_input_event b = { NX2_EV_BUTTON, 1, 1, 0, 0, 0 };

		input_service_push(&b);
		input_service_push(&b);
		b.flags = 0;
		input_service_push(&b);
		n = poll_all();
		CHECK(n == 1 && evs[0].flags == 1, "two presses of one button: one event (n=%ld)", n);
		input_service_push(&b);
		n = poll_all();
		CHECK(n == 1 && evs[0].flags == 0, "the last release passes (n=%ld)", n);
		input_service_push(&b);
		CHECK(poll_all() == 0, "a release of a button not held: nothing");
	}
	input_service_mode(1920, 1080);
	n = poll_all();
	CHECK(n == 1 && evs[0].type == NX2_EV_MODE && evs[0].x == 1920, "a mode change");
	input_service_stats(&polls, &events, &dropped0);
	for (int i = 0; i < 1100; i++)
		input_service_push(&e);
	input_service_stats(&polls, &events, &dropped);
	CHECK(dropped - dropped0 == 76, "a full queue drops the newest: %llu", (unsigned long long)(dropped - dropped0));
	while (poll_all() > 0)
		;
}

static void test_bad_profile(void)
{
	static const char bad[] = "{\"format\": \"Toontown-Rewritten-NX-controls\", \"version\": 1, \"buttons\": {\"A\": \"key:nope\"}}";

	CHECK(input_service_init(bad, sizeof(bad) - 1, 1280, 720) == -1, "an unknown key is refused");
	// The built-in profile stays: A is Control_L.
	input_service_pad(NX2_PAD_A, 0, 0, 0, 0, now);
	CHECK(poll_all() >= 1 && evs[0].code == 0xffe3, "the built-in profile is used: A is Control_L (%#x)", evs[0].code);
	input_service_pad(0, 0, 0, 0, 0, now);
	poll_all();
}

static long call(uint32_t fn, const void *in, size_t in_len)
{
	return handlers[NX2HOST_AUDIO][fn](in, in_len, NULL, 0);
}

static void test_audio(void)
{
	struct nx2host_audio_open op = { sizeof(op), NX2HOST_AUDIO_RATE, 2, 1024 };
	static int16_t frames[2 * 1024], out[2 * 1024];
	struct nx2host_audio_write w = { sizeof(w), 0, (uint64_t)(uintptr_t)frames, 512, 0 };
	struct nx2host_audio_stats st;
	long a, b;

	audio_service_init();
	op.rate = 44100;
	CHECK(call(NX2HOST_AUDIO_OPEN, &op, sizeof(op)) < 0, "only 48 kHz");
	op.rate = NX2HOST_AUDIO_RATE;
	a = call(NX2HOST_AUDIO_OPEN, &op, sizeof(op));
	CHECK(a > 0, "a stream opens");
	w.id = (uint32_t)a;
	for (int i = 0; i < 2 * 1024; i++)
		frames[i] = (int16_t)(i % 2 ? -i : i);
	CHECK(call(NX2HOST_AUDIO_WRITE, &w, sizeof(w)) == 512, "512 frames taken");
	CHECK(call(NX2HOST_AUDIO_QUEUED, &w.id, sizeof(w.id)) == 512, "512 queued");
	audio_service_mix(out, 256);
	CHECK(out[0] == 0 && out[2] == 2 && out[3] == -3 && out[511] == -511, "the frames come out as written");
	// The rest, and 256 more than there are: the stream runs dry.
	audio_service_mix(out, 512);
	audio_service_stats(&st);
	CHECK(st.underruns == 0, "dry, but not counted until written again");
	CHECK(out[2 * 256] == 0 && out[2 * 511 + 1] == 0, "silence where it ran dry");
	call(NX2HOST_AUDIO_WRITE, &w, sizeof(w));
	audio_service_stats(&st);
	CHECK(st.underruns == 1 && st.silent == 256, "written again: one underrun, 256 frames of silence (%llu, %llu)",
	      (unsigned long long)st.underruns, (unsigned long long)st.silent);
	// Dry at the end, then dropped: the sound's end, not an underrun.
	audio_service_mix(out, 1024);
	call(NX2HOST_AUDIO_DROP, &w.id, sizeof(w.id));
	call(NX2HOST_AUDIO_WRITE, &w, sizeof(w));
	audio_service_stats(&st);
	CHECK(st.underruns == 1, "dropped while dry: not counted (%llu)", (unsigned long long)st.underruns);
	// The buffer's limit, then two streams added and clipped.
	call(NX2HOST_AUDIO_DROP, &w.id, sizeof(w.id));
	w.count = 1024;
	CHECK(call(NX2HOST_AUDIO_WRITE, &w, sizeof(w)) == 1024 && call(NX2HOST_AUDIO_WRITE, &w, sizeof(w)) == 0,
	      "a full stream takes nothing more");
	call(NX2HOST_AUDIO_DROP, &w.id, sizeof(w.id));
	b = call(NX2HOST_AUDIO_OPEN, &op, sizeof(op));
	for (int i = 0; i < 2 * 1024; i++)
		frames[i] = 30000;
	w.count = 4;
	call(NX2HOST_AUDIO_WRITE, &w, sizeof(w));
	w.id = (uint32_t)b;
	call(NX2HOST_AUDIO_WRITE, &w, sizeof(w));
	audio_service_mix(out, 4);
	CHECK(out[0] == 32767 && out[7] == 32767, "two streams added, clipped: %d", out[0]);
	CHECK(call(NX2HOST_AUDIO_CLOSE, &w.id, sizeof(w.id)) == 0 && call(NX2HOST_AUDIO_QUEUED, &w.id, sizeof(w.id)) < 0,
	      "a closed stream is gone");
}

int main(void)
{
	test_profile_and_pad();
	test_pointer_text_queue();
	test_bad_profile();
	test_audio();
	printf("test_av: %d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
