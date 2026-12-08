// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the console's display, audio and input (Phase 8):
// the machine half of the host's GL, audio and input services
// (host/bridge/av.h) for Toontown-Rewritten-NX.nro. Not run anywhere yet: the hardware
// checklist (docs/hardware/phase-08-checklist.md) is its first run, so every
// first use of a system service is between stage markers (C1).
//
//   display  OunceVK's EGL on the default window, sized by the card's
//            data/display.json ({"resolution": "1280x720"}, "1920x1080", or
//            "auto": 1280x720 handheld, 1920x1080 docked; 1280x720 when the
//            file is absent). With "auto" a dock or undock changes the
//            window's size (libounce's nwindowSetModeDimensions) and the
//            guest gets an X mode change (input_service_mode).
//   audio    audout: 48 kHz, 16-bit stereo, three buffers of 1,024 frames
//            filled from the host's mixer on a thread of its own, above the
//            guest's priority.
//   input    120 times a second: the pad (through the controller profile:
//            data/controls.json, or the built-in one; docs/controls.md),
//            the touch screen (an absolute pointer; a touch is a press of
//            button 1 where it lands, lifted when the finger is), the
//            Joy-Con 2 mouse (Nmouse, merged pointer: movement and buttons),
//            a USB mouse and a USB keyboard. The software keyboard opens
//            when the profile's "keyboard" button is pressed (or the program
//            asks): what is typed becomes key presses. HOME and the power
//            button are the system's.
#include <EGL/egl.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>
#include "av.h"
#include "gx.h"
#include "json.h"
#include "log.h"
#include "nx_av.h"

void gx_know_thread(Handle handle, const char *what);   // nx.c: the heartbeat's threads

#define APP_DIR "sdmc:/switch/" APP_NAME   // runtime/build-nx.sh: the console's folder
#define DISPLAY_CONF APP_DIR "/data/display.json"
#define CONTROLS_CONF APP_DIR "/data/controls.json"
#define AUDIO_PRIO 0x28    // above the kernel's 0x2C and the guest's 0x3B: sound never waits
#define INPUT_PRIO 0x2C
#define AUDIO_FRAMES 1024
#define AUDIO_BUFFERS 3
#define TOUCH_W 1280       // the touch screen's range (Phase 6, run A)
#define TOUCH_H 720

static volatile int display_free;      // the login UI has let the window go
static volatile uint32_t mode_w = 1280, mode_h = 720, mode_serial = 1, docked;
static int auto_mode;
static uint32_t hand_w = 1280, hand_h = 720, dock_w = 1920, dock_h = 1080;
static volatile int started;
// The loading screen (ADR 0031): the UI keeps the window while the game
// loads; the game's first GL call asks for it and waits for the release.
static volatile int ui_holds, wanted, ui_let_go;
#define UI_WAIT_NS (30ULL * 1000000000ULL)

// ---------- display ----------
static void *window(void)
{
	return nwindowGetDefault();
}

static void mode(uint32_t *w, uint32_t *h, uint32_t *hz, uint32_t *d, uint32_t *serial)
{
	*w = mode_w;
	*h = mode_h;
	*hz = 60;
	*d = docked;
	*serial = mode_serial;
}

static void read_mode(void);
static void take_display(void);

// The game's EGL starts (its X display opens): the loading screen goes
// first. From a guest thread, under the GL service's lock.
static int acquire(void)
{
	if (display_free)
		return 0;
	if (!ui_holds) {
		log_printf("gl: the login UI has the screen; no GL for the guest now\n");
		return -1;
	}
	wanted = 1;
	log_printf("gl: the game asks for the screen; the loading screen lets it go\n");
	stage_begin("display-from-ui");
	for (uint64_t waited = 0; !ui_let_go && waited < UI_WAIT_NS; waited += 10000000ULL)
		svcSleepThread(10000000ULL);
	stage_end("display-from-ui", ui_let_go ? 0 : -1);
	if (!ui_let_go) {
		log_printf("gl: the loading screen did not let the screen go within 30 s\n");
		return -1;
	}
	take_display();
	return 0;
}

int nx_av_display_wanted(void)
{
	return wanted;
}

void nx_av_display_released(void)
{
	ui_let_go = 1;
}

// No live view on the console (ADR 0023): want_frame and frame stay NULL.
static const struct gl_platform nx_gl = { 0, window, mode, acquire, NULL, NULL };

static char *read_text(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	char *buf = NULL;
	long n;

	*len = 0;
	if (!f)
		return NULL;
	if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) >= 0 && n < (64 << 10) && !fseek(f, 0, SEEK_SET) &&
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

static void read_display_conf(void)
{
	size_t len;
	char *text = read_text(DISPLAY_CONF, &len);
	json_doc *doc = text ? json_parse(text, len) : NULL;
	const char *res = doc ? json_str(json_root(doc), "resolution", "1280x720") : "1280x720";

	if (!strcmp(res, "1920x1080")) {
		hand_w = dock_w = 1920;
		hand_h = dock_h = 1080;
	} else if (!strcmp(res, "auto")) {
		auto_mode = 1;
	} else {
		if (strcmp(res, "1280x720"))
			log_printf("display: %s: resolution \"%s\" is not one of 1280x720, 1920x1080, auto\n",
				   DISPLAY_CONF, res);
		hand_w = dock_w = 1280;
		hand_h = dock_h = 720;
	}
	json_free(doc);
	free(text);
}

// The window's size for the operation mode now; a change is a mode change
// for the guest. From the main thread (appletMainLoop handles the
// operation-mode message there).
void nx_av_poll_mode(void)
{
	// While the loading screen has the window its size is the UI's.
	if (!started || !display_free)
		return;
	read_mode();
}

static void read_mode(void)
{
	u32 w = 0, h = 0;
	int d;

	d = appletGetOperationMode() == AppletOperationMode_Console;
	if (R_FAILED(nwindowGetDimensions(nwindowGetDefault(), &w, &h)) || !w || !h)
		return;
	if (w != mode_w || h != mode_h || d != (int)docked) {
		log_printf("display: %s, %ux%u\n", d ? "docked" : "handheld", w, h);
		docked = (uint32_t)d;
		if (w != mode_w || h != mode_h) {
			mode_w = w;
			mode_h = h;
			mode_serial++;
			input_service_mode(w, h);
		}
	}
}

// ---------- audio ----------
static Thread audio_thread;
static volatile int audio_stop;
static int in_flight;                 // buffers audout holds
static volatile uint64_t device_dry;  // times it held none (the host was late)

static void audio_device(void *arg)
{
	static AudioOutBuffer bufs[AUDIO_BUFFERS];
	size_t size = (AUDIO_FRAMES * 2 * sizeof(int16_t) + 0xfff) & ~(size_t)0xfff;
	Result rc;

	(void)arg;
	stage_begin("audio-out");
	rc = audoutInitialize();
	if (R_SUCCEEDED(rc))
		rc = audoutStartAudioOut();
	stage_end("audio-out", rc);
	if (R_FAILED(rc)) {
		log_printf("audio: no audio out (0x%x)\n", rc);
		return;
	}
	log_printf("audio: audio out %u Hz, %u channels, format %d; %d buffers of %d frames\n",
		   audoutGetSampleRate(), audoutGetChannelCount(), (int)audoutGetPcmFormat(), AUDIO_BUFFERS,
		   AUDIO_FRAMES);
	for (int i = 0; i < AUDIO_BUFFERS; i++) {
		bufs[i].next = NULL;
		bufs[i].buffer = memalign(0x1000, size);
		bufs[i].buffer_size = size;
		bufs[i].data_size = AUDIO_FRAMES * 2 * sizeof(int16_t);
		bufs[i].data_offset = 0;
		if (!bufs[i].buffer) {
			log_printf("audio: no memory for the buffers\n");
			return;
		}
		audio_service_mix(bufs[i].buffer, AUDIO_FRAMES);
		audoutAppendAudioOutBuffer(&bufs[i]);
	}
	in_flight = AUDIO_BUFFERS;
	while (!audio_stop) {
		AudioOutBuffer *released = NULL;
		u32 count = 0;

		if (R_FAILED(audoutWaitPlayFinish(&released, &count, 100000000ULL)))
			continue;
		// A call gives back one buffer; one wake may stand for several:
		// take every released one before waiting again.
		while (released && count) {
			if (--in_flight == 0)
				device_dry++;   // audout played its last: a gap until this one is back
			audio_service_mix(released->buffer, AUDIO_FRAMES);
			audoutAppendAudioOutBuffer(released);
			in_flight++;
			released = NULL;
			count = 0;
			if (R_FAILED(audoutGetReleasedAudioOutBuffer(&released, &count)))
				break;
		}
	}
	audoutStopAudioOut();
	audoutExit();
}

// ---------- input ----------
static Thread input_thread;
static volatile int input_stop;

// USB keyboard usage codes (HidKeyboardKey) to X key symbol names.
static const char *const usage_names[232] = {
	[4] = "a", [5] = "b", [6] = "c", [7] = "d", [8] = "e", [9] = "f", [10] = "g", [11] = "h", [12] = "i",
	[13] = "j", [14] = "k", [15] = "l", [16] = "m", [17] = "n", [18] = "o", [19] = "p", [20] = "q",
	[21] = "r", [22] = "s", [23] = "t", [24] = "u", [25] = "v", [26] = "w", [27] = "x", [28] = "y",
	[29] = "z", [30] = "1", [31] = "2", [32] = "3", [33] = "4", [34] = "5", [35] = "6", [36] = "7",
	[37] = "8", [38] = "9", [39] = "0", [40] = "Return", [41] = "Escape", [42] = "BackSpace", [43] = "Tab",
	[44] = "space", [45] = "minus", [46] = "equal", [47] = "bracketleft", [48] = "bracketright",
	[49] = "backslash", [51] = "semicolon", [52] = "apostrophe", [53] = "grave", [54] = "comma",
	[55] = "period", [56] = "slash", [57] = "Caps_Lock", [58] = "F1", [59] = "F2", [60] = "F3", [61] = "F4",
	[62] = "F5", [63] = "F6", [64] = "F7", [65] = "F8", [66] = "F9", [67] = "F10", [68] = "F11",
	[69] = "F12", [70] = "Print", [71] = "Scroll_Lock", [72] = "Pause", [73] = "Insert", [74] = "Home",
	[75] = "Prior", [76] = "Delete", [77] = "End", [78] = "Next", [79] = "Right", [80] = "Left",
	[81] = "Down", [82] = "Up", [83] = "Num_Lock", [84] = "KP_Divide", [85] = "KP_Multiply",
	[86] = "KP_Subtract", [87] = "KP_Add", [88] = "KP_Enter", [89] = "KP_1", [90] = "KP_2", [91] = "KP_3",
	[92] = "KP_4", [93] = "KP_5", [94] = "KP_6", [95] = "KP_7", [96] = "KP_8", [97] = "KP_9", [98] = "KP_0",
	[99] = "KP_Decimal", [101] = "Menu", [224] = "Control_L", [225] = "Shift_L", [226] = "Alt_L",
	[227] = "Super_L", [228] = "Control_R", [229] = "Shift_R", [230] = "Alt_R", [231] = "Super_R",
};

static uint64_t pad_bits(u64 b)
{
	static const struct {
		u64 hid;
		uint64_t ours;
	} map[] = {
		{ HidNpadButton_A, NX2_PAD_A }, { HidNpadButton_B, NX2_PAD_B }, { HidNpadButton_X, NX2_PAD_X },
		{ HidNpadButton_Y, NX2_PAD_Y }, { HidNpadButton_L, NX2_PAD_L }, { HidNpadButton_R, NX2_PAD_R },
		{ HidNpadButton_ZL, NX2_PAD_ZL }, { HidNpadButton_ZR, NX2_PAD_ZR },
		{ HidNpadButton_Plus, NX2_PAD_PLUS }, { HidNpadButton_Minus, NX2_PAD_MINUS },
		{ HidNpadButton_StickL, NX2_PAD_LSTICK }, { HidNpadButton_StickR, NX2_PAD_RSTICK },
		{ HidNpadButton_Up, NX2_PAD_UP }, { HidNpadButton_Down, NX2_PAD_DOWN },
		{ HidNpadButton_Left, NX2_PAD_LEFT }, { HidNpadButton_Right, NX2_PAD_RIGHT },
	};
	uint64_t out = 0;

	for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
		if (b & map[i].hid)
			out |= map[i].ours;
	return out;
}

static void push(uint16_t type, uint16_t flags, uint32_t code, int32_t x, int32_t y)
{
	struct nx2host_input_event e = { type, flags, code, x, y, 0 };

	input_service_push(&e);
}

static void mouse_buttons(u32 now, u32 *last)
{
	// HidMouseButton bits 0-2 are left, right, middle: X buttons 1, 3, 2.
	static const uint32_t x_button[3] = { 1, 3, 2 };

	for (int i = 0; i < 3; i++)
		if ((now ^ *last) & (1u << i))
			push(NX2_EV_BUTTON, (uint16_t)((now >> i) & 1), x_button[i], 0, 0);
	*last = now;
}

static void wheel(int32_t dy)
{
	// X's wheel: button 4 up, 5 down, a press and a release per step.
	for (int32_t n = dy > 0 ? dy : -dy; n > 0; n--) {
		push(NX2_EV_BUTTON, 1, dy > 0 ? 4 : 5, 0, 0);
		push(NX2_EV_BUTTON, 0, dy > 0 ? 4 : 5, 0, 0);
	}
}

static void software_keyboard(void)
{
	SwkbdConfig kbd;
	char text[256];
	Result rc;

	stage_begin("input-keyboard");
	rc = swkbdCreate(&kbd, 0);
	if (R_FAILED(rc)) {
		stage_end("input-keyboard", rc);
		log_printf("input: no software keyboard (0x%x)\n", rc);
		return;
	}
	swkbdConfigMakePresetDefault(&kbd);
	swkbdConfigSetHeaderText(&kbd, "Type, then OK (Toontown-Rewritten-NX, unofficial)");
	swkbdConfigSetStringLenMax(&kbd, 200);
	memset(text, 0, sizeof(text));
	rc = swkbdShow(&kbd, text, sizeof(text));
	swkbdClose(&kbd);
	stage_end("input-keyboard", R_SUCCEEDED(rc) ? 0 : rc);
	// What was typed is never logged (it may be a chat message).
	if (R_SUCCEEDED(rc) && text[0])
		input_service_text(text);
	memset(text, 0, sizeof(text));
}

#ifdef __SWITCH2__
// The Joy-Con 2 mouse (Nmouse), each Joy-Con on its own handle. The first
// console run (2026-12-02) read only the merged pointer, which follows the
// sources hidSetMergedNmouseSourceTypes() chose, and none had been: nothing
// came. Each device's samples with delta are read instead, newest first, the
// ones not seen yet used oldest first: the movement (bit 1 of flags, "the
// sensor tracked", is counted, not required), the buttons, the wheel. A
// device whose deltas stay 0 while its position moves gets the position's
// change. The counts go to the log at each program's end (nx_av_report()).
#define NM_DEVICES 4
static struct {
	HidNmouseHandle handle;
	int used;
	u64 last_sample;
	u32 buttons;
	s32 x, y;
} nm_dev[NM_DEVICES];
static volatile uint64_t nm_samples, nm_moved, nm_untracked;
static volatile int nm_devices_seen;
static int nm_logged;

static void joycon_mouse(void)
{
	HidNmouseHandle handles[HID_NMOUSE_HANDLES_PER_NPAD * 9];
	s32 count = 0;

	if (R_FAILED(hidGetAllNmouseHandles(handles, (s32)(sizeof(handles) / sizeof(handles[0])), &count)))
		return;
	for (s32 h = 0; h < count; h++) {
		HidNmouseStateWithDelta st[16];
		size_t n = 0;
		u32 types = 0;
		int d;

		for (d = 0; d < NM_DEVICES; d++)
			if (nm_dev[d].used && !memcmp(&nm_dev[d].handle, &handles[h], sizeof(handles[h])))
				break;
		if (d == NM_DEVICES) {
			for (d = 0; d < NM_DEVICES && nm_dev[d].used; d++)
				;
			if (d == NM_DEVICES)
				continue;
			memset(&nm_dev[d], 0, sizeof(nm_dev[d]));
			nm_dev[d].handle = handles[h];
			nm_dev[d].used = 1;
			hidGetNmouseTypeSet(handles[h], &types);
			nm_devices_seen++;
			log_printf("input: Joy-Con mouse device %d seen (types %#x)\n", d, types);
		}
		if (R_FAILED(hidGetNmouseStatesWithDelta(handles[h], st, 16, &n)))
			continue;
		for (size_t i = n; i-- > 0;) {
			HidNmouseStateWithDelta *s = &st[i];
			s32 dx = s->delta_x, dy = s->delta_y;

			if (s->sampling_number <= nm_dev[d].last_sample)
				continue;
			if (!nm_dev[d].last_sample) {
				// The first look: only where it is.
				nm_dev[d].last_sample = s->sampling_number;
				nm_dev[d].x = s->x;
				nm_dev[d].y = s->y;
				nm_dev[d].buttons = s->buttons;
				continue;
			}
			nm_dev[d].last_sample = s->sampling_number;
			nm_samples++;
			if (!dx && !dy) {
				dx = s->x - nm_dev[d].x;
				dy = s->y - nm_dev[d].y;
			}
			nm_dev[d].x = s->x;
			nm_dev[d].y = s->y;
			if (!(s->flags & 2))
				nm_untracked++;
			if (dx || dy) {
				nm_moved++;
				push(NX2_EV_RELATIVE, 0, 0, dx, dy);
			}
			// A few samples in the log, for the next run's reading.
			if ((dx || dy || s->buttons != nm_dev[d].buttons) && nm_logged < 12) {
				nm_logged++;
				log_printf("input: Joy-Con mouse %d: delta %d,%d at %d,%d of %dx%d, buttons %#x, flags %#x\n", d,
					   s->delta_x, s->delta_y, s->x, s->y, s->width, s->height, s->buttons, s->flags);
			}
			mouse_buttons(s->buttons, &nm_dev[d].buttons);
			if (s->wheel_delta_y)
				wheel(s->wheel_delta_y > 0 ? 1 : -1);
		}
	}
}
#else
// The Switch 1 has no Joy-Con 2 and libnx no Nmouse: the pad, the touch
// screen and a USB mouse and keyboard are the input there (ADR 0032).
static volatile uint64_t nm_samples, nm_moved, nm_untracked;
static volatile int nm_devices_seen;
#endif

static void input_poll(void *arg)
{
	PadState pad;
	HidTouchScreenState touch = { 0 };
	HidMouseState mouse = { 0 };
	HidKeyboardState keys = { 0 }, last_keys = { 0 };
	u64 last_mouse_sample = 0;
	u32 last_mouse_buttons = 0;
	int touching = 0, have_nmouse;
	uint64_t next = armTicksToNs(armGetSystemTick());

	(void)arg;
	stage_begin("input-start");
	padConfigureInput(1, HidNpadStyleSet_NpadStandard);
	padInitializeDefault(&pad);
	hidInitializeTouchScreen();
	hidInitializeKeyboard();
	hidInitializeMouse();
#ifdef __SWITCH2__
	have_nmouse = R_SUCCEEDED(hidInitializeNmouse(NULL, 0, (s32)mode_w, (s32)mode_h, HidNmousePointerType_Default));
#else
	have_nmouse = 0;
#endif
	if (have_nmouse) {
		// The merged pointer follows only the sources chosen here (none
		// until then); we read each device anyway (joycon_mouse()).
#ifdef __SWITCH2__
		Result rc = hidSetMergedNmouseSourceTypes(HidNmouseType_JoyLeft | HidNmouseType_JoyRight);

		if (R_FAILED(rc))
			log_printf("input: Nmouse: merged sources not set (0x%x)\n", rc);
#endif
	}
	stage_end("input-start", 0);
	log_printf("input: pad, touch screen, USB keyboard and mouse%s\n",
		   have_nmouse ? ", Joy-Con 2 mouse (Nmouse)" : "; no Joy-Con 2 mouse (Nmouse refused)");
	while (!input_stop) {
		uint64_t now = armTicksToNs(armGetSystemTick());

		padUpdate(&pad);
		{
			HidAnalogStickState l = padGetStickPos(&pad, 0), r = padGetStickPos(&pad, 1);

			input_service_pad(pad_bits(padGetButtons(&pad)), l.x, l.y, r.x, r.y, now);
		}
		// Touch: the first finger is the pointer; down presses button 1.
		if (hidGetTouchScreenStates(&touch, 1)) {
			if (touch.count > 0) {
				int32_t x = (int32_t)((uint64_t)touch.touches[0].x * mode_w / TOUCH_W);
				int32_t y = (int32_t)((uint64_t)touch.touches[0].y * mode_h / TOUCH_H);

				push(NX2_EV_MOTION, 0, 0, x, y);
				if (!touching)
					push(NX2_EV_BUTTON, 1, 1, 0, 0);
				touching = 1;
			} else if (touching) {
				push(NX2_EV_BUTTON, 0, 1, 0, 0);
				touching = 0;
			}
		}
		// A USB mouse: movement and buttons.
		if (hidGetMouseStates(&mouse, 1) && mouse.sampling_number != last_mouse_sample) {
			last_mouse_sample = mouse.sampling_number;
			if (mouse.delta_x || mouse.delta_y)
				push(NX2_EV_RELATIVE, 0, 0, mouse.delta_x, mouse.delta_y);
			mouse_buttons(mouse.buttons, &last_mouse_buttons);
			if (mouse.wheel_delta_y)
				wheel(mouse.wheel_delta_y > 0 ? 1 : -1);
		}
#ifdef __SWITCH2__
		if (have_nmouse)
			joycon_mouse();
#endif
		// A USB keyboard: keys that changed.
		if (hidGetKeyboardStates(&keys, 1)) {
			for (int k = 0; k < 232; k++) {
				int down = hidKeyboardStateGetKey(&keys, (HidKeyboardKey)k);

				if (down != hidKeyboardStateGetKey(&last_keys, (HidKeyboardKey)k) && usage_names[k]) {
					uint32_t sym = input_keysym(usage_names[k]);

					if (sym)
						push(NX2_EV_KEY, (uint16_t)down, sym, 0, 0);
				}
			}
			last_keys = keys;
		}
		if (input_service_wants_keyboard())
			software_keyboard();
		// 120 Hz; after a pause (HOME, sleep) no catching up.
		next += 8333333;
		if (next < now)
			next = now + 8333333;
		svcSleepThread((s64)(next - now));
	}
#ifdef __SWITCH2__
	if (have_nmouse)
		hidFinalizeNmouse();
#endif
}

// ---------- start, report ----------
void nx_av_init(void)
{
	size_t len = 0;
	char *profile;

	read_display_conf();
	mode_w = hand_w;
	mode_h = hand_h;
	profile = read_text(CONTROLS_CONF, &len);
	gl_service_init(&nx_gl);
	audio_service_init();
	input_service_init(profile, len, mode_w, mode_h);
	free(profile);
}

// The window becomes the guest's: its size before EGL makes a surface on it.
static void take_display(void)
{
	Result rc;

	stage_begin("display-mode");
#ifdef __SWITCH2__
	rc = auto_mode ? nwindowSetModeDimensions(nwindowGetDefault(), 1280, 720, 1920, 1080)
		       : nwindowSetDimensions(nwindowGetDefault(), hand_w, hand_h);
#else
	// libnx has one size for both modes; 1280x720, the Switch 1's handheld
	// screen, is scaled to the TV when docked.
	rc = nwindowSetDimensions(nwindowGetDefault(), auto_mode ? 1280 : hand_w, auto_mode ? 720 : hand_h);
#endif
	stage_end("display-mode", rc);
	if (R_FAILED(rc))
		log_printf("display: the window's size was not set (0x%x)\n", rc);
	display_free = 1;
	read_mode();
	log_printf("display: %ux%u%s\n", mode_w, mode_h, auto_mode ? " (auto: 1920x1080 when docked)" : "");
}

int nx_av_start(u64 cores, int ui_has_screen)
{
	if (started)
		return 0;
	started = 1;
	if (ui_has_screen) {
		ui_holds = 1;
		log_printf("display: the loading screen keeps it until the game asks\n");
	} else {
		take_display();
	}
	if (R_SUCCEEDED(threadCreate(&audio_thread, audio_device, NULL, NULL, 0x10000, AUDIO_PRIO, -2))) {
		svcSetThreadCoreMask(audio_thread.handle, -3, cores);
		gx_know_thread(audio_thread.handle, "audio");
		threadStart(&audio_thread);
	} else {
		log_printf("audio: no thread\n");
	}
	// 2 MB: the software keyboard's applet is driven from this thread.
	if (R_SUCCEEDED(threadCreate(&input_thread, input_poll, NULL, NULL, 2 << 20, INPUT_PRIO, -2))) {
		svcSetThreadCoreMask(input_thread.handle, -3, cores);
		gx_know_thread(input_thread.handle, "input");
		threadStart(&input_thread);
	} else {
		log_printf("input: no thread\n");
	}
	return 0;
}

void nx_av_heartbeat(void)
{
	// Read only by the heartbeat's thread. gl_frames() is a counter the
	// guest's swap bumps; a 64-bit aligned read of it is never torn.
	static uint64_t last, last_ns;
	uint64_t f = gl_frames(), now = armTicksToNs(armGetSystemTick());

	// The frame rate over the time since the last heartbeat, measured (the
	// watchdog sleeps 10 s and then works, so the window is a little more).
	// A counter and a clock read every 10 s: nothing in the game's frame.
	if (f && last_ns && now > last_ns) {
		uint64_t tenths = (f - last) * 10000000000ULL / (now - last_ns);

		log_printf("av: %llu frames shown, %llu in the last %llu.%llu s: %llu.%llu fps\n",
			   (unsigned long long)f, (unsigned long long)(f - last),
			   (unsigned long long)((now - last_ns) / 1000000000ULL),
			   (unsigned long long)((now - last_ns) / 100000000ULL % 10),
			   (unsigned long long)(tenths / 10), (unsigned long long)(tenths % 10));
	}
	last = f;
	last_ns = now;
}

void nx_av_report(void)
{
	struct nx2host_audio_stats a;
	uint64_t polls, events, dropped;

	audio_service_stats(&a);
	input_service_stats(&polls, &events, &dropped);
	log_printf("av: %llu frames shown; audio %llu frames played, %llu underruns (%llu frames of silence), "
		   "audio out ran dry %llu times; input %llu polls, %llu events, %llu dropped\n",
		   (unsigned long long)gl_frames(), (unsigned long long)a.played, (unsigned long long)a.underruns,
		   (unsigned long long)a.silent, (unsigned long long)device_dry, (unsigned long long)polls,
		   (unsigned long long)events, (unsigned long long)dropped);
	log_printf("av: Joy-Con mouse: %d device(s) seen, %llu samples, %llu moved, %llu not tracked\n",
		   nm_devices_seen, (unsigned long long)nm_samples, (unsigned long long)nm_moved,
		   (unsigned long long)nm_untracked);
}
