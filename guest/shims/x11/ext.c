// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the X extension libraries the engine opens at run
// time (docs/recon/engine-91bff107.md §3: libXcursor, libXi, libXrandr) and
// the ones Box64's wrappers of those need beside them (libXext, libXrender,
// libXfixes, libxcb, libXau, libXdmcp: wrapped*.c's NEEDED_LIBS). Built once
// per library with -DNX2_LIB_<name>; each links against our libX11.so.6.
//
//   libXrandr.so.2  the console's modes (1920x1080 and 1280x720, 60 Hz; the
//                   one in use first), and RRScreenChangeNotify when the
//                   screen changes size (dock, undock) for programs that
//                   selected it. Setting a mode is refused (the host picks
//                   it: ADR 0017), as a server that cannot would.
//   libXcursor.so.1 image cursors are visible cursors (shown by the host's
//                   pointer; their pixels are not drawn yet: docs/display-audio-input.md)
//   libXi.so.6      no XInput: the core events carry everything
//   the rest        nothing a program calls; present so Box64 loads
#include "x11int.h"
#include <stdlib.h>
#include <string.h>

#if defined(NX2_LIB_XRANDR)
#include <X11/extensions/Xrandr.h>
#include <stdio.h>
#include <time.h>

static Time rr_time(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (Time)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

#define RR_EVENT_BASE 89   // XQueryExtension("RANDR") in x11.c
EXPORT void nx2x_set_mode_hook(nx2x_mode_hook hook);
void nx2x_screen_size_public(int *w, int *h);

static XRRScreenSize sizes[2];
static short rates[1] = { 60 };
static Window selected;
static int selected_mask;

static int fill_sizes(void)
{
	int w, h, n = 0;

	nx2x_screen_size_public(&w, &h);
	sizes[n].width = w;
	sizes[n].height = h;
	sizes[n].mwidth = w * 254 / 960;
	sizes[n].mheight = h * 254 / 960;
	n++;
	// The other of the console's two render sizes (handheld and TV both
	// show either, scaled).
	{
		int ow = w == 1920 ? 1280 : 1920, oh = w == 1920 ? 720 : 1080;

		sizes[n].width = ow;
		sizes[n].height = oh;
		sizes[n].mwidth = ow * 254 / 960;
		sizes[n].mheight = oh * 254 / 960;
		n++;
	}
	return n;
}

EXPORT Bool XRRQueryExtension(Display *dpy, int *event_base, int *error_base)
{
	(void)dpy;
	*event_base = RR_EVENT_BASE;
	*error_base = 0;
	return True;
}

EXPORT Status XRRQueryVersion(Display *dpy, int *major, int *minor)
{
	(void)dpy;
	*major = 1;
	*minor = 2;
	return 1;
}

EXPORT XRRScreenSize *XRRSizes(Display *dpy, int screen, int *n)
{
	(void)dpy;
	(void)screen;
	*n = fill_sizes();
	return sizes;
}

EXPORT short *XRRRates(Display *dpy, int screen, int size, int *n)
{
	(void)dpy;
	(void)screen;
	(void)size;
	*n = 1;
	return rates;
}

struct _XRRScreenConfiguration {
	int unused;
};

EXPORT XRRScreenConfiguration *XRRGetScreenInfo(Display *dpy, Window w)
{
	(void)dpy;
	(void)w;
	return calloc(1, sizeof(XRRScreenConfiguration));
}

EXPORT void XRRFreeScreenConfigInfo(XRRScreenConfiguration *c) { free(c); }

EXPORT SizeID XRRConfigCurrentConfiguration(XRRScreenConfiguration *c, Rotation *rotation)
{
	(void)c;
	*rotation = RR_Rotate_0;
	return 0;
}

EXPORT XRRScreenSize *XRRConfigSizes(XRRScreenConfiguration *c, int *n)
{
	(void)c;
	*n = fill_sizes();
	return sizes;
}

EXPORT short *XRRConfigRates(XRRScreenConfiguration *c, int size, int *n)
{
	(void)c;
	(void)size;
	*n = 1;
	return rates;
}

EXPORT short XRRConfigCurrentRate(XRRScreenConfiguration *c)
{
	(void)c;
	return 60;
}

EXPORT Rotation XRRConfigRotations(XRRScreenConfiguration *c, Rotation *current)
{
	(void)c;
	*current = RR_Rotate_0;
	return RR_Rotate_0;
}

EXPORT Status XRRSetScreenConfig(Display *dpy, XRRScreenConfiguration *c, Drawable d, int size, Rotation r, Time t)
{
	(void)dpy;
	(void)c;
	(void)d;
	(void)r;
	(void)t;
	static int said;

	if (size == 0)
		return Success;   // the mode in use
	if (!said) {
		said = 1;
		fprintf(stderr, "x11: XRRSetScreenConfig to another size is refused (the host chooses the mode)\n");
	}
	return BadMatch;
}

EXPORT Status XRRSetScreenConfigAndRate(Display *dpy, XRRScreenConfiguration *c, Drawable d, int size, Rotation r,
					short rate, Time t)
{
	(void)rate;
	return XRRSetScreenConfig(dpy, c, d, size, r, t);
}

EXPORT int XRRRootToScreen(Display *dpy, Window root) { (void)dpy; (void)root; return 0; }

static void on_mode(Display *dpy, int w, int h)
{
	XRRScreenChangeNotifyEvent ev;

	if (!selected || !(selected_mask & RRScreenChangeNotifyMask))
		return;
	memset(&ev, 0, sizeof(ev));
	ev.type = RR_EVENT_BASE + RRScreenChangeNotify;
	ev.display = dpy;
	ev.window = selected;
	ev.root = ROOT_WINDOW;
	ev.timestamp = ev.config_timestamp = rr_time();
	ev.rotation = RR_Rotate_0;
	ev.width = w;
	ev.height = h;
	ev.mwidth = w * 254 / 960;
	ev.mheight = h * 254 / 960;
	XPutBackEvent(dpy, (XEvent *)&ev);
}

EXPORT void XRRSelectInput(Display *dpy, Window w, int mask)
{
	(void)dpy;
	selected = w;
	selected_mask = mask;
	nx2x_set_mode_hook(on_mode);
}

EXPORT int XRRUpdateConfiguration(XEvent *ev)
{
	(void)ev;
	return 1;
}

// RandR 1.2: one output, one CRTC, the modes above.
EXPORT XRRScreenResources *XRRGetScreenResourcesCurrent(Display *dpy, Window w)
{
	XRRScreenResources *r = calloc(1, sizeof(*r) + sizeof(RRCrtc) + sizeof(RROutput) + 2 * sizeof(XRRModeInfo));
	int n = fill_sizes();

	(void)dpy;
	(void)w;
	if (!r)
		return NULL;
	r->ncrtc = 1;
	r->crtcs = (RRCrtc *)(r + 1);
	r->crtcs[0] = 0x50;
	r->noutput = 1;
	r->outputs = (RROutput *)(r->crtcs + 1);
	r->outputs[0] = 0x51;
	r->nmode = n;
	r->modes = (XRRModeInfo *)(r->outputs + 1);
	for (int i = 0; i < n; i++) {
		r->modes[i].id = (RRMode)(0x60 + i);
		r->modes[i].width = (unsigned)sizes[i].width;
		r->modes[i].height = (unsigned)sizes[i].height;
		r->modes[i].hTotal = (unsigned)sizes[i].width;
		r->modes[i].vTotal = (unsigned)sizes[i].height;
		r->modes[i].dotClock = (unsigned long)sizes[i].width * (unsigned long)sizes[i].height * 60;
	}
	return r;
}

EXPORT XRRScreenResources *XRRGetScreenResources(Display *dpy, Window w)
{
	return XRRGetScreenResourcesCurrent(dpy, w);
}

EXPORT void XRRFreeScreenResources(XRRScreenResources *r) { free(r); }

EXPORT XRRCrtcInfo *XRRGetCrtcInfo(Display *dpy, XRRScreenResources *res, RRCrtc crtc)
{
	XRRCrtcInfo *c = calloc(1, sizeof(*c) + sizeof(RROutput));
	int w, h;

	(void)dpy;
	(void)res;
	(void)crtc;
	if (!c)
		return NULL;
	nx2x_screen_size_public(&w, &h);
	c->width = (unsigned)w;
	c->height = (unsigned)h;
	c->mode = 0x60;
	c->rotation = c->rotations = RR_Rotate_0;
	c->noutput = 1;
	c->outputs = (RROutput *)(c + 1);
	c->outputs[0] = 0x51;
	return c;
}

EXPORT void XRRFreeCrtcInfo(XRRCrtcInfo *c) { free(c); }

EXPORT XRROutputInfo *XRRGetOutputInfo(Display *dpy, XRRScreenResources *res, RROutput out)
{
	XRROutputInfo *o = calloc(1, sizeof(*o) + sizeof(RRCrtc) + 2 * sizeof(RRMode) + 16);

	(void)dpy;
	(void)out;
	if (!o)
		return NULL;
	o->crtc = 0x50;
	o->name = (char *)o + sizeof(*o) + sizeof(RRCrtc) + 2 * sizeof(RRMode);
	strcpy(o->name, "console");
	o->nameLen = 7;
	o->connection = RR_Connected;
	o->ncrtc = 1;
	o->crtcs = (RRCrtc *)(o + 1);
	o->crtcs[0] = 0x50;
	o->nmode = res ? res->nmode : 0;
	o->npreferred = 1;
	o->modes = (RRMode *)(o->crtcs + 1);
	for (int i = 0; i < o->nmode && i < 2; i++)
		o->modes[i] = res->modes[i].id;
	return o;
}

EXPORT void XRRFreeOutputInfo(XRROutputInfo *o) { free(o); }

#elif defined(NX2_LIB_XCURSOR)
#include <X11/Xcursor/Xcursor.h>
#include <stdint.h>
#include <stdio.h>

EXPORT Cursor nx2x_new_cursor(int invisible);
EXPORT Cursor nx2x_new_image_cursor(int w, int h, int hot_x, int hot_y, const uint32_t *argb);

EXPORT XcursorBool XcursorSupportsARGB(Display *dpy) { (void)dpy; return XcursorTrue; }
EXPORT XcursorBool XcursorSupportsAnim(Display *dpy) { (void)dpy; return XcursorFalse; }
EXPORT int XcursorGetDefaultSize(Display *dpy) { (void)dpy; return 32; }

EXPORT XcursorImage *XcursorImageCreate(int w, int h)
{
	XcursorImage *im;

	if (w <= 0 || h <= 0 || w > 0x7fff || h > 0x7fff)
		return NULL;
	im = calloc(1, sizeof(*im) + (size_t)w * h * sizeof(XcursorPixel));
	if (!im)
		return NULL;
	im->version = XCURSOR_IMAGE_VERSION;
	im->size = (XcursorDim)(w > h ? w : h);
	im->width = (XcursorDim)w;
	im->height = (XcursorDim)h;
	im->pixels = (XcursorPixel *)(im + 1);
	return im;
}

EXPORT void XcursorImageDestroy(XcursorImage *im) { free(im); }

EXPORT Cursor XcursorImageLoadCursor(Display *dpy, const XcursorImage *im)
{
	(void)dpy;
	if (!im)
		return nx2x_new_cursor(0);
	// The image goes to the host, which draws it at the pointer (issue #35).
	return nx2x_new_image_cursor((int)im->width, (int)im->height, (int)im->xhot, (int)im->yhot, im->pixels);
}

// Phase 9: the engine's own cursor. Panda3D reads the cursor file itself
// and gives libXcursor a stream (x11GraphicsWindow::read_cursor): an
// Xcursor file through XcursorXcFileLoadImages(), then
// XcursorImagesLoadCursor() and XcursorImagesDestroy(). Without these three
// it decides "libXcursor.so.1 does not provide required functions; cursor
// changing will not work" (and Box64 logs each as not found). The format:
// a header ("Xcur", its size, a version, the number of table entries),
// the table (type, nominal size, position), and image chunks (a 36-byte
// header: size, type 0xfffd0002, nominal size, version, width, height,
// hot spot x and y, delay; then width x height ARGB pixels).
#define XCUR_MAGIC 0x72756358u
#define XCUR_IMAGE 0xfffd0002u
#define XCUR_MAX_TOC 256
#define XCUR_MAX_SIDE 256

static int xc_u32(XcursorFile *f, uint32_t *v)
{
	unsigned char b[4];

	for (int i = 0; i < 4; i++) {
		int c = f->read(f, b + i, 1) == 1 ? 0 : -1;

		if (c)
			return -1;
	}
	*v = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
	return 0;
}

EXPORT XcursorImages *XcursorImagesCreate(int n)
{
	XcursorImages *ims;

	if (n < 0 || n > XCUR_MAX_TOC)
		return NULL;
	ims = calloc(1, sizeof(*ims) + (size_t)n * sizeof(XcursorImage *));
	if (!ims)
		return NULL;
	ims->images = (XcursorImage **)(ims + 1);
	return ims;
}

EXPORT void XcursorImagesDestroy(XcursorImages *ims)
{
	if (!ims)
		return;
	for (int i = 0; i < ims->nimage; i++)
		XcursorImageDestroy(ims->images[i]);
	free(ims->name);
	free(ims);
}

EXPORT XcursorImages *XcursorXcFileLoadImages(XcursorFile *f, int size)
{
	uint32_t magic, header, version, ntoc, best = 0, type[XCUR_MAX_TOC], sub[XCUR_MAX_TOC], pos[XCUR_MAX_TOC];
	XcursorImages *ims;
	int n = 0;

	if (!f || !f->read || !f->seek || size < 0 || xc_u32(f, &magic) || magic != XCUR_MAGIC ||
	    xc_u32(f, &header) || xc_u32(f, &version) || xc_u32(f, &ntoc) || ntoc == 0 || ntoc > XCUR_MAX_TOC ||
	    header < 16 || f->seek(f, (long)header, SEEK_SET) < 0)
		return NULL;
	(void)version;
	for (uint32_t i = 0; i < ntoc; i++)
		if (xc_u32(f, &type[i]) || xc_u32(f, &sub[i]) || xc_u32(f, &pos[i]))
			return NULL;
	// The nominal size nearest the one asked for; all its images (frames).
	for (uint32_t i = 0; i < ntoc; i++) {
		uint32_t d = sub[i] > (uint32_t)size ? sub[i] - (uint32_t)size : (uint32_t)size - sub[i];
		uint32_t bd = best > (uint32_t)size ? best - (uint32_t)size : (uint32_t)size - best;

		if (type[i] == XCUR_IMAGE && (!best || d < bd))
			best = sub[i];
	}
	if (!best)
		return NULL;
	for (uint32_t i = 0; i < ntoc; i++)
		n += type[i] == XCUR_IMAGE && sub[i] == best;
	ims = XcursorImagesCreate(n);
	if (!ims)
		return NULL;
	for (uint32_t i = 0; i < ntoc; i++) {
		uint32_t h[9];
		XcursorImage *im;

		if (type[i] != XCUR_IMAGE || sub[i] != best)
			continue;
		if (f->seek(f, (long)pos[i], SEEK_SET) < 0)
			goto bad;
		for (int k = 0; k < 9; k++)
			if (xc_u32(f, &h[k]))
				goto bad;
		// header size, type, nominal size, version, width, height, xhot, yhot, delay
		if (h[0] < 36 || h[1] != XCUR_IMAGE || !h[4] || !h[5] || h[4] > XCUR_MAX_SIDE || h[5] > XCUR_MAX_SIDE ||
		    h[6] > h[4] || h[7] > h[5])
			goto bad;
		im = XcursorImageCreate((int)h[4], (int)h[5]);
		if (!im)
			goto bad;
		im->size = h[2];
		im->xhot = h[6];
		im->yhot = h[7];
		im->delay = h[8];
		ims->images[ims->nimage++] = im;
		if (f->seek(f, (long)(pos[i] + h[0]), SEEK_SET) < 0)
			goto bad;
		for (size_t p = 0; p < (size_t)h[4] * h[5]; p++)
			if (xc_u32(f, &im->pixels[p]))
				goto bad;
	}
	return ims;
bad:
	XcursorImagesDestroy(ims);
	return NULL;
}

EXPORT Cursor XcursorImagesLoadCursor(Display *dpy, const XcursorImages *ims)
{
	if (!ims || ims->nimage < 1 || !ims->images[0])
		return None;
	// One frame: animated cursors show their first.
	return XcursorImageLoadCursor(dpy, ims->images[0]);
}

EXPORT Cursor XcursorFilenameLoadCursor(Display *dpy, const char *file)
{
	(void)dpy;
	(void)file;
	return nx2x_new_cursor(0);
}

EXPORT Cursor XcursorLibraryLoadCursor(Display *dpy, const char *name)
{
	(void)dpy;
	(void)name;
	return nx2x_new_cursor(0);
}

#elif defined(NX2_LIB_XI)
#include <X11/extensions/XInput.h>
#include <X11/extensions/XInput2.h>

EXPORT Status XIQueryVersion(Display *dpy, int *major, int *minor)
{
	(void)dpy;
	(void)major;
	(void)minor;
	return BadRequest;   // XQueryExtension("XInputExtension") already said no
}

EXPORT int XISelectEvents(Display *dpy, Window w, XIEventMask *masks, int n)
{
	(void)dpy;
	(void)w;
	(void)masks;
	(void)n;
	return BadRequest;
}

EXPORT XIDeviceInfo *XIQueryDevice(Display *dpy, int id, int *n)
{
	(void)dpy;
	(void)id;
	*n = 0;
	return NULL;
}

EXPORT void XIFreeDeviceInfo(XIDeviceInfo *info) { (void)info; }

EXPORT XDeviceInfo *XListInputDevices(Display *dpy, int *n)
{
	(void)dpy;
	*n = 0;
	return NULL;
}

EXPORT void XFreeDeviceList(XDeviceInfo *list) { (void)list; }

#elif defined(NX2_LIB_XEXT)
// libXext: the shared-memory and shape extensions are absent (C3: no shared
// memory). The engine needs the library and imports nothing from it.
EXPORT Bool XShmQueryExtension(Display *dpy) { (void)dpy; return False; }
EXPORT Bool XShapeQueryExtension(Display *dpy, int *ev, int *err) { (void)dpy; *ev = *err = 0; return False; }

#else
// libXrender, libXfixes, libxcb, libXau, libXdmcp: nothing a program here
// calls; Box64 loads them beside the wrapped libraries that name them.
EXPORT int nx2x_placeholder_library(void) { return 0; }
#endif
