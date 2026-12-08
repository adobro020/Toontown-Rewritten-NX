// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the input namespace of the bridge (Phase 8, ADR 0017):
// one queue of events for the X11 shim, fed by the platform's sources (the
// console's pad, touch screen, Joy-Con 2 mouse, USB keyboard and mouse; the
// bench's script) through the controller profile.
//
// The pointer is kept here: absolute sources (touch, the Joy-Con mouse's
// position) place it, relative ones (a stick, a USB mouse) move it, and the
// program can warp it (NX2HOST_INPUT_SET). In relative mode (the program
// asked for movement, Panda3D's M_relative) movement is passed on as it is.
//
// The profile is JSON (docs/controls.md): each pad button does one action,
// "key:<keysym name>", "mouse:<X button>", "keyboard" (the software keyboard,
// for chat) or "none"; the left stick is four keys, the right stick moves the
// pointer. HOME and the power button never reach this: the system handles
// them (Budgets item 7).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "av.h"
#include "bridge.h"
#include "gx.h"
#include "json.h"
#include "log.h"

#define E_INVAL 22
#define QUEUE 1024
#define STICK_MAX 32767

enum action_kind { ACT_NONE, ACT_KEY, ACT_MOUSE, ACT_KEYBOARD };
struct action {
	enum action_kind kind;
	uint32_t code;
};

static const char *const button_names[NX2_PAD_BUTTONS] = {
	"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "Plus", "Minus", "LStick", "RStick", "Up", "Down", "Left", "Right",
};

struct profile {
	struct action buttons[NX2_PAD_BUTTONS];
	uint32_t stick_keys[4];       // up, down, left, right
	int stick_threshold;          // of STICK_MAX
	int pointer_speed;            // pixels per second at full tilt
	int pointer_deadzone;         // of STICK_MAX
	char name[64];
};
static struct profile profile;

static struct host_lock *lock;
static struct nx2host_input_event queue[QUEUE];
static size_t q_head, q_count;
static uint64_t polls, taken, dropped;
static uint32_t screen_w = 1280, screen_h = 720;
static int32_t px, py;               // the pointer
static int64_t frac_x, frac_y;       // sub-pixel stick movement, in 1/65536 pixels
static int relative, cursor_on, keyboard_wanted;
// The pointer as drawn (issue #35): the program's cursor image, and whether
// a device that needs a drawn pointer moved it last.
static uint32_t cursor_px[NX2HOST_CURSOR_MAX * NX2HOST_CURSOR_MAX];
static uint32_t cursor_w, cursor_h;
static int32_t cursor_hx, cursor_hy;
static int pointer_device;
static int holders[8];               // sources holding each X button down
static uint64_t last_buttons, last_pad_ns;
static int stick_down[4];

// The built-in profile (docs/controls.md). PROVISIONAL: the game's own
// default key bindings are to be read from its options screen by the owner
// (ADR 0017); until then these follow the commonly documented defaults
// (arrows to move, Control to jump, Delete to throw).
static const char default_profile[] =
	"{\"format\": \"Toontown-Rewritten-NX-controls\", \"version\": 1, \"name\": \"default (provisional)\",\n"
	" \"buttons\": {\"A\": \"key:Control_L\", \"B\": \"key:Delete\", \"X\": \"keyboard\", \"Y\": \"key:Return\",\n"
	"  \"L\": \"key:Prior\", \"R\": \"key:Next\", \"ZL\": \"mouse:3\", \"ZR\": \"mouse:1\",\n"
	"  \"Plus\": \"key:Escape\", \"Minus\": \"key:Tab\", \"LStick\": \"key:Shift_L\", \"RStick\": \"mouse:2\",\n"
	"  \"Up\": \"key:Up\", \"Down\": \"key:Down\", \"Left\": \"key:Left\", \"Right\": \"key:Right\"},\n"
	" \"left_stick\": {\"as\": \"keys\", \"up\": \"Up\", \"down\": \"Down\", \"left\": \"Left\", \"right\": \"Right\",\n"
	"  \"threshold\": 0.5},\n"
	" \"right_stick\": {\"as\": \"pointer\", \"speed\": 900, \"deadzone\": 0.15}}\n";

uint32_t input_keysym(const char *name)
{
	static const struct {
		const char *name;
		uint32_t sym;
	} keys[] = {
#define NX2_KEY(n, sym, code, shifted) { n, sym },
#include "../../guest/shims/x11/keysyms.h"
#undef NX2_KEY
	};

	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
		if (!strcmp(keys[i].name, name))
			return keys[i].sym;
	return 0;
}

static int parse_action(const char *text, struct action *out)
{
	if (!strcmp(text, "none")) {
		out->kind = ACT_NONE;
		return 0;
	}
	if (!strcmp(text, "keyboard")) {
		out->kind = ACT_KEYBOARD;
		return 0;
	}
	if (!strncmp(text, "key:", 4) && (out->code = input_keysym(text + 4))) {
		out->kind = ACT_KEY;
		return 0;
	}
	if (!strncmp(text, "mouse:", 6) && text[6] >= '1' && text[6] <= '7' && !text[7]) {
		out->kind = ACT_MOUSE;
		out->code = (uint32_t)(text[6] - '0');
		return 0;
	}
	return -1;
}

static double number(const json_value *obj, const char *key, double def)
{
	const json_value *v = json_get(obj, key);

	return v && v->type == JSON_NUMBER ? v->number : def;
}

// Fills profile from JSON text; -1 (and profile unchanged) if it is not one.
static int load_profile(const char *text, size_t len)
{
	json_doc *doc = json_parse(text, len);
	const json_value *root, *buttons, *left, *right;
	struct profile p;
	int rc = -1;

	if (!doc)
		return -1;
	memset(&p, 0, sizeof(p));
	root = json_root(doc);
	if (strcmp(json_str(root, "format", ""), "Toontown-Rewritten-NX-controls") || json_int(root, "version", 0) != 1)
		goto out;
	snprintf(p.name, sizeof(p.name), "%s", json_str(root, "name", "unnamed"));
	buttons = json_get(root, "buttons");
	for (int i = 0; i < NX2_PAD_BUTTONS; i++) {
		const char *a = json_str(buttons, button_names[i], "none");

		if (parse_action(a, &p.buttons[i])) {
			log_printf("input: profile: button %s: unknown action \"%s\"\n", button_names[i], a);
			goto out;
		}
	}
	left = json_get(root, "left_stick");
	if (left && !strcmp(json_str(left, "as", "keys"), "keys")) {
		static const char *const dirs[4] = { "up", "down", "left", "right" };

		for (int i = 0; i < 4; i++) {
			const char *k = json_str(left, dirs[i], "");

			if (*k && !(p.stick_keys[i] = input_keysym(k))) {
				log_printf("input: profile: left stick %s: unknown key \"%s\"\n", dirs[i], k);
				goto out;
			}
		}
		p.stick_threshold = (int)(number(left, "threshold", 0.5) * STICK_MAX);
	}
	right = json_get(root, "right_stick");
	if (right && !strcmp(json_str(right, "as", "pointer"), "pointer")) {
		p.pointer_speed = (int)number(right, "speed", 900);
		p.pointer_deadzone = (int)(number(right, "deadzone", 0.15) * STICK_MAX);
	}
	if (p.stick_threshold < 0 || p.stick_threshold > STICK_MAX || p.pointer_speed < 0 || p.pointer_speed > 10000 ||
	    p.pointer_deadzone < 0 || p.pointer_deadzone >= STICK_MAX)
		goto out;
	profile = p;
	rc = 0;
out:
	json_free(doc);
	return rc;
}

// With the lock held.
static void enqueue(const struct nx2host_input_event *ev)
{
	if (q_count == QUEUE) {
		dropped++;
		return;
	}
	queue[(q_head + q_count) % QUEUE] = *ev;
	q_count++;
}

static void clamp_pointer(void)
{
	if (px < 0)
		px = 0;
	if (py < 0)
		py = 0;
	if (px >= (int32_t)screen_w)
		px = (int32_t)screen_w - 1;
	if (py >= (int32_t)screen_h)
		py = (int32_t)screen_h - 1;
}

// With the lock held: one event from a source, the pointer kept up to date.
static void push_locked(const struct nx2host_input_event *in)
{
	struct nx2host_input_event ev = *in;

	if (!ev.ns)
		ev.ns = host_now_ns();
	switch (ev.type) {
	case NX2_EV_MOTION:
		// A position: the touch screen (the finger shows where it is).
		pointer_device = 0;
		px = ev.x;
		py = ev.y;
		clamp_pointer();
		ev.x = px;
		ev.y = py;
		break;
	case NX2_EV_RELATIVE:
		// Movement: a mouse, the Joy-Con 2 mouse, a stick.
		pointer_device = 1;
		if (!relative) {
			// The program wants a position: move the pointer.
			px += ev.x;
			py += ev.y;
			clamp_pointer();
			ev.type = NX2_EV_MOTION;
			ev.x = px;
			ev.y = py;
		}
		break;
	case NX2_EV_BUTTON:
		// Two sources may hold one button: a Joy-Con 2 in mouse mode sends
		// its shoulder as the mouse's button and as the pad's ZR (button 1
		// in the default profile; the second console run saw every click
		// twice). The first press and the last release pass.
		if (ev.code >= 1 && ev.code <= 7) {
			if (ev.flags & 1) {
				if (holders[ev.code]++)
					return;
			} else {
				if (!holders[ev.code] || --holders[ev.code])
					return;
			}
		}
		ev.x = px;
		ev.y = py;
		break;
	case NX2_EV_MODE:
		screen_w = (uint32_t)ev.x;
		screen_h = (uint32_t)ev.y;
		clamp_pointer();
		break;
	default:
		break;
	}
	enqueue(&ev);
}

void input_service_push(const struct nx2host_input_event *ev)
{
	host_lock_acquire(lock);
	push_locked(ev);
	host_lock_release(lock);
}

static void key(uint32_t sym, int down, uint64_t ns)
{
	struct nx2host_input_event ev = { NX2_EV_KEY, (uint16_t)(down ? 1 : 0), sym, 0, 0, ns };

	push_locked(&ev);
}

static void do_action(const struct action *a, int down, uint64_t ns)
{
	struct nx2host_input_event ev = { 0, (uint16_t)(down ? 1 : 0), a->code, 0, 0, ns };

	switch (a->kind) {
	case ACT_KEY:
		ev.type = NX2_EV_KEY;
		push_locked(&ev);
		break;
	case ACT_MOUSE:
		ev.type = NX2_EV_BUTTON;
		push_locked(&ev);
		break;
	case ACT_KEYBOARD:
		if (down)
			keyboard_wanted = 1;
		break;
	default:
		break;
	}
}

void input_service_pad(uint64_t buttons, int32_t lx, int32_t ly, int32_t rx, int32_t ry, uint64_t ns)
{
	uint64_t changed;
	int want[4];

	host_lock_acquire(lock);
	changed = buttons ^ last_buttons;
	for (int i = 0; i < NX2_PAD_BUTTONS; i++)
		if (changed & (1ULL << i))
			do_action(&profile.buttons[i], (int)((buttons >> i) & 1), ns);
	last_buttons = buttons;

	// Left stick: four keys, pressed past the threshold, released below
	// half of it (no chatter at the edge). Up is positive y on the pad.
	want[0] = ly > profile.stick_threshold || (stick_down[0] && ly > profile.stick_threshold / 2);
	want[1] = ly < -profile.stick_threshold || (stick_down[1] && ly < -profile.stick_threshold / 2);
	want[2] = lx < -profile.stick_threshold || (stick_down[2] && lx < -profile.stick_threshold / 2);
	want[3] = lx > profile.stick_threshold || (stick_down[3] && lx > profile.stick_threshold / 2);
	for (int i = 0; i < 4; i++)
		if (profile.stick_keys[i] && profile.stick_threshold && want[i] != stick_down[i]) {
			stick_down[i] = want[i];
			key(profile.stick_keys[i], want[i], ns);
		}

	// Right stick: the pointer, at speed * tilt pixels per second.
	if (profile.pointer_speed && last_pad_ns && ns > last_pad_ns) {
		uint64_t dt = ns - last_pad_ns;
		int32_t dx = 0, dy = 0;

		if (dt > 100000000ULL)
			dt = 100000000ULL;   // after a pause (HOME, sleep): no jump
		if (rx > profile.pointer_deadzone || rx < -profile.pointer_deadzone)
			frac_x += (int64_t)rx * profile.pointer_speed * (int64_t)(dt / 1000) / 499985;   // 1/65536 px: tilt/32767 * dt/1e6 s * 65536
		if (ry > profile.pointer_deadzone || ry < -profile.pointer_deadzone)
			frac_y -= (int64_t)ry * profile.pointer_speed * (int64_t)(dt / 1000) / 499985;
		dx = (int32_t)(frac_x / 65536);
		dy = (int32_t)(frac_y / 65536);
		frac_x -= (int64_t)dx * 65536;
		frac_y -= (int64_t)dy * 65536;
		if (dx || dy) {
			struct nx2host_input_event ev = { NX2_EV_RELATIVE, 0, 0, dx, dy, ns };

			push_locked(&ev);
		}
	}
	last_pad_ns = ns;
	host_lock_release(lock);
}

void input_service_mode(uint32_t width, uint32_t height)
{
	struct nx2host_input_event ev = { NX2_EV_MODE, 0, 0, (int32_t)width, (int32_t)height, 0 };

	input_service_push(&ev);
}

// UTF-8 to code points; each a key press and release (an X keysym: Latin-1
// as itself, the rest as 0x1000000 + the code point, as X11 defines).
void input_service_text(const char *s)
{
	const unsigned char *p = (const unsigned char *)s;
	uint64_t ns = host_now_ns();

	host_lock_acquire(lock);
	while (*p) {
		uint32_t cp;
		int extra;

		if (*p < 0x80) {
			cp = *p;
			extra = 0;
		} else if ((*p & 0xe0) == 0xc0) {
			cp = *p & 0x1f;
			extra = 1;
		} else if ((*p & 0xf0) == 0xe0) {
			cp = *p & 0x0f;
			extra = 2;
		} else if ((*p & 0xf8) == 0xf0) {
			cp = *p & 0x07;
			extra = 3;
		} else {
			p++;
			continue;
		}
		p++;
		for (int i = 0; i < extra; i++) {
			if ((*p & 0xc0) != 0x80)
				break;
			cp = (cp << 6) | (*p++ & 0x3f);
		}
		if (cp == '\n')
			cp = 0xff0d;   // Return
		else if (cp >= 0x100)
			cp |= 0x1000000;
		else if (cp < 0x20)
			continue;
		key(cp, 1, ns);
		key(cp, 0, ns);
	}
	host_lock_release(lock);
}

int input_service_wants_keyboard(void)
{
	int w;

	host_lock_acquire(lock);
	w = keyboard_wanted;
	keyboard_wanted = 0;
	host_lock_release(lock);
	return w;
}

int input_service_relative(void)
{
	return relative;
}

// The host's own pointer, for a cursor without an image (a font or glyph
// cursor): an arrow, original art. X black, . white, space clear.
static const char *const arrow[] = {
	"X",          "XX",          "X.X",          "X..X",        "X...X",     "X....X",
	"X.....X",    "X......X",    "X.......X",    "X........X",  "X.....XXXX", "X..X..X",
	"X.X X..X",   "XX  X..X",    "X    X..X",    "     X..X",   "      XX",
};
#define ARROW_W 11
#define ARROW_H 17

int input_service_cursor(struct input_cursor *out, uint32_t *pixels)
{
	int draw;

	host_lock_acquire(lock);
	draw = cursor_on && !relative && pointer_device;
	if (draw) {
		out->x = px;
		out->y = py;
		if (cursor_w) {
			out->width = cursor_w;
			out->height = cursor_h;
			out->hot_x = cursor_hx;
			out->hot_y = cursor_hy;
			memcpy(pixels, cursor_px, (size_t)cursor_w * cursor_h * 4);
		}
	}
	host_lock_release(lock);
	if (draw && !cursor_w) {
		out->width = ARROW_W;
		out->height = ARROW_H;
		out->hot_x = out->hot_y = 0;
		for (int y = 0; y < ARROW_H; y++)
			for (int x = 0; x < ARROW_W; x++) {
				char c = x < (int)strlen(arrow[y]) ? arrow[y][x] : ' ';

				pixels[y * ARROW_W + x] = c == 'X' ? 0xff000000u : c == '.' ? 0xffffffffu : 0;
			}
	}
	return draw;
}

// NX2HOST_INPUT_CURSOR: the program's cursor image (issue #35).
static long input_cursor(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_cursor_image head;
	size_t n;

	(void)out;
	(void)out_len;
	if (in_len < sizeof(head))
		return -E_INVAL;
	memcpy(&head, in, sizeof(head));
	if (head.width > NX2HOST_CURSOR_MAX || head.height > NX2HOST_CURSOR_MAX)
		return -E_INVAL;
	n = (size_t)head.width * head.height * 4;
	if (in_len < sizeof(head) + n)
		return -E_INVAL;
	host_lock_acquire(lock);
	cursor_w = head.height ? head.width : 0;
	cursor_h = head.width ? head.height : 0;
	cursor_hx = head.hot_x < 0 ? 0 : head.hot_x;
	cursor_hy = head.hot_y < 0 ? 0 : head.hot_y;
	if (cursor_w)
		memcpy(cursor_px, (const unsigned char *)in + sizeof(head), n);
	host_lock_release(lock);
	log_printf("input: cursor image %ux%u, hot spot %d,%d\n", cursor_w, cursor_h, (int)cursor_hx,
		   (int)cursor_hy);
	return 0;
}

void input_service_stats(uint64_t *p, uint64_t *e, uint64_t *d)
{
	*p = polls;
	*e = taken;
	*d = dropped;
}

static long input_poll(const void *in, size_t in_len, void *out, size_t out_len)
{
	size_t n = out_len / sizeof(struct nx2host_input_event);
	struct nx2host_input_event *evs = out;
	size_t i;

	(void)in;
	(void)in_len;
	if (n > NX2HOST_INPUT_MAX)
		n = NX2HOST_INPUT_MAX;
	host_lock_acquire(lock);
	polls++;
	for (i = 0; i < n && q_count; i++) {
		evs[i] = queue[q_head];
		q_head = (q_head + 1) % QUEUE;
		q_count--;
	}
	taken += i;
	host_lock_release(lock);
	return (long)i;
}

static long input_set(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_input_set req;

	(void)out;
	(void)out_len;
	if (in_len < sizeof(req))
		return -E_INVAL;
	memcpy(&req, in, sizeof(req));
	host_lock_acquire(lock);
	if (req.relative != (uint32_t)relative || req.cursor != (uint32_t)cursor_on)
		log_printf("input: pointer %s, cursor %s\n", req.relative ? "relative" : "absolute",
			   req.cursor ? "shown" : "hidden");
	relative = req.relative != 0;
	cursor_on = req.cursor != 0;
	if (req.text)
		keyboard_wanted = 1;
	px = req.x;
	py = req.y;
	clamp_pointer();
	host_lock_release(lock);
	return 0;
}

static void input_on_exec(void)
{
	host_lock_acquire(lock);
	q_count = 0;
	memset(holders, 0, sizeof(holders));
	relative = 0;
	cursor_on = 0;
	keyboard_wanted = 0;
	cursor_w = cursor_h = 0;
	pointer_device = 0;
	host_lock_release(lock);
}

int input_service_init(const char *json, size_t len, uint32_t width, uint32_t height)
{
	int rc = 0;

	lock = host_lock_new();
	screen_w = width;
	screen_h = height;
	px = (int32_t)width / 2;
	py = (int32_t)height / 2;
	if (load_profile(default_profile, sizeof(default_profile) - 1))
		log_printf("input: the built-in profile does not parse\n");
	if (json && load_profile(json, len)) {
		log_printf("input: the profile on the card is not one (docs/controls.md); the built-in one is used\n");
		rc = -1;
	}
	log_printf("input: profile \"%s\"\n", profile.name);
	bridge_register(NX2HOST_INPUT, NX2HOST_INPUT_POLL, 1, input_poll);
	bridge_register(NX2HOST_INPUT, NX2HOST_INPUT_SET, 1, input_set);
	bridge_register(NX2HOST_INPUT, NX2HOST_INPUT_CURSOR, 1, input_cursor);
	bridge_on_exec_register(NX2HOST_INPUT, input_on_exec);
	return rc;
}
