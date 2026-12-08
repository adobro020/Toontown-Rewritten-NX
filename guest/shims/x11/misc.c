// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the rest of the guest's libX11.so.6: atoms, graphics
// contexts, regions (as bounding boxes), images in memory, and what an X
// server would draw or look up (fonts, lines, text), which is not done here:
// those answer as Xlib does when nothing happens, and say so once in the log.
#include "x11int.h"
#include <X11/Xatom.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- atoms ----------
// The predefined ones (Xatom.h: 1 PRIMARY ... 68 WM_TRANSIENT_FOR), then the
// program's, numbered from 69 in the order asked for.
static const char *const predefined[] = {
	NULL, "PRIMARY", "SECONDARY", "ARC", "ATOM", "BITMAP", "CARDINAL", "COLORMAP", "CURSOR",
	"CUT_BUFFER0", "CUT_BUFFER1", "CUT_BUFFER2", "CUT_BUFFER3", "CUT_BUFFER4", "CUT_BUFFER5",
	"CUT_BUFFER6", "CUT_BUFFER7", "DRAWABLE", "FONT", "INTEGER", "PIXMAP", "POINT", "RECTANGLE",
	"RESOURCE_MANAGER", "RGB_COLOR_MAP", "RGB_BEST_MAP", "RGB_BLUE_MAP", "RGB_DEFAULT_MAP",
	"RGB_GRAY_MAP", "RGB_GREEN_MAP", "RGB_RED_MAP", "STRING", "VISUALID", "WINDOW", "WM_COMMAND",
	"WM_HINTS", "WM_CLIENT_MACHINE", "WM_ICON_NAME", "WM_ICON_SIZE", "WM_NAME", "WM_NORMAL_HINTS",
	"WM_SIZE_HINTS", "WM_ZOOM_HINTS", "MIN_SPACE", "NORM_SPACE", "MAX_SPACE", "END_SPACE",
	"SUPERSCRIPT_X", "SUPERSCRIPT_Y", "SUBSCRIPT_X", "SUBSCRIPT_Y", "UNDERLINE_POSITION",
	"UNDERLINE_THICKNESS", "STRIKEOUT_ASCENT", "STRIKEOUT_DESCENT", "ITALIC_ANGLE", "X_HEIGHT",
	"QUAD_WIDTH", "WEIGHT", "POINT_SIZE", "RESOLUTION", "COPYRIGHT", "NOTICE", "FONT_NAME",
	"FAMILY_NAME", "FULL_NAME", "CAP_HEIGHT", "WM_CLASS", "WM_TRANSIENT_FOR",
};
#define PREDEFINED ((Atom)(sizeof(predefined) / sizeof(predefined[0])))
#define MAX_ATOMS 4096
static char *atoms[MAX_ATOMS];
static Atom atom_count;

EXPORT Atom XInternAtom(Display *dpy, const char *name, Bool only_if_exists)
{
	Atom a = None;

	(void)dpy;
	if (!name)
		return None;
	for (Atom i = 1; i < PREDEFINED; i++)
		if (!strcmp(predefined[i], name))
			return i;
	LOCK();
	for (Atom i = 0; i < atom_count && a == None; i++)
		if (!strcmp(atoms[i], name))
			a = PREDEFINED + i;
	if (a == None && !only_if_exists && atom_count < MAX_ATOMS && (atoms[atom_count] = strdup(name)))
		a = PREDEFINED + atom_count++;
	UNLOCK();
	return a;
}

EXPORT char *XGetAtomName(Display *dpy, Atom a)
{
	const char *name = NULL;
	char *copy;

	(void)dpy;
	LOCK();
	if (a >= 1 && a < PREDEFINED)
		name = predefined[a];
	else if (a >= PREDEFINED && a - PREDEFINED < atom_count)
		name = atoms[a - PREDEFINED];
	copy = name ? strdup(name) : NULL;
	UNLOCK();
	return copy;
}

// ---------- graphics contexts ----------
EXPORT GC XCreateGC(Display *dpy, Drawable d, unsigned long mask, XGCValues *values)
{
	GC gc = calloc(1, sizeof(struct _XGC));

	(void)dpy;
	(void)d;
	if (!gc)
		return NULL;
	gc->gid = nx2x_new_id();
	if (values && mask)
		gc->values = *values;
	return gc;
}

EXPORT int XFreeGC(Display *dpy, GC gc)
{
	(void)dpy;
	free(gc);
	return 1;
}

EXPORT int XChangeGC(Display *dpy, GC gc, unsigned long mask, XGCValues *v)
{
	(void)dpy;
	(void)mask;
	if (gc && v)
		gc->values = *v;
	return 1;
}

EXPORT int XCopyGC(Display *dpy, GC src, unsigned long mask, GC dst)
{
	(void)dpy;
	(void)mask;
	if (src && dst)
		dst->values = src->values;
	return 1;
}

EXPORT int XSetForeground(Display *dpy, GC gc, unsigned long p) { (void)dpy; if (gc) gc->values.foreground = p; return 1; }
EXPORT int XSetFont(Display *dpy, GC gc, Font f) { (void)dpy; if (gc) gc->values.font = f; return 1; }
EXPORT int XSetClipMask(Display *dpy, GC gc, Pixmap p) { (void)dpy; if (gc) gc->values.clip_mask = p; return 1; }
EXPORT int XSetClipOrigin(Display *dpy, GC gc, int x, int y) { (void)dpy; if (gc) { gc->values.clip_x_origin = x; gc->values.clip_y_origin = y; } return 1; }
EXPORT int XSetTSOrigin(Display *dpy, GC gc, int x, int y) { (void)dpy; if (gc) { gc->values.ts_x_origin = x; gc->values.ts_y_origin = y; } return 1; }
EXPORT int XSetDashes(Display *dpy, GC gc, int off, const char *list, int n) { (void)dpy; (void)gc; (void)off; (void)list; (void)n; return 1; }
EXPORT int XSetRegion(Display *dpy, GC gc, Region r) { (void)dpy; (void)gc; (void)r; return 1; }

// ---------- regions: one rectangle (the bounding box) ----------
struct _XRegion {
	int empty;
	XRectangle box;
};

EXPORT Region XCreateRegion(void)
{
	Region r = calloc(1, sizeof(*r));

	if (r)
		r->empty = 1;
	return r;
}

EXPORT int XDestroyRegion(Region r)
{
	free(r);
	return 1;
}

EXPORT Bool XEmptyRegion(Region r) { return !r || r->empty; }

EXPORT int XClipBox(Region r, XRectangle *out)
{
	XRectangle none = { 0, 0, 0, 0 };

	*out = r && !r->empty ? r->box : none;
	return 1;
}

static void unite(Region r, int x1, int y1, int x2, int y2)
{
	if (x2 <= x1 || y2 <= y1)
		return;
	if (!r->empty) {
		if (r->box.x < x1)
			x1 = r->box.x;
		if (r->box.y < y1)
			y1 = r->box.y;
		if (r->box.x + r->box.width > x2)
			x2 = r->box.x + r->box.width;
		if (r->box.y + r->box.height > y2)
			y2 = r->box.y + r->box.height;
	}
	r->empty = 0;
	r->box.x = (short)x1;
	r->box.y = (short)y1;
	r->box.width = (unsigned short)(x2 - x1);
	r->box.height = (unsigned short)(y2 - y1);
}

EXPORT int XUnionRectWithRegion(XRectangle *rect, Region src, Region dst)
{
	if (dst != src)
		*dst = *src;
	unite(dst, rect->x, rect->y, rect->x + rect->width, rect->y + rect->height);
	return 1;
}

EXPORT int XIntersectRegion(Region a, Region b, Region out)
{
	int x1, y1, x2, y2;

	if (a->empty || b->empty) {
		out->empty = 1;
		return 1;
	}
	x1 = a->box.x > b->box.x ? a->box.x : b->box.x;
	y1 = a->box.y > b->box.y ? a->box.y : b->box.y;
	x2 = a->box.x + a->box.width < b->box.x + b->box.width ? a->box.x + a->box.width : b->box.x + b->box.width;
	y2 = a->box.y + a->box.height < b->box.y + b->box.height ? a->box.y + a->box.height : b->box.y + b->box.height;
	out->empty = 1;
	unite(out, x1, y1, x2, y2);
	return 1;
}

EXPORT int XSubtractRegion(Region a, Region b, Region out)
{
	// A bounding box cannot carry a hole: a minus b is a unless b covers it.
	XRectangle ab = a->box, bb = b->box;

	*out = *a;
	if (!a->empty && !b->empty && bb.x <= ab.x && bb.y <= ab.y && bb.x + bb.width >= ab.x + ab.width &&
	    bb.y + bb.height >= ab.y + ab.height)
		out->empty = 1;
	return 1;
}

EXPORT int XRectInRegion(Region r, int x, int y, unsigned w, unsigned h)
{
	if (!r || r->empty || x >= r->box.x + r->box.width || y >= r->box.y + r->box.height ||
	    x + (int)w <= r->box.x || y + (int)h <= r->box.y)
		return RectangleOut;
	if (x >= r->box.x && y >= r->box.y && x + (int)w <= r->box.x + r->box.width &&
	    y + (int)h <= r->box.y + r->box.height)
		return RectangleIn;
	return RectanglePart;
}

// ---------- images in memory ----------
static unsigned long get_pixel(XImage *im, int x, int y)
{
	const unsigned char *p;

	if (x < 0 || y < 0 || x >= im->width || y >= im->height)
		return 0;
	if (im->bits_per_pixel == 32) {
		p = (const unsigned char *)im->data + (size_t)y * im->bytes_per_line + (size_t)x * 4;
		return (unsigned long)p[0] | (unsigned long)p[1] << 8 | (unsigned long)p[2] << 16 | (unsigned long)p[3] << 24;
	}
	if (im->bits_per_pixel == 1) {
		p = (const unsigned char *)im->data + (size_t)y * im->bytes_per_line + (size_t)x / 8;
		return (*p >> (x % 8)) & 1;
	}
	return 0;
}

static int put_pixel(XImage *im, int x, int y, unsigned long v)
{
	unsigned char *p;

	if (x < 0 || y < 0 || x >= im->width || y >= im->height)
		return 0;
	if (im->bits_per_pixel == 32) {
		p = (unsigned char *)im->data + (size_t)y * im->bytes_per_line + (size_t)x * 4;
		p[0] = (unsigned char)v;
		p[1] = (unsigned char)(v >> 8);
		p[2] = (unsigned char)(v >> 16);
		p[3] = (unsigned char)(v >> 24);
	} else if (im->bits_per_pixel == 1) {
		p = (unsigned char *)im->data + (size_t)y * im->bytes_per_line + (size_t)x / 8;
		*p = (unsigned char)(v ? *p | (1 << (x % 8)) : *p & ~(1 << (x % 8)));
	}
	return 1;
}

static int destroy_image(XImage *im)
{
	free(im->data);
	free(im);
	return 1;
}

static XImage *sub_image(XImage *im, int x, int y, unsigned w, unsigned h)
{
	(void)im;
	(void)x;
	(void)y;
	(void)w;
	(void)h;
	return NULL;
}

static int add_pixel(XImage *im, long v)
{
	for (int y = 0; y < im->height; y++)
		for (int x = 0; x < im->width; x++)
			put_pixel(im, x, y, get_pixel(im, x, y) + (unsigned long)v);
	return 1;
}

EXPORT Status _XInitImageFuncPtrs(XImage *im)
{
	im->f.create_image = XCreateImage;
	im->f.destroy_image = destroy_image;
	im->f.get_pixel = get_pixel;
	im->f.put_pixel = put_pixel;
	im->f.sub_image = sub_image;
	im->f.add_pixel = add_pixel;
	return 1;
}

EXPORT XImage *XCreateImage(Display *dpy, Visual *v, unsigned depth, int format, int offset, char *data,
			    unsigned w, unsigned h, int pad, int bytes_per_line)
{
	XImage *im = calloc(1, sizeof(*im));

	(void)dpy;
	(void)v;
	if (!im)
		return NULL;
	im->width = (int)w;
	im->height = (int)h;
	im->xoffset = offset;
	im->format = format;
	im->data = data;
	im->byte_order = LSBFirst;
	im->bitmap_unit = 32;
	im->bitmap_bit_order = LSBFirst;
	im->bitmap_pad = pad;
	im->depth = (int)depth;
	im->bits_per_pixel = depth == 1 ? 1 : 32;
	im->bytes_per_line = bytes_per_line ? bytes_per_line
					    : (int)(((size_t)w * im->bits_per_pixel + (size_t)pad - 1) / (size_t)pad *
						    (size_t)pad / 8);
	im->red_mask = 0xff0000;
	im->green_mask = 0x00ff00;
	im->blue_mask = 0x0000ff;
	_XInitImageFuncPtrs(im);
	return im;
}

EXPORT XImage *XGetImage(Display *dpy, Drawable d, int x, int y, unsigned w, unsigned h, unsigned long planes,
			 int format)
{
	char *data = calloc((size_t)w * h, 4);
	XImage *im;

	(void)d;
	(void)x;
	(void)y;
	(void)planes;
	nx2x_log_once("XGetImage (what is on screen is GL's; the image is black)");
	if (!data)
		return NULL;
	im = XCreateImage(dpy, NULL, 24, format, 0, data, w, h, 32, 0);
	if (!im)
		free(data);
	return im;
}

EXPORT int XPutImage(Display *dpy, Drawable d, GC gc, XImage *im, int sx, int sy, int dx, int dy, unsigned w,
		     unsigned h)
{
	(void)dpy;
	(void)d;
	(void)gc;
	(void)im;
	(void)sx;
	(void)sy;
	(void)dx;
	(void)dy;
	(void)w;
	(void)h;
	nx2x_log_once("XPutImage (nothing is drawn by X)");
	return 1;
}

// ---------- fonts: none ----------
EXPORT Font XLoadFont(Display *dpy, const char *name)
{
	(void)dpy;
	(void)name;
	nx2x_log_once("XLoadFont (no X fonts)");
	return None;
}

EXPORT XFontStruct *XLoadQueryFont(Display *dpy, const char *name)
{
	(void)dpy;
	(void)name;
	nx2x_log_once("XLoadQueryFont (no X fonts)");
	return NULL;
}

EXPORT int XFreeFont(Display *dpy, XFontStruct *f)
{
	(void)dpy;
	free(f);
	return 1;
}

EXPORT char **XListFonts(Display *dpy, const char *pattern, int max, int *n)
{
	(void)dpy;
	(void)pattern;
	(void)max;
	*n = 0;
	return NULL;
}

EXPORT int XFreeFontNames(char **list)
{
	(void)list;
	return 1;
}

EXPORT Bool XGetFontProperty(XFontStruct *f, Atom a, unsigned long *v)
{
	(void)f;
	(void)a;
	(void)v;
	return False;
}

EXPORT XFontSet XCreateFontSet(Display *dpy, const char *names, char ***missing, int *nmissing, char **def)
{
	(void)dpy;
	(void)names;
	*missing = NULL;
	*nmissing = 0;
	if (def)
		*def = "";
	nx2x_log_once("XCreateFontSet (no X fonts)");
	return NULL;
}

EXPORT void XFreeFontSet(Display *dpy, XFontSet fs)
{
	(void)dpy;
	(void)fs;
}

EXPORT int XTextWidth(XFontStruct *f, const char *s, int n)
{
	(void)f;
	(void)s;
	(void)n;
	return 0;
}

EXPORT int XTextWidth16(XFontStruct *f, const XChar2b *s, int n)
{
	(void)f;
	(void)s;
	(void)n;
	return 0;
}

// ---------- drawing by X: nothing is drawn (the program draws with GL) ----------
#define NO_DRAW(name, args, ...)                         \
	EXPORT int name args                             \
	{                                                \
		__VA_ARGS__;                             \
		nx2x_log_once(#name " (nothing is drawn by X)"); \
		return 1;                                \
	}
#define U(x) (void)(x)

NO_DRAW(XDrawLine, (Display *d, Drawable w, GC g, int a, int b, int c, int e), U(d); U(w); U(g); U(a); U(b); U(c); U(e))
NO_DRAW(XDrawLines, (Display *d, Drawable w, GC g, XPoint *p, int n, int m), U(d); U(w); U(g); U(p); U(n); U(m))
NO_DRAW(XDrawPoint, (Display *d, Drawable w, GC g, int x, int y), U(d); U(w); U(g); U(x); U(y))
NO_DRAW(XDrawRectangle, (Display *d, Drawable w, GC g, int x, int y, unsigned a, unsigned b), U(d); U(w); U(g); U(x); U(y); U(a); U(b))
NO_DRAW(XFillRectangle, (Display *d, Drawable w, GC g, int x, int y, unsigned a, unsigned b), U(d); U(w); U(g); U(x); U(y); U(a); U(b))
NO_DRAW(XFillRectangles, (Display *d, Drawable w, GC g, XRectangle *r, int n), U(d); U(w); U(g); U(r); U(n))
NO_DRAW(XDrawArc, (Display *d, Drawable w, GC g, int x, int y, unsigned a, unsigned b, int c, int e), U(d); U(w); U(g); U(x); U(y); U(a); U(b); U(c); U(e))
NO_DRAW(XFillArc, (Display *d, Drawable w, GC g, int x, int y, unsigned a, unsigned b, int c, int e), U(d); U(w); U(g); U(x); U(y); U(a); U(b); U(c); U(e))
NO_DRAW(XFillPolygon, (Display *d, Drawable w, GC g, XPoint *p, int n, int s, int m), U(d); U(w); U(g); U(p); U(n); U(s); U(m))
NO_DRAW(XDrawString, (Display *d, Drawable w, GC g, int x, int y, const char *s, int n), U(d); U(w); U(g); U(x); U(y); U(s); U(n))
NO_DRAW(XDrawString16, (Display *d, Drawable w, GC g, int x, int y, const XChar2b *s, int n), U(d); U(w); U(g); U(x); U(y); U(s); U(n))
NO_DRAW(XCopyArea, (Display *d, Drawable s, Drawable t, GC g, int a, int b, unsigned c, unsigned e, int f, int h), U(d); U(s); U(t); U(g); U(a); U(b); U(c); U(e); U(f); U(h))
NO_DRAW(XCopyPlane, (Display *d, Drawable s, Drawable t, GC g, int a, int b, unsigned c, unsigned e, int f, int h, unsigned long p), U(d); U(s); U(t); U(g); U(a); U(b); U(c); U(e); U(f); U(h); U(p))
