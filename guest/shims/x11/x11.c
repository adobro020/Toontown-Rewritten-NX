// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - libX11.so.6 for the guest (Phase 8, ADR 0017): what
// an X11 program (TTREngine's Panda3D window, our test programs) asks of
// Xlib, answered without an X server. Box64 wraps the x86-64 program's
// libX11.so.6 to this aarch64 library.
//
// One display and one screen, the console's size (the host's gl namespace);
// every window fills the screen (a full-screen window manager, in effect:
// asked to move or resize, a window gets a ConfigureNotify with the screen's
// size). Events come from the host's input service (NX2HOST_INPUT_POLL),
// read whenever the program looks at its queue, and from what the program
// does (map, unmap, warp). Nothing is drawn by X: the program draws with GL.
//
// The Display is Xlib's own structure (Xlibint.h), because programs read it
// through Xlib's macros (DefaultScreen, RootWindow, DisplayWidth...) and Box64
// reads some of its fields (wrappedlibx11.c, my_XOpenDisplay): the hooks it
// looks at stay NULL.
//
// What is not done here (drawing, fonts, selections) answers as Xlib does
// when it fails, and says so once in the log (nx2x_log_once).
#include "x11int.h"
#include <X11/Xatom.h>
#include <X11/XKBlib.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "nx2host.h"

pthread_mutex_t nx2x_lock = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;

// Box64 bridges these two at load (wrappedlibx11.c's CUSTOM_INIT reads the
// pointers): they must exist and point to functions.
static void lock_noop(LockInfoPtr l) { (void)l; }
EXPORT void (*_XLockMutex_fn)(LockInfoPtr) = lock_noop;
EXPORT void (*_XUnlockMutex_fn)(LockInfoPtr) = lock_noop;

// ---------- the log ----------
void nx2x_log(const char *fmt, ...)
{
	char line[512];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (nx2host_log(NX2HOST_LOG_INFO, line) < 0)
		fprintf(stderr, "%s\n", line);
}

void nx2x_log_once(const char *what)
{
	static const char *said[256];
	static int n;

	LOCK();
	for (int i = 0; i < n; i++)
		if (said[i] == what || !strcmp(said[i], what)) {
			UNLOCK();
			return;
		}
	if (n < 256)
		said[n++] = what;
	UNLOCK();
	nx2x_log("x11: %s is not available here (answered as a failure; logged once)", what);
}

// ---------- ids, time ----------
static XID next_id = FIRST_ID;

XID nx2x_new_id(void)
{
	XID id;

	LOCK();
	id = next_id++;
	UNLOCK();
	return id;
}

Time nx2x_time(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (Time)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

// ---------- the screen ----------
static Visual visual = { NULL, VISUAL_ID, TrueColor, 0xff0000, 0x00ff00, 0x0000ff, 8, 256 };
static Depth depths[2] = { { 24, 1, &visual }, { 1, 0, NULL } };
static ScreenFormat formats[2] = { { NULL, 24, 32, 32 }, { NULL, 1, 1, 32 } };
static int screen_w = 1280, screen_h = 720;
static uint32_t screen_serial;

EXPORT void nx2x_screen_size_public(int *w, int *h)
{
	*w = screen_w;
	*h = screen_h;
}

void nx2x_screen_size(int *w, int *h)
{
	*w = screen_w;
	*h = screen_h;
}

static void read_screen(void)
{
	struct nx2host_gl_info info = { .size = sizeof(info) };

	if (nx2host_call(NX2HOST_GL, NX2HOST_GL_INFO, NULL, 0, &info, sizeof(info)) == 0 && info.width &&
	    info.height) {
		screen_w = (int)info.width;
		screen_h = (int)info.height;
		screen_serial = info.serial;
	} else {
		nx2x_log("x11: no host display; the screen is %dx%d", screen_w, screen_h);
	}
}

// ---------- windows, pixmaps, properties ----------
struct property {
	struct property *next;
	Atom name, type;
	int format;
	unsigned long count;   // items of format bits
	unsigned char *data;
};

struct window {
	Window id, parent;
	int mapped, input_only;
	long mask;
	Colormap colormap;
	Cursor cursor;
	struct property *props;
	struct window *next;
};

struct pixmap {
	Pixmap id;
	unsigned w, h, depth;
	int blank;              // a bitmap of zeroes (an invisible cursor's)
	struct pixmap *next;
};

struct cursor {
	Cursor id;
	int invisible;
	uint32_t *pixels;       // an image cursor's (Xcursor), NULL otherwise
	int w, h, hot_x, hot_y;
	struct cursor *next;
};

static struct window root = { ROOT_WINDOW, None, 1, 0, 0, DEFAULT_COLORMAP, None, NULL, NULL };
static struct window *windows = &root;
static struct pixmap *pixmaps;
static struct cursor *cursors;
static Window focus = None;
static int pointer_x, pointer_y;
static unsigned buttons_held, modifiers_held;
static int cursor_shown = 1;
static int cursor_told;                   // the host has heard cursor_shown once
static Cursor cursor_sent = (Cursor)-1;   // the cursor whose image the host has

static struct window *window_of(Window id)
{
	for (struct window *w = windows; w; w = w->next)
		if (w->id == id)
			return w;
	return NULL;
}

static struct pixmap *pixmap_of(Drawable id)
{
	for (struct pixmap *p = pixmaps; p; p = p->next)
		if (p->id == id)
			return p;
	return NULL;
}

// ---------- the event queue ----------
#define QUEUE 512
static XEvent queue[QUEUE];
static int q_head, q_len;
static Display *the_display;
static unsigned long serial;
static uint64_t events_made;
static nx2x_mode_hook mode_hook;

EXPORT void nx2x_set_mode_hook(nx2x_mode_hook hook)
{
	mode_hook = hook;
}

static void enqueue(XEvent *ev)
{
	ev->xany.serial = ++serial;
	if (!ev->xany.display)
		ev->xany.display = the_display;
	if (q_len == QUEUE) {
		nx2x_log_once("more than 512 events waiting (the oldest are dropped)");
		q_head = (q_head + 1) % QUEUE;
		q_len--;
	}
	queue[(q_head + q_len) % QUEUE] = *ev;
	q_len++;
	events_made++;
	if (the_display)
		((_XPrivDisplay)the_display)->qlen = q_len;
}

static void dequeue_at(int i, XEvent *out)
{
	int at = (q_head + i) % QUEUE;

	*out = queue[at];
	// Close the gap: later events move up one.
	for (int k = i; k < q_len - 1; k++)
		queue[(q_head + k) % QUEUE] = queue[(q_head + k + 1) % QUEUE];
	q_len--;
	if (the_display)
		((_XPrivDisplay)the_display)->qlen = q_len;
}

static int wants(struct window *w, long mask)
{
	return w && (w->mask & mask);
}

static void structure_event(struct window *w, int type)
{
	XEvent ev;

	if (!wants(w, StructureNotifyMask))
		return;
	memset(&ev, 0, sizeof(ev));
	ev.type = type;
	if (type == ConfigureNotify) {
		ev.xconfigure.event = ev.xconfigure.window = w->id;
		ev.xconfigure.width = screen_w;
		ev.xconfigure.height = screen_h;
	} else if (type == MapNotify) {
		ev.xmap.event = ev.xmap.window = w->id;
	} else if (type == UnmapNotify) {
		ev.xunmap.event = ev.xunmap.window = w->id;
	} else if (type == DestroyNotify) {
		ev.xdestroywindow.event = ev.xdestroywindow.window = w->id;
	}
	enqueue(&ev);
}

static void expose(struct window *w)
{
	XEvent ev;

	if (!wants(w, ExposureMask))
		return;
	memset(&ev, 0, sizeof(ev));
	ev.type = Expose;
	ev.xexpose.window = w->id;
	ev.xexpose.width = screen_w;
	ev.xexpose.height = screen_h;
	enqueue(&ev);
}

static void focus_event(struct window *w, int in)
{
	XEvent ev;

	if (!wants(w, FocusChangeMask))
		return;
	memset(&ev, 0, sizeof(ev));
	ev.type = in ? FocusIn : FocusOut;
	ev.xfocus.window = w->id;
	ev.xfocus.mode = NotifyNormal;
	ev.xfocus.detail = NotifyNonlinear;
	enqueue(&ev);
}

static void tell_host_pointer(void)
{
	struct nx2host_input_set set = { sizeof(set), 0, (uint32_t)cursor_shown, 0, pointer_x, pointer_y };

	nx2host_call(NX2HOST_INPUT, NX2HOST_INPUT_SET, &set, sizeof(set), NULL, 0);
}

static void pointer_event(int type, unsigned button, Time t)
{
	struct window *w = window_of(focus);
	XEvent ev;
	long mask;

	if (type == MotionNotify)
		mask = PointerMotionMask | (buttons_held ? ButtonMotionMask : 0);
	else
		mask = type == ButtonPress ? ButtonPressMask : ButtonReleaseMask;
	if (!wants(w, mask))
		return;
	memset(&ev, 0, sizeof(ev));
	ev.type = type;
	if (type == MotionNotify) {
		ev.xmotion.window = w->id;
		ev.xmotion.root = ROOT_WINDOW;
		ev.xmotion.time = t;
		ev.xmotion.x = ev.xmotion.x_root = pointer_x;
		ev.xmotion.y = ev.xmotion.y_root = pointer_y;
		ev.xmotion.state = buttons_held | modifiers_held;
		ev.xmotion.same_screen = True;
	} else {
		ev.xbutton.window = w->id;
		ev.xbutton.root = ROOT_WINDOW;
		ev.xbutton.time = t;
		ev.xbutton.x = ev.xbutton.x_root = pointer_x;
		ev.xbutton.y = ev.xbutton.y_root = pointer_y;
		ev.xbutton.state = buttons_held | modifiers_held;   // before this event, as X reports it
		ev.xbutton.button = button;
		ev.xbutton.same_screen = True;
	}
	enqueue(&ev);
}

static void key_event(KeySym sym, int down, Time t)
{
	struct window *w = window_of(focus);
	int shift = 0;
	KeyCode code = nx2x_keycode_for(sym, &shift);
	unsigned mod;
	XEvent ev;

	if (!code)
		return;
	mod = nx2x_modifier_of(code);
	if (wants(w, down ? KeyPressMask : KeyReleaseMask)) {
		memset(&ev, 0, sizeof(ev));
		ev.type = down ? KeyPress : KeyRelease;
		ev.xkey.window = w->id;
		ev.xkey.root = ROOT_WINDOW;
		ev.xkey.time = t;
		ev.xkey.x = ev.xkey.x_root = pointer_x;
		ev.xkey.y = ev.xkey.y_root = pointer_y;
		ev.xkey.state = buttons_held | modifiers_held | (shift ? ShiftMask : 0);
		ev.xkey.keycode = code;
		ev.xkey.same_screen = True;
		enqueue(&ev);
	}
	if (mod)
		modifiers_held = down ? modifiers_held | mod : modifiers_held & ~mod;
}

static void mode_change(int w, int h)
{
	if (w <= 0 || h <= 0 || (w == screen_w && h == screen_h))
		return;
	nx2x_log("x11: the screen is now %dx%d", w, h);
	screen_w = w;
	screen_h = h;
	if (the_display) {
		Screen *s = ScreenOfDisplay(the_display, 0);

		s->width = w;
		s->height = h;
		s->mwidth = w * 254 / 960;
		s->mheight = h * 254 / 960;
	}
	if (pointer_x >= w)
		pointer_x = w - 1;
	if (pointer_y >= h)
		pointer_y = h - 1;
	for (struct window *win = windows; win; win = win->next)
		if (win->mapped && win != &root) {
			structure_event(win, ConfigureNotify);
			expose(win);
		}
	if (mode_hook && the_display)
		mode_hook(the_display, w, h);
}

// Reads what the host's input service has and turns it into X events. With
// the lock held.
static void pump(void)
{
	struct nx2host_input_event evs[NX2HOST_INPUT_MAX];
	long n;

	do {
		n = nx2host_call(NX2HOST_INPUT, NX2HOST_INPUT_POLL, NULL, 0, evs, sizeof(evs));
		for (long i = 0; i < n; i++) {
			const struct nx2host_input_event *e = &evs[i];
			Time t = nx2x_time();

			switch (e->type) {
			case NX2_EV_KEY:
				key_event((KeySym)e->code, e->flags & 1, t);
				break;
			case NX2_EV_BUTTON:
				if (e->code < 1 || e->code > 7)
					break;
				pointer_x = e->x;
				pointer_y = e->y;
				if (e->flags & 1) {
					pointer_event(ButtonPress, e->code, t);
					if (e->code <= 5)
						buttons_held |= Button1Mask << (e->code - 1);
				} else {
					if (e->code <= 5)
						buttons_held &= ~(Button1Mask << (e->code - 1));
					pointer_event(ButtonRelease, e->code, t);
				}
				break;
			case NX2_EV_MOTION:
			case NX2_EV_RELATIVE:
				if (e->type == NX2_EV_MOTION) {
					pointer_x = e->x;
					pointer_y = e->y;
				} else {
					pointer_x += e->x;
					pointer_y += e->y;
				}
				pointer_event(MotionNotify, 0, t);
				break;
			case NX2_EV_MODE:
				mode_change(e->x, e->y);
				break;
			case NX2_EV_FOCUS: {
				struct window *w = window_of(focus);

				if (w)
					focus_event(w, e->flags & 1);
				break;
			}
			default:
				break;
			}
		}
	} while (n == NX2HOST_INPUT_MAX);
}

// ---------- the display ----------

EXPORT Display *XOpenDisplay(const char *name)
{
	struct _XDisplay *d;
	Screen *s;
	static int said;

	(void)name;
	LOCK();
	read_screen();
	d = calloc(1, sizeof(struct _XDisplay));
	s = calloc(1, sizeof(Screen));
	if (!d || !s) {
		free(d);
		free(s);
		UNLOCK();
		return NULL;
	}
	nx2x_keyboard_init();
	// A descriptor for ConnectionNumber(): programs poll or close it.
	d->fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
	d->proto_major_version = 11;
	d->proto_minor_version = 0;
	d->vendor = "Toontown-Rewritten-NX (unofficial)";
	d->resource_base = FIRST_ID;
	d->resource_mask = 0x1fffff;
	d->byte_order = LSBFirst;
	d->bitmap_unit = 32;
	d->bitmap_pad = 32;
	d->bitmap_bit_order = LSBFirst;
	d->nformats = 2;
	d->pixmap_format = formats;
	d->vnumber = 11;
	d->release = 12101007;
	d->max_request_size = 65535;
	d->display_name = ":0";
	d->default_screen = 0;
	d->nscreens = 1;
	d->screens = s;
	d->min_keycode = 8;
	d->max_keycode = 255;
	s->display = (Display *)d;
	s->root = ROOT_WINDOW;
	s->width = screen_w;
	s->height = screen_h;
	s->mwidth = screen_w * 254 / 960;   // as at 96 dots per inch
	s->mheight = screen_h * 254 / 960;
	s->ndepths = 2;
	s->depths = depths;
	s->root_depth = 24;
	s->root_visual = &visual;
	s->cmap = DEFAULT_COLORMAP;
	s->white_pixel = 0xffffff;
	s->black_pixel = 0;
	s->max_maps = s->min_maps = 1;
	s->backing_store = NotUseful;
	s->root_input_mask = 0;
	if (!the_display)
		the_display = (Display *)d;
	UNLOCK();
	if (!said) {
		said = 1;
		nx2x_log("libX11 (Toontown-Rewritten-NX shim): display :0, one screen %dx%d", screen_w, screen_h);
	}
	return (Display *)d;
}

EXPORT int XCloseDisplay(Display *dpy)
{
	struct _XDisplay *d = (struct _XDisplay *)dpy;

	LOCK();
	if (dpy == the_display) {
		nx2x_log("x11: display closed; %llu events made", (unsigned long long)events_made);
		the_display = NULL;
	}
	if (d->fd >= 0)
		close(d->fd);
	free(d->screens);
	free(d);
	UNLOCK();
	return 0;
}

EXPORT Display *XkbOpenDisplay(const char *name, int *event, int *error, int *major, int *minor, int *reason)
{
	Display *d = XOpenDisplay(name);

	if (event)
		*event = 0;
	if (error)
		*error = 0;
	if (major)
		*major = 1;
	if (minor)
		*minor = 0;
	if (reason)
		*reason = d ? XkbOD_Success : XkbOD_ConnectionRefused;
	return d;
}

EXPORT Status XInitThreads(void) { return True; }
EXPORT char *XDisplayString(Display *dpy) { return DisplayString(dpy); }
EXPORT Window XRootWindow(Display *dpy, int screen) { (void)dpy; (void)screen; return ROOT_WINDOW; }
EXPORT unsigned long XBlackPixel(Display *dpy, int screen) { (void)dpy; (void)screen; return 0; }
EXPORT VisualID XVisualIDFromVisual(Visual *v) { return v ? v->visualid : 0; }

EXPORT int (*XSynchronize(Display *dpy, Bool on))(Display *)
{
	(void)dpy;
	(void)on;
	return NULL;
}

EXPORT int XFree(void *data)
{
	free(data);
	return 1;
}

EXPORT int XFlush(Display *dpy) { (void)dpy; return 1; }
EXPORT int XNoOp(Display *dpy) { (void)dpy; return 1; }

EXPORT int XSync(Display *dpy, Bool discard)
{
	(void)dpy;
	LOCK();
	pump();
	if (discard) {
		q_len = 0;
		if (the_display)
			((_XPrivDisplay)the_display)->qlen = 0;
	}
	UNLOCK();
	return 1;
}

static XErrorHandler error_handler;
static XIOErrorHandler io_error_handler;

EXPORT XErrorHandler XSetErrorHandler(XErrorHandler h)
{
	XErrorHandler old = error_handler;

	// Kept, never called: no request here fails the way an X server's would.
	error_handler = h;
	return old;
}

EXPORT XIOErrorHandler XSetIOErrorHandler(XIOErrorHandler h)
{
	XIOErrorHandler old = io_error_handler;

	io_error_handler = h;
	return old;
}

EXPORT int XGetErrorText(Display *dpy, int code, char *buf, int len)
{
	(void)dpy;
	if (len > 0)
		snprintf(buf, (size_t)len, "X error %d", code);
	return 0;
}

EXPORT char *XGetDefault(Display *dpy, const char *program, const char *option)
{
	(void)dpy;
	(void)program;
	(void)option;
	return NULL;
}

EXPORT Bool XQueryExtension(Display *dpy, const char *name, int *opcode, int *event, int *error)
{
	(void)dpy;
	*opcode = *event = *error = 0;
	// GLX (glx.c), RANDR (libXrandr.so.2) and XKEYBOARD (keyboard.c) are
	// answered; nothing else (XInputExtension, XFree86-DGA...): programs
	// then use the core events.
	if (!strcmp(name, "GLX")) {
		*opcode = 128;
		return True;
	}
	if (!strcmp(name, "RANDR")) {
		*opcode = 129;
		*event = 89;
		return True;
	}
	if (!strcmp(name, "XKEYBOARD")) {
		*opcode = 130;
		*event = 85;
		return True;
	}
	return False;
}

// ---------- windows ----------
EXPORT Window XCreateWindow(Display *dpy, Window parent, int x, int y, unsigned w, unsigned h, unsigned border,
			    int depth, unsigned class, Visual *vis, unsigned long mask, XSetWindowAttributes *attrs)
{
	struct window *win = calloc(1, sizeof(*win));

	(void)dpy;
	(void)x;
	(void)y;
	(void)w;
	(void)h;
	(void)border;
	(void)depth;
	(void)vis;
	if (!win)
		return None;
	win->id = nx2x_new_id();
	win->parent = parent ? parent : ROOT_WINDOW;
	win->input_only = class == InputOnly;
	win->colormap = DEFAULT_COLORMAP;
	if (attrs && (mask & CWEventMask))
		win->mask = attrs->event_mask;
	if (attrs && (mask & CWColormap))
		win->colormap = attrs->colormap;
	if (attrs && (mask & CWCursor))
		win->cursor = attrs->cursor;
	LOCK();
	win->next = windows;
	windows = win;
	UNLOCK();
	nx2x_log("x11: window %#lx made (asked %ux%u; it fills the screen, %dx%d)", win->id, w, h, screen_w,
		 screen_h);
	return win->id;
}

EXPORT Window XCreateSimpleWindow(Display *dpy, Window parent, int x, int y, unsigned w, unsigned h,
				  unsigned border_width, unsigned long border, unsigned long background)
{
	(void)border;
	(void)background;
	return XCreateWindow(dpy, parent, x, y, w, h, border_width, 24, InputOutput, &visual, 0, NULL);
}

static void free_props(struct window *w)
{
	while (w->props) {
		struct property *p = w->props;

		w->props = p->next;
		free(p->data);
		free(p);
	}
}

EXPORT int XDestroyWindow(Display *dpy, Window id)
{
	struct window **pp, *w;

	(void)dpy;
	LOCK();
	for (pp = &windows; (w = *pp); pp = &w->next)
		if (w->id == id && w != &root) {
			structure_event(w, DestroyNotify);
			*pp = w->next;
			if (focus == id)
				focus = None;
			free_props(w);
			free(w);
			break;
		}
	UNLOCK();
	return 1;
}

EXPORT int XMapWindow(Display *dpy, Window id)
{
	struct window *w;

	(void)dpy;
	LOCK();
	w = window_of(id);
	if (w && !w->mapped && w != &root) {
		w->mapped = 1;
		// What a full-screen window manager gives: mapped, the screen's
		// size, shown, and the keyboard.
		structure_event(w, MapNotify);
		structure_event(w, ConfigureNotify);
		if (w->mask & VisibilityChangeMask) {
			XEvent ev;

			memset(&ev, 0, sizeof(ev));
			ev.type = VisibilityNotify;
			ev.xvisibility.window = w->id;
			ev.xvisibility.state = VisibilityUnobscured;
			enqueue(&ev);
		}
		expose(w);
		if (!cursor_told) {
			// X shows a pointer over a new window (the parent's cursor):
			// the host may draw its arrow until the program sets one
			// (issue #35).
			cursor_told = 1;
			tell_host_pointer();
		}
		if (w->parent == ROOT_WINDOW) {
			struct window *old = window_of(focus);

			if (old && old != w)
				focus_event(old, 0);
			focus = w->id;
			focus_event(w, 1);
		}
	}
	UNLOCK();
	return 1;
}

EXPORT int XUnmapWindow(Display *dpy, Window id)
{
	struct window *w;

	(void)dpy;
	LOCK();
	w = window_of(id);
	if (w && w->mapped && w != &root) {
		w->mapped = 0;
		structure_event(w, UnmapNotify);
	}
	UNLOCK();
	return 1;
}

EXPORT Status XWithdrawWindow(Display *dpy, Window id, int screen)
{
	(void)screen;
	XUnmapWindow(dpy, id);
	return 1;
}

EXPORT Status XIconifyWindow(Display *dpy, Window id, int screen)
{
	(void)dpy;
	(void)id;
	(void)screen;
	return 1;   // nothing to iconify to: the window stays
}

EXPORT int XRaiseWindow(Display *dpy, Window id) { (void)dpy; (void)id; return 1; }

static void refuse_geometry(Window id)
{
	struct window *w;

	LOCK();
	w = window_of(id);
	if (w && w->mapped && w != &root)
		structure_event(w, ConfigureNotify);   // still the screen's size
	UNLOCK();
}

EXPORT int XMoveWindow(Display *dpy, Window id, int x, int y)
{
	(void)dpy;
	(void)x;
	(void)y;
	refuse_geometry(id);
	return 1;
}

EXPORT int XResizeWindow(Display *dpy, Window id, unsigned w, unsigned h)
{
	(void)dpy;
	(void)w;
	(void)h;
	refuse_geometry(id);
	return 1;
}

EXPORT int XMoveResizeWindow(Display *dpy, Window id, int x, int y, unsigned w, unsigned h)
{
	(void)dpy;
	(void)x;
	(void)y;
	(void)w;
	(void)h;
	refuse_geometry(id);
	return 1;
}

EXPORT int XConfigureWindow(Display *dpy, Window id, unsigned mask, XWindowChanges *changes)
{
	(void)dpy;
	(void)changes;
	if (mask & (CWX | CWY | CWWidth | CWHeight))
		refuse_geometry(id);
	return 1;
}

EXPORT Status XReconfigureWMWindow(Display *dpy, Window id, int screen, unsigned mask, XWindowChanges *changes)
{
	(void)screen;
	return XConfigureWindow(dpy, id, mask, changes);
}

EXPORT int XReparentWindow(Display *dpy, Window id, Window parent, int x, int y)
{
	struct window *w;

	(void)dpy;
	(void)x;
	(void)y;
	LOCK();
	w = window_of(id);
	if (w && w != &root)
		w->parent = parent;
	UNLOCK();
	return 1;
}

EXPORT int XSelectInput(Display *dpy, Window id, long mask)
{
	struct window *w;

	(void)dpy;
	LOCK();
	w = window_of(id);
	if (w)
		w->mask = mask;
	UNLOCK();
	return 1;
}

EXPORT int XChangeWindowAttributes(Display *dpy, Window id, unsigned long mask, XSetWindowAttributes *attrs)
{
	struct window *w;

	(void)dpy;
	LOCK();
	w = window_of(id);
	if (w && attrs) {
		if (mask & CWEventMask)
			w->mask = attrs->event_mask;
		if (mask & CWColormap)
			w->colormap = attrs->colormap;
		if (mask & CWCursor)
			w->cursor = attrs->cursor;
	}
	UNLOCK();
	return 1;
}

EXPORT int XSetWindowBackground(Display *dpy, Window w, unsigned long p) { (void)dpy; (void)w; (void)p; return 1; }
EXPORT int XSetWindowBackgroundPixmap(Display *dpy, Window w, Pixmap p) { (void)dpy; (void)w; (void)p; return 1; }
EXPORT int XSetWindowBorder(Display *dpy, Window w, unsigned long p) { (void)dpy; (void)w; (void)p; return 1; }
EXPORT int XSetWindowBorderPixmap(Display *dpy, Window w, Pixmap p) { (void)dpy; (void)w; (void)p; return 1; }
EXPORT int XSetWindowBorderWidth(Display *dpy, Window w, unsigned n) { (void)dpy; (void)w; (void)n; return 1; }

EXPORT int XSetWindowColormap(Display *dpy, Window id, Colormap c)
{
	struct window *w;

	(void)dpy;
	LOCK();
	if ((w = window_of(id)))
		w->colormap = c;
	UNLOCK();
	return 1;
}

EXPORT Status XGetWindowAttributes(Display *dpy, Window id, XWindowAttributes *a)
{
	struct window *w;

	LOCK();
	w = window_of(id);
	if (!w) {
		UNLOCK();
		return 0;
	}
	memset(a, 0, sizeof(*a));
	a->width = screen_w;
	a->height = screen_h;
	a->depth = 24;
	a->visual = &visual;
	a->root = ROOT_WINDOW;
	a->class = w->input_only ? InputOnly : InputOutput;
	a->bit_gravity = ForgetGravity;
	a->win_gravity = NorthWestGravity;
	a->backing_store = NotUseful;
	a->colormap = w->colormap;
	a->map_installed = True;
	a->map_state = w->mapped ? IsViewable : IsUnmapped;
	a->all_event_masks = a->your_event_mask = w->mask;
	a->screen = dpy ? ScreenOfDisplay(dpy, 0) : NULL;
	UNLOCK();
	return 1;
}

EXPORT Status XGetGeometry(Display *dpy, Drawable d, Window *root_out, int *x, int *y, unsigned *w, unsigned *h,
			   unsigned *border, unsigned *depth)
{
	struct pixmap *p;
	Status ok = 1;

	(void)dpy;
	LOCK();
	*root_out = ROOT_WINDOW;
	*x = *y = 0;
	*border = 0;
	*depth = 24;
	if ((p = pixmap_of(d))) {
		*w = p->w;
		*h = p->h;
		*depth = p->depth;
	} else if (window_of(d)) {
		*w = (unsigned)screen_w;
		*h = (unsigned)screen_h;
	} else {
		ok = 0;
	}
	UNLOCK();
	return ok;
}

EXPORT Bool XTranslateCoordinates(Display *dpy, Window src, Window dst, int x, int y, int *dx, int *dy,
				  Window *child)
{
	(void)dpy;
	(void)src;
	(void)dst;
	// Every window is at 0, 0 of the screen.
	*dx = x;
	*dy = y;
	*child = None;
	return True;
}

EXPORT Status XQueryTree(Display *dpy, Window id, Window *root_out, Window *parent, Window **children,
			 unsigned *count)
{
	struct window *w;
	unsigned n = 0;

	(void)dpy;
	LOCK();
	w = window_of(id);
	*root_out = ROOT_WINDOW;
	*parent = w ? w->parent : None;
	*children = NULL;
	for (struct window *c = windows; c; c = c->next)
		n += c->parent == id;
	if (n && (*children = malloc(sizeof(Window) * n))) {
		n = 0;
		for (struct window *c = windows; c; c = c->next)
			if (c->parent == id)
				(*children)[n++] = c->id;
	} else {
		n = 0;
	}
	*count = n;
	UNLOCK();
	return w ? 1 : 0;
}

// ---------- properties ----------
static struct property *prop_of(struct window *w, Atom name)
{
	for (struct property *p = w ? w->props : NULL; p; p = p->next)
		if (p->name == name)
			return p;
	return NULL;
}

static size_t item_size(int format)
{
	// Xlib's rule: format 32 items are longs in memory.
	return format == 8 ? 1 : format == 16 ? sizeof(short) : sizeof(long);
}

EXPORT int XChangeProperty(Display *dpy, Window id, Atom name, Atom type, int format, int mode,
			   const unsigned char *data, int count)
{
	struct window *w;
	struct property *p;
	size_t sz = item_size(format), old;
	unsigned char *nd;

	(void)dpy;
	if (count < 0 || (format != 8 && format != 16 && format != 32))
		return 0;
	LOCK();
	w = window_of(id);
	if (!w) {
		UNLOCK();
		return 0;
	}
	p = prop_of(w, name);
	if (!p) {
		p = calloc(1, sizeof(*p));
		if (!p) {
			UNLOCK();
			return 0;
		}
		p->name = name;
		p->next = w->props;
		w->props = p;
		mode = PropModeReplace;
	}
	if (mode == PropModeReplace || p->format != format) {
		old = 0;
		p->count = 0;
	} else {
		old = p->count;
	}
	nd = realloc(p->data, (old + (size_t)count) * sz + 1);
	if (!nd) {
		UNLOCK();
		return 0;
	}
	if (mode == PropModePrepend && old) {
		memmove(nd + (size_t)count * sz, nd, old * sz);
		memcpy(nd, data, (size_t)count * sz);
	} else {
		memcpy(nd + old * sz, data, (size_t)count * sz);
	}
	nd[(old + (size_t)count) * sz] = 0;
	p->data = nd;
	p->count = old + (size_t)count;
	p->type = type;
	p->format = format;
	if (w->mask & PropertyChangeMask) {
		XEvent ev;

		memset(&ev, 0, sizeof(ev));
		ev.type = PropertyNotify;
		ev.xproperty.window = id;
		ev.xproperty.atom = name;
		ev.xproperty.time = nx2x_time();
		ev.xproperty.state = PropertyNewValue;
		enqueue(&ev);
	}
	UNLOCK();
	return 1;
}

EXPORT int XDeleteProperty(Display *dpy, Window id, Atom name)
{
	struct window *w;

	(void)dpy;
	LOCK();
	w = window_of(id);
	for (struct property **pp = w ? &w->props : NULL, *p; pp && (p = *pp); pp = &p->next)
		if (p->name == name) {
			*pp = p->next;
			free(p->data);
			free(p);
			break;
		}
	UNLOCK();
	return 1;
}

EXPORT int XGetWindowProperty(Display *dpy, Window id, Atom name, long offset, long length, Bool del, Atom req_type,
			      Atom *type, int *format, unsigned long *count, unsigned long *after,
			      unsigned char **data)
{
	struct window *w;
	struct property *p;
	size_t sz, start, n;

	(void)dpy;
	*type = None;
	*format = 0;
	*count = *after = 0;
	*data = NULL;
	LOCK();
	w = window_of(id);
	p = prop_of(w, name);
	if (!p) {
		UNLOCK();
		return Success;
	}
	*type = p->type;
	*format = p->format;
	if (req_type != AnyPropertyType && req_type != p->type) {
		*after = p->count * (size_t)p->format / 8;
		UNLOCK();
		return Success;
	}
	sz = item_size(p->format);
	// offset and length are in 32-bit units of the property's bytes.
	start = (size_t)offset * 4 / ((size_t)p->format / 8);
	if (start > p->count) {
		UNLOCK();
		return BadValue;
	}
	n = (size_t)length * 4 / ((size_t)p->format / 8);
	if (n > p->count - start)
		n = p->count - start;
	*data = malloc(n * sz + 1);
	if (*data) {
		memcpy(*data, p->data + start * sz, n * sz);
		(*data)[n * sz] = 0;
	}
	*count = n;
	*after = (p->count - start - n) * (size_t)p->format / 8;
	UNLOCK();
	if (del && !*after)
		XDeleteProperty(dpy, id, name);
	return Success;
}

// ---------- the WM's part: kept as properties, otherwise nothing to do ----------
EXPORT XClassHint *XAllocClassHint(void) { return calloc(1, sizeof(XClassHint)); }
EXPORT XSizeHints *XAllocSizeHints(void) { return calloc(1, sizeof(XSizeHints)); }
EXPORT XWMHints *XAllocWMHints(void) { return calloc(1, sizeof(XWMHints)); }

EXPORT int XStoreName(Display *dpy, Window w, const char *name)
{
	if (name) {
		XChangeProperty(dpy, w, XA_WM_NAME, XA_STRING, 8, PropModeReplace, (const unsigned char *)name,
				(int)strlen(name));
		nx2x_log("x11: window %#lx is called \"%s\"", w, name);
	}
	return 1;
}

EXPORT int XSetIconName(Display *dpy, Window w, const char *name)
{
	if (name)
		XChangeProperty(dpy, w, XA_WM_ICON_NAME, XA_STRING, 8, PropModeReplace, (const unsigned char *)name,
				(int)strlen(name));
	return 1;
}

EXPORT int XSetClassHint(Display *dpy, Window w, XClassHint *hint)
{
	(void)dpy;
	(void)w;
	(void)hint;
	return 1;
}

EXPORT int XSetWMHints(Display *dpy, Window w, XWMHints *hints) { (void)dpy; (void)w; (void)hints; return 1; }
EXPORT void XSetWMNormalHints(Display *dpy, Window w, XSizeHints *hints) { (void)dpy; (void)w; (void)hints; }
EXPORT int XSetTransientForHint(Display *dpy, Window w, Window p) { (void)dpy; (void)w; (void)p; return 1; }
EXPORT int XSetCommand(Display *dpy, Window w, char **argv, int argc) { (void)dpy; (void)w; (void)argv; (void)argc; return 1; }
EXPORT void XSetWMClientMachine(Display *dpy, Window w, XTextProperty *t) { (void)dpy; (void)w; (void)t; }

EXPORT Status XSetWMProtocols(Display *dpy, Window w, Atom *protocols, int count)
{
	Atom wm_protocols = XInternAtom(dpy, "WM_PROTOCOLS", False);

	return XChangeProperty(dpy, w, wm_protocols, XA_ATOM, 32, PropModeReplace, (unsigned char *)protocols, count);
}

EXPORT void XSetWMProperties(Display *dpy, Window w, XTextProperty *name, XTextProperty *icon, char **argv, int argc,
			     XSizeHints *normal, XWMHints *wm, XClassHint *cls)
{
	(void)icon;
	(void)argv;
	(void)argc;
	(void)normal;
	(void)wm;
	(void)cls;
	if (name && name->value && name->format == 8)
		XChangeProperty(dpy, w, XA_WM_NAME, name->encoding, 8, PropModeReplace, name->value,
				(int)name->nitems);
}

EXPORT Status XSetWMColormapWindows(Display *dpy, Window w, Window *list, int n)
{
	(void)dpy;
	(void)w;
	(void)list;
	(void)n;
	return 1;
}

EXPORT Status XGetWMColormapWindows(Display *dpy, Window w, Window **list, int *n)
{
	(void)dpy;
	(void)w;
	*list = NULL;
	*n = 0;
	return 0;
}

EXPORT Status XStringListToTextProperty(char **list, int count, XTextProperty *out)
{
	size_t len = 0;
	char *buf, *p;

	for (int i = 0; i < count; i++)
		len += strlen(list[i]) + 1;
	buf = malloc(len ? len : 1);
	if (!buf)
		return 0;
	p = buf;
	for (int i = 0; i < count; i++) {
		size_t n = strlen(list[i]);

		memcpy(p, list[i], n + 1);
		p += n + 1;
	}
	out->value = (unsigned char *)buf;
	out->encoding = XA_STRING;
	out->format = 8;
	out->nitems = len ? len - 1 : 0;
	return 1;
}

EXPORT void XFreeStringList(char **list)
{
	if (list) {
		free(list[0]);
		free(list);
	}
}

// ---------- events ----------
EXPORT int XPending(Display *dpy)
{
	int n;

	(void)dpy;
	LOCK();
	pump();
	n = q_len;
	UNLOCK();
	return n;
}

EXPORT int XEventsQueued(Display *dpy, int mode)
{
	int n;

	(void)dpy;
	LOCK();
	if (mode != QueuedAlready)
		pump();
	n = q_len;
	UNLOCK();
	return n;
}

static void nap(void)
{
	struct timespec ts = { 0, 2000000 };   // 2 ms: input is polled at 120 Hz on the console

	nanosleep(&ts, NULL);
}

EXPORT int XNextEvent(Display *dpy, XEvent *ev)
{
	(void)dpy;
	for (;;) {
		LOCK();
		pump();
		if (q_len) {
			dequeue_at(0, ev);
			UNLOCK();
			return 0;
		}
		UNLOCK();
		nap();
	}
}

EXPORT int XPeekEvent(Display *dpy, XEvent *ev)
{
	(void)dpy;
	for (;;) {
		LOCK();
		pump();
		if (q_len) {
			*ev = queue[q_head];
			UNLOCK();
			return 0;
		}
		UNLOCK();
		nap();
	}
}

EXPORT Bool XCheckIfEvent(Display *dpy, XEvent *ev, Bool (*pred)(Display *, XEvent *, XPointer), XPointer arg)
{
	LOCK();
	pump();
	for (int i = 0; i < q_len; i++) {
		XEvent *e = &queue[(q_head + i) % QUEUE];

		if (pred(dpy, e, arg)) {
			dequeue_at(i, ev);
			UNLOCK();
			return True;
		}
	}
	UNLOCK();
	return False;
}

EXPORT int XIfEvent(Display *dpy, XEvent *ev, Bool (*pred)(Display *, XEvent *, XPointer), XPointer arg)
{
	while (!XCheckIfEvent(dpy, ev, pred, arg))
		nap();
	return 0;
}

static long mask_of(int type)
{
	switch (type) {
	case KeyPress: return KeyPressMask;
	case KeyRelease: return KeyReleaseMask;
	case ButtonPress: return ButtonPressMask;
	case ButtonRelease: return ButtonReleaseMask;
	case MotionNotify: return PointerMotionMask | ButtonMotionMask;
	case FocusIn:
	case FocusOut: return FocusChangeMask;
	case Expose: return ExposureMask;
	case VisibilityNotify: return VisibilityChangeMask;
	case MapNotify:
	case UnmapNotify:
	case ConfigureNotify:
	case DestroyNotify: return StructureNotifyMask;
	case PropertyNotify: return PropertyChangeMask;
	default: return 0;
	}
}

static Bool check(Display *dpy, XEvent *ev, Window w, long mask, int type)
{
	(void)dpy;
	LOCK();
	pump();
	for (int i = 0; i < q_len; i++) {
		XEvent *e = &queue[(q_head + i) % QUEUE];

		if ((w == None || e->xany.window == w) && (type < 0 || e->type == type) &&
		    (mask < 0 || (mask_of(e->type) & mask))) {
			dequeue_at(i, ev);
			UNLOCK();
			return True;
		}
	}
	UNLOCK();
	return False;
}

EXPORT Bool XCheckWindowEvent(Display *dpy, Window w, long mask, XEvent *ev) { return check(dpy, ev, w, mask, -1); }
EXPORT Bool XCheckMaskEvent(Display *dpy, long mask, XEvent *ev) { return check(dpy, ev, None, mask, -1); }
EXPORT Bool XCheckTypedEvent(Display *dpy, int type, XEvent *ev) { return check(dpy, ev, None, -1, type); }
EXPORT Bool XCheckTypedWindowEvent(Display *dpy, Window w, int type, XEvent *ev) { return check(dpy, ev, w, -1, type); }

EXPORT int XWindowEvent(Display *dpy, Window w, long mask, XEvent *ev)
{
	while (!check(dpy, ev, w, mask, -1))
		nap();
	return 0;
}

EXPORT int XMaskEvent(Display *dpy, long mask, XEvent *ev)
{
	while (!check(dpy, ev, None, mask, -1))
		nap();
	return 0;
}

EXPORT int XPutBackEvent(Display *dpy, XEvent *ev)
{
	(void)dpy;
	LOCK();
	if (q_len < QUEUE) {
		q_head = (q_head + QUEUE - 1) % QUEUE;
		queue[q_head] = *ev;
		q_len++;
		if (the_display)
			((_XPrivDisplay)the_display)->qlen = q_len;
	}
	UNLOCK();
	return 0;
}

EXPORT Status XSendEvent(Display *dpy, Window w, Bool propagate, long mask, XEvent *ev)
{
	XEvent copy;

	(void)propagate;
	(void)mask;
	// To the root: requests to a window manager (_NET_WM_STATE...), which
	// the full-screen arrangement already answers. To a window: delivered.
	if (w == ROOT_WINDOW || w == PointerWindow || w == InputFocus)
		return 1;
	copy = *ev;
	copy.xany.send_event = True;
	copy.xany.display = dpy;
	LOCK();
	if (window_of(w))
		enqueue(&copy);
	UNLOCK();
	return 1;
}

EXPORT Bool XFilterEvent(XEvent *ev, Window w)
{
	(void)ev;
	(void)w;
	return False;   // no input method takes events here
}

EXPORT Bool XGetEventData(Display *dpy, XGenericEventCookie *cookie)
{
	(void)dpy;
	(void)cookie;
	return False;
}

EXPORT void XFreeEventData(Display *dpy, XGenericEventCookie *cookie)
{
	(void)dpy;
	(void)cookie;
}

// ---------- pointer, focus, grabs ----------
EXPORT Bool XQueryPointer(Display *dpy, Window w, Window *root_out, Window *child, int *rx, int *ry, int *wx, int *wy,
			  unsigned *mask)
{
	(void)dpy;
	(void)w;
	LOCK();
	pump();
	*root_out = ROOT_WINDOW;
	*child = None;
	*rx = *wx = pointer_x;
	*ry = *wy = pointer_y;
	*mask = buttons_held | modifiers_held;
	UNLOCK();
	return True;
}

EXPORT int XWarpPointer(Display *dpy, Window src, Window dst, int sx, int sy, unsigned sw, unsigned sh, int dx, int dy)
{
	(void)dpy;
	(void)src;
	(void)sx;
	(void)sy;
	(void)sw;
	(void)sh;
	LOCK();
	if (dst == None) {
		pointer_x += dx;
		pointer_y += dy;
	} else {
		pointer_x = dx;
		pointer_y = dy;
	}
	if (pointer_x < 0)
		pointer_x = 0;
	if (pointer_y < 0)
		pointer_y = 0;
	if (pointer_x >= screen_w)
		pointer_x = screen_w - 1;
	if (pointer_y >= screen_h)
		pointer_y = screen_h - 1;
	tell_host_pointer();
	pointer_event(MotionNotify, 0, nx2x_time());
	UNLOCK();
	return 1;
}

EXPORT int XGrabPointer(Display *dpy, Window w, Bool owner, unsigned mask, int pm, int km, Window confine, Cursor c,
			Time t)
{
	(void)dpy;
	(void)w;
	(void)owner;
	(void)mask;
	(void)pm;
	(void)km;
	(void)confine;
	(void)c;
	(void)t;
	return GrabSuccess;   // the pointer never leaves the one window
}

EXPORT int XUngrabPointer(Display *dpy, Time t) { (void)dpy; (void)t; return 1; }

EXPORT int XGrabKeyboard(Display *dpy, Window w, Bool owner, int pm, int km, Time t)
{
	(void)dpy;
	(void)w;
	(void)owner;
	(void)pm;
	(void)km;
	(void)t;
	return GrabSuccess;
}

EXPORT int XUngrabKeyboard(Display *dpy, Time t) { (void)dpy; (void)t; return 1; }
EXPORT int XGrabServer(Display *dpy) { (void)dpy; return 1; }
EXPORT int XUngrabServer(Display *dpy) { (void)dpy; return 1; }

EXPORT int XGetInputFocus(Display *dpy, Window *w, int *revert)
{
	(void)dpy;
	LOCK();
	*w = focus ? focus : PointerRoot;
	UNLOCK();
	*revert = RevertToParent;
	return 1;
}

EXPORT int XSetInputFocus(Display *dpy, Window w, int revert, Time t)
{
	struct window *win;

	(void)dpy;
	(void)revert;
	(void)t;
	LOCK();
	win = window_of(w);
	if (win && win != &root && focus != w) {
		struct window *old = window_of(focus);

		if (old)
			focus_event(old, 0);
		focus = w;
		focus_event(win, 1);
	}
	UNLOCK();
	return 1;
}

// ---------- pixmaps, cursors ----------
static Pixmap new_pixmap(unsigned w, unsigned h, unsigned depth, int blank)
{
	struct pixmap *p = calloc(1, sizeof(*p));

	if (!p)
		return None;
	p->id = nx2x_new_id();
	p->w = w;
	p->h = h;
	p->depth = depth;
	p->blank = blank;
	LOCK();
	p->next = pixmaps;
	pixmaps = p;
	UNLOCK();
	return p->id;
}

EXPORT Pixmap XCreatePixmap(Display *dpy, Drawable d, unsigned w, unsigned h, unsigned depth)
{
	(void)dpy;
	(void)d;
	return new_pixmap(w, h, depth, 0);
}

EXPORT Pixmap XCreateBitmapFromData(Display *dpy, Drawable d, const char *data, unsigned w, unsigned h)
{
	size_t bytes = (size_t)(w + 7) / 8 * h;
	int blank = 1;

	(void)dpy;
	(void)d;
	for (size_t i = 0; i < bytes && blank; i++)
		blank = data[i] == 0;
	return new_pixmap(w, h, 1, blank);
}

EXPORT int XFreePixmap(Display *dpy, Pixmap id)
{
	(void)dpy;
	LOCK();
	for (struct pixmap **pp = &pixmaps, *p; (p = *pp); pp = &p->next)
		if (p->id == id) {
			*pp = p->next;
			free(p);
			break;
		}
	UNLOCK();
	return 1;
}

// With the lock held: the image the host draws at the pointer (issue #35).
static void tell_host_cursor(const struct cursor *k)
{
	struct nx2host_cursor_image head = { sizeof(head), 0, 0, 0, 0 };
	size_t n = 0;
	unsigned char *msg;

	if (k && k->pixels) {
		head.width = (uint32_t)k->w;
		head.height = (uint32_t)k->h;
		head.hot_x = k->hot_x;
		head.hot_y = k->hot_y;
		n = (size_t)k->w * (size_t)k->h * 4;
	}
	msg = malloc(sizeof(head) + n);
	if (!msg)
		return;
	memcpy(msg, &head, sizeof(head));
	if (n)
		memcpy(msg + sizeof(head), k->pixels, n);
	nx2host_call(NX2HOST_INPUT, NX2HOST_INPUT_CURSOR, msg, sizeof(head) + n, NULL, 0);
	free(msg);
}

static Cursor new_cursor(int invisible)
{
	struct cursor *c = calloc(1, sizeof(*c));

	if (!c)
		return None;
	c->id = nx2x_new_id();
	c->invisible = invisible;
	LOCK();
	c->next = cursors;
	cursors = c;
	UNLOCK();
	return c->id;
}

EXPORT Cursor XCreatePixmapCursor(Display *dpy, Pixmap source, Pixmap mask, XColor *fg, XColor *bg, unsigned x,
				  unsigned y)
{
	struct pixmap *m;
	int invisible;

	(void)dpy;
	(void)source;
	(void)fg;
	(void)bg;
	(void)x;
	(void)y;
	LOCK();
	// A cursor whose mask is all zeroes is how X programs hide the pointer.
	m = pixmap_of(mask ? mask : source);
	invisible = m && m->blank;
	UNLOCK();
	return new_cursor(invisible);
}

EXPORT Cursor XCreateGlyphCursor(Display *dpy, Font sf, Font mf, unsigned sc, unsigned mc, XColor const *fg,
				 XColor const *bg)
{
	(void)dpy;
	(void)sf;
	(void)mf;
	(void)sc;
	(void)mc;
	(void)fg;
	(void)bg;
	return new_cursor(0);
}

EXPORT Cursor XCreateFontCursor(Display *dpy, unsigned shape)
{
	(void)dpy;
	(void)shape;
	return new_cursor(0);
}

// For libXcursor.so.2 (an image cursor: visible).
EXPORT Cursor nx2x_new_cursor(int invisible)
{
	return new_cursor(invisible);
}

// For libXcursor.so.2: an image cursor, its ARGB pixels (premultiplied)
// kept for the host to draw (issue #35); larger than NX2HOST_CURSOR_MAX: the
// top left part. Fully transparent: the program hides the pointer.
EXPORT Cursor nx2x_new_image_cursor(int w, int h, int hot_x, int hot_y, const uint32_t *argb)
{
	int invisible = 1, cw = w < NX2HOST_CURSOR_MAX ? w : NX2HOST_CURSOR_MAX,
	    ch = h < NX2HOST_CURSOR_MAX ? h : NX2HOST_CURSOR_MAX;
	uint32_t *px = NULL;
	Cursor id;

	for (int i = 0; argb && i < w * h && invisible; i++)
		invisible = (argb[i] >> 24) == 0;
	if (argb && cw > 0 && ch > 0 && !invisible && (px = malloc((size_t)cw * (size_t)ch * 4)))
		for (int y = 0; y < ch; y++)
			memcpy(px + (size_t)y * (size_t)cw, argb + (size_t)y * (size_t)w, (size_t)cw * 4);
	id = new_cursor(invisible);
	LOCK();
	for (struct cursor *c = cursors; c; c = c->next)
		if (c->id == id) {
			c->pixels = px;
			c->w = cw;
			c->h = ch;
			c->hot_x = hot_x < cw ? hot_x : cw - 1;
			c->hot_y = hot_y < ch ? hot_y : ch - 1;
			px = NULL;
		}
	UNLOCK();
	free(px);
	return id;
}

EXPORT int XFreeCursor(Display *dpy, Cursor id)
{
	(void)dpy;
	LOCK();
	for (struct cursor **pp = &cursors, *c; (c = *pp); pp = &c->next)
		if (c->id == id) {
			*pp = c->next;
			free(c->pixels);
			free(c);
			break;
		}
	UNLOCK();
	return 1;
}

EXPORT Status XQueryBestCursor(Display *dpy, Drawable d, unsigned w, unsigned h, unsigned *rw, unsigned *rh)
{
	(void)dpy;
	(void)d;
	*rw = w > 64 ? 64 : w;
	*rh = h > 64 ? 64 : h;
	return 1;
}

EXPORT int XDefineCursor(Display *dpy, Window id, Cursor c)
{
	struct window *w;
	int shown = 1;

	(void)dpy;
	LOCK();
	w = window_of(id);
	if (w)
		w->cursor = c;
	for (struct cursor *k = cursors; k; k = k->next)
		if (k->id == c) {
			shown = !k->invisible;
			if (c != cursor_sent)
				tell_host_cursor(k);
			cursor_sent = c;
		}
	if (c == None && cursor_sent != None) {
		// The parent's cursor: the host's own arrow.
		tell_host_cursor(NULL);
		cursor_sent = None;
	}
	if (shown != cursor_shown || !cursor_told) {
		cursor_shown = shown;
		cursor_told = 1;
		tell_host_pointer();
	}
	UNLOCK();
	return 1;
}

EXPORT int XUndefineCursor(Display *dpy, Window id)
{
	return XDefineCursor(dpy, id, None);
}

// ---------- colours ----------
EXPORT Colormap XCreateColormap(Display *dpy, Window w, Visual *v, int alloc)
{
	(void)dpy;
	(void)w;
	(void)v;
	(void)alloc;
	return nx2x_new_id();
}

EXPORT int XFreeColormap(Display *dpy, Colormap c) { (void)dpy; (void)c; return 1; }

static unsigned long pixel_of(const XColor *c)
{
	return ((unsigned long)(c->red >> 8) << 16) | ((unsigned long)(c->green >> 8) << 8) | (c->blue >> 8);
}

EXPORT Status XAllocColor(Display *dpy, Colormap cmap, XColor *c)
{
	(void)dpy;
	(void)cmap;
	// TrueColor: the pixel is the colour.
	c->pixel = pixel_of(c);
	return 1;
}

EXPORT Status XQueryColors(Display *dpy, Colormap cmap, XColor *colors, int n)
{
	(void)dpy;
	(void)cmap;
	for (int i = 0; i < n; i++) {
		colors[i].red = (unsigned short)(((colors[i].pixel >> 16) & 0xff) * 257);
		colors[i].green = (unsigned short)(((colors[i].pixel >> 8) & 0xff) * 257);
		colors[i].blue = (unsigned short)((colors[i].pixel & 0xff) * 257);
		colors[i].flags = DoRed | DoGreen | DoBlue;
	}
	return 1;
}

EXPORT int XFreeColors(Display *dpy, Colormap cmap, unsigned long *pixels, int n, unsigned long planes)
{
	(void)dpy;
	(void)cmap;
	(void)pixels;
	(void)n;
	(void)planes;
	return 1;
}

EXPORT Status XParseColor(Display *dpy, Colormap cmap, const char *spec, XColor *c)
{
	static const struct {
		const char *name;
		unsigned rgb;
	} names[] = { { "black", 0x000000 }, { "white", 0xffffff }, { "red", 0xff0000 }, { "green", 0x00ff00 },
		      { "blue", 0x0000ff }, { "gray", 0xbebebe }, { "grey", 0xbebebe }, { "yellow", 0xffff00 } };
	unsigned rgb = 0;
	int found = 0;

	(void)dpy;
	(void)cmap;
	if (spec[0] == '#' && strlen(spec) == 7) {
		char *end;

		rgb = (unsigned)strtoul(spec + 1, &end, 16);
		found = !*end;
	}
	for (size_t i = 0; !found && i < sizeof(names) / sizeof(names[0]); i++)
		if (!strcasecmp(spec, names[i].name)) {
			rgb = names[i].rgb;
			found = 1;
		}
	if (!found)
		return 0;
	c->red = (unsigned short)(((rgb >> 16) & 0xff) * 257);
	c->green = (unsigned short)(((rgb >> 8) & 0xff) * 257);
	c->blue = (unsigned short)((rgb & 0xff) * 257);
	c->flags = DoRed | DoGreen | DoBlue;
	c->pixel = pixel_of(c);
	return 1;
}

EXPORT Status XLookupColor(Display *dpy, Colormap cmap, const char *name, XColor *exact, XColor *screen)
{
	if (!XParseColor(dpy, cmap, name, exact))
		return 0;
	*screen = *exact;
	return 1;
}

EXPORT Status XAllocNamedColor(Display *dpy, Colormap cmap, const char *name, XColor *screen, XColor *exact)
{
	return XLookupColor(dpy, cmap, name, exact, screen);
}

// ---------- visuals ----------
EXPORT XVisualInfo *XGetVisualInfo(Display *dpy, long mask, XVisualInfo *tmpl, int *n)
{
	XVisualInfo *vi;

	*n = 0;
	if ((mask & VisualIDMask) && tmpl->visualid != VISUAL_ID)
		return NULL;
	if ((mask & VisualScreenMask) && tmpl->screen != 0)
		return NULL;
	if ((mask & VisualDepthMask) && tmpl->depth != 24)
		return NULL;
	if ((mask & VisualClassMask) && tmpl->class != TrueColor)
		return NULL;
	vi = calloc(1, sizeof(*vi));
	if (!vi)
		return NULL;
	vi->visual = dpy ? DefaultVisual(dpy, 0) : &visual;
	vi->visualid = VISUAL_ID;
	vi->screen = 0;
	vi->depth = 24;
	vi->class = TrueColor;
	vi->red_mask = 0xff0000;
	vi->green_mask = 0x00ff00;
	vi->blue_mask = 0x0000ff;
	vi->colormap_size = 256;
	vi->bits_per_rgb = 8;
	*n = 1;
	return vi;
}

// ---------- screen saver, bell, hosts ----------
EXPORT int XForceScreenSaver(Display *dpy, int mode) { (void)dpy; (void)mode; return 1; }
EXPORT int XResetScreenSaver(Display *dpy) { (void)dpy; return 1; }
EXPORT int XBell(Display *dpy, int percent) { (void)dpy; (void)percent; return 1; }

EXPORT XHostAddress *XListHosts(Display *dpy, int *n, Bool *enabled)
{
	(void)dpy;
	*n = 0;
	*enabled = False;
	return NULL;
}

// ---------- selections (no clipboard here) ----------
EXPORT int XSetSelectionOwner(Display *dpy, Atom sel, Window owner, Time t)
{
	(void)dpy;
	(void)sel;
	(void)owner;
	(void)t;
	return 1;
}

EXPORT int XConvertSelection(Display *dpy, Atom sel, Atom target, Atom prop, Window requestor, Time t)
{
	XEvent ev;

	(void)prop;
	// No owner: X's answer is a SelectionNotify with no property.
	memset(&ev, 0, sizeof(ev));
	ev.type = SelectionNotify;
	ev.xselection.display = dpy;
	ev.xselection.requestor = requestor;
	ev.xselection.selection = sel;
	ev.xselection.target = target;
	ev.xselection.property = None;
	ev.xselection.time = t;
	LOCK();
	enqueue(&ev);
	UNLOCK();
	return 1;
}
