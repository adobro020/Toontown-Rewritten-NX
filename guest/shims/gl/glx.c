// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - GLX for the guest's libGL.so.1 (also libGLX.so.0 and
// libOpenGL.so.0: one library, three names; Box64 opens libGL.so.1 for
// libOpenGL.so.0 and libGLX.so.0 for libGLX.so.0, and the loader finds the
// same file). ADR 0015.
//
// GLX is answered here, from what the host's EGL gives (the bridge's gl
// namespace): two framebuffer configurations (RGBA8 with and without depth
// and stencil), one window (the screen; any X window is it), off-screen
// buffers as host pbuffers, and every context a desktop GL compatibility
// context, whatever the program asks for (Budgets item 4). Make-current
// happens on the calling thread, as EGL binds a context to a thread.
//
// The extension strings lose the debug-output extensions: their callback
// would be the host calling into the guest, which gx_hostcall cannot do.
#define _GNU_SOURCE
#define GL_GLEXT_PROTOTYPES
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>
#include <GL/glxext.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "glshim.h"
#include "nx2host.h"

#define EXPORT __attribute__((visibility("default")))
#define FBCONFIGS NX2HOST_GL_CONFIGS
#define MAX_DRAWABLES 32
#define FIRST_DRAWABLE 0x7f000000UL   // our XIDs for pbuffers and GLX pixmaps

struct fbconfig {
	int id, depth, stencil;
};
static const struct fbconfig configs[FBCONFIGS] = { { 1, 24, 8 }, { 2, 0, 0 } };

struct nx2_glx_context {
	uint32_t id;           // the host's
	int config;
	int destroyed;
};

static __thread struct nx2_glx_context *cur;
static __thread GLXDrawable cur_draw, cur_read;
static __thread Display *cur_dpy;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
	GLXDrawable xid;
	uint32_t surface;
	int width, height;
} drawables[MAX_DRAWABLES];
static unsigned long next_xid = FIRST_DRAWABLE;
static struct nx2host_gl_info info;
static int have_info;
static uint64_t window_frames;   // this program's swaps of the window

void nx2gl_log(const char *fmt, ...)
{
	char line[512];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (nx2host_log(NX2HOST_LOG_INFO, line) < 0)
		fprintf(stderr, "%s\n", line);
}

static int host_ok(void)
{
	size_t n, missing;
	static int said;

	if (!nx2gl_bound(&n, &missing))
		return 0;
	if (!have_info) {
		pthread_mutex_lock(&lock);
		if (!have_info) {
			info.size = sizeof(info);
			if (nx2host_call(NX2HOST_GL, NX2HOST_GL_INFO, NULL, 0, &info, sizeof(info)) == 0)
				have_info = 1;
		}
		pthread_mutex_unlock(&lock);
		if (have_info && !said) {
			said = 1;
			nx2gl_log("libGL (Toontown-Rewritten-NX GLX shim): %zu GL functions from the host, %zu missing; screen %ux%u",
				  n, missing, info.width, info.height);
			if (missing)
				nx2gl_log("libGL: the host has none of: %s", nx2gl_missing_names());
		}
	}
	return have_info;
}

void nx2gl_window_size(int *w, int *h)
{
	struct nx2host_gl_info now = { .size = sizeof(now) };

	// The mode can change (dock, undock): asked again each time.
	if (nx2host_call(NX2HOST_GL, NX2HOST_GL_INFO, NULL, 0, &now, sizeof(now)) == 0) {
		*w = (int)now.width;
		*h = (int)now.height;
	} else {
		*w = (int)info.width;
		*h = (int)info.height;
	}
}

// ---- drawables ----
static uint32_t surface_of(GLXDrawable d, int *w, int *h)
{
	uint32_t s = 0;

	if (!d)
		return 0;
	pthread_mutex_lock(&lock);
	for (int i = 0; i < MAX_DRAWABLES; i++)
		if (drawables[i].xid == d) {
			s = drawables[i].surface;
			if (w)
				*w = drawables[i].width;
			if (h)
				*h = drawables[i].height;
		}
	pthread_mutex_unlock(&lock);
	if (s)
		return s;
	// Any other drawable is a window, and every window is the screen.
	if (w && h)
		nx2gl_window_size(w, h);
	return NX2HOST_GL_WINDOW;
}

static GLXDrawable new_drawable(int config, int width, int height)
{
	struct nx2host_gl_surface req = { sizeof(req), (uint32_t)config, (uint32_t)width, (uint32_t)height };
	long s;
	GLXDrawable xid = 0;

	if (!host_ok() || (s = nx2host_call(NX2HOST_GL, NX2HOST_GL_SURFACE, &req, sizeof(req), NULL, 0)) <= 0) {
		nx2gl_log("glx: no off-screen buffer of %dx%d", width, height);
		return 0;
	}
	pthread_mutex_lock(&lock);
	for (int i = 0; i < MAX_DRAWABLES; i++)
		if (!drawables[i].xid) {
			drawables[i].xid = xid = next_xid++;
			drawables[i].surface = (uint32_t)s;
			drawables[i].width = width;
			drawables[i].height = height;
			break;
		}
	pthread_mutex_unlock(&lock);
	if (!xid) {
		uint32_t id = (uint32_t)s;

		nx2host_call(NX2HOST_GL, NX2HOST_GL_SURFACE_FREE, &id, sizeof(id), NULL, 0);
	}
	return xid;
}

static void free_drawable(GLXDrawable d)
{
	pthread_mutex_lock(&lock);
	for (int i = 0; i < MAX_DRAWABLES; i++)
		if (drawables[i].xid == d) {
			uint32_t id = drawables[i].surface;

			nx2host_call(NX2HOST_GL, NX2HOST_GL_SURFACE_FREE, &id, sizeof(id), NULL, 0);
			memset(&drawables[i], 0, sizeof(drawables[i]));
		}
	pthread_mutex_unlock(&lock);
}

// ---- configurations and visuals ----
static int config_attrib(int c, int attribute, int *value)
{
	const struct fbconfig *f = &configs[c];

	switch (attribute) {
	case GLX_FBCONFIG_ID: *value = f->id; break;
	case GLX_BUFFER_SIZE: *value = 32; break;
	case GLX_LEVEL: *value = 0; break;
	case GLX_DOUBLEBUFFER: *value = True; break;
	case GLX_STEREO: *value = False; break;
	case GLX_AUX_BUFFERS: *value = 0; break;
	case GLX_RED_SIZE:
	case GLX_GREEN_SIZE:
	case GLX_BLUE_SIZE:
	case GLX_ALPHA_SIZE: *value = 8; break;
	case GLX_DEPTH_SIZE: *value = f->depth; break;
	case GLX_STENCIL_SIZE: *value = f->stencil; break;
	case GLX_ACCUM_RED_SIZE:
	case GLX_ACCUM_GREEN_SIZE:
	case GLX_ACCUM_BLUE_SIZE:
	case GLX_ACCUM_ALPHA_SIZE: *value = 0; break;
	case GLX_RENDER_TYPE: *value = GLX_RGBA_BIT; break;
	case GLX_DRAWABLE_TYPE: *value = GLX_WINDOW_BIT | GLX_PBUFFER_BIT | GLX_PIXMAP_BIT; break;
	case GLX_X_RENDERABLE: *value = True; break;
	case GLX_VISUAL_ID: *value = 0x21; break;   // the X11 shim's one visual (x11.c)
	case GLX_X_VISUAL_TYPE: *value = GLX_TRUE_COLOR; break;
	case GLX_CONFIG_CAVEAT: *value = GLX_NONE; break;
	case GLX_TRANSPARENT_TYPE: *value = GLX_NONE; break;
	case GLX_TRANSPARENT_INDEX_VALUE:
	case GLX_TRANSPARENT_RED_VALUE:
	case GLX_TRANSPARENT_GREEN_VALUE:
	case GLX_TRANSPARENT_BLUE_VALUE:
	case GLX_TRANSPARENT_ALPHA_VALUE: *value = 0; break;
	case GLX_MAX_PBUFFER_WIDTH:
	case GLX_MAX_PBUFFER_HEIGHT: *value = 16384; break;
	case GLX_MAX_PBUFFER_PIXELS: *value = 16384 * 16384; break;
	case GLX_SAMPLE_BUFFERS: *value = 0; break;
	case GLX_SAMPLES: *value = 0; break;
	case GLX_FRAMEBUFFER_SRGB_CAPABLE_ARB: *value = False; break;
	case GLX_SCREEN: *value = 0; break;
	default: return GLX_BAD_ATTRIBUTE;
	}
	return Success;
}

static int config_index(GLXFBConfig c)
{
	for (int i = 0; i < FBCONFIGS; i++)
		if ((const void *)c == (const void *)&configs[i])
			return i;
	return 0;
}

// Whether config c meets an attribute list (GLX 1.3's rules: sizes are
// minimums, the rest exact; GLX_DONT_CARE matches anything).
static int matches(int c, const int *attribs)
{
	for (const int *a = attribs; a && a[0] != None; a += 2) {
		int have = 0, want = a[1];

		if (want == (int)GLX_DONT_CARE)
			continue;
		if (config_attrib(c, a[0], &have) != Success)
			continue;   // an attribute we do not know: no constraint
		switch (a[0]) {
		case GLX_BUFFER_SIZE:
		case GLX_RED_SIZE:
		case GLX_GREEN_SIZE:
		case GLX_BLUE_SIZE:
		case GLX_ALPHA_SIZE:
		case GLX_DEPTH_SIZE:
		case GLX_STENCIL_SIZE:
		case GLX_ACCUM_RED_SIZE:
		case GLX_ACCUM_GREEN_SIZE:
		case GLX_ACCUM_BLUE_SIZE:
		case GLX_ACCUM_ALPHA_SIZE:
		case GLX_AUX_BUFFERS:
		case GLX_SAMPLE_BUFFERS:
		case GLX_SAMPLES:
			if (have < want)
				return 0;
			break;
		case GLX_RENDER_TYPE:
		case GLX_DRAWABLE_TYPE:
			if ((have & want) != want)
				return 0;
			break;
		case GLX_DOUBLEBUFFER:
		case GLX_STEREO:
		case GLX_X_RENDERABLE:
		case GLX_FRAMEBUFFER_SRGB_CAPABLE_ARB:
			if (!!have != !!want && !(a[0] == GLX_FRAMEBUFFER_SRGB_CAPABLE_ARB && !want))
				return 0;
			break;
		case GLX_LEVEL:
		case GLX_X_VISUAL_TYPE:
		case GLX_CONFIG_CAVEAT:
		case GLX_TRANSPARENT_TYPE:
		case GLX_FBCONFIG_ID:
		case GLX_VISUAL_ID:
			if (have != want)
				return 0;
			break;
		default:
			break;
		}
	}
	return 1;
}

EXPORT GLXFBConfig *glXChooseFBConfig(Display *dpy, int screen, const int *attribs, int *n)
{
	GLXFBConfig *out = malloc(sizeof(GLXFBConfig) * FBCONFIGS);
	int k = 0;

	(void)dpy;
	(void)screen;
	*n = 0;
	if (!out || !host_ok()) {
		free(out);
		return NULL;
	}
	// The one with depth and stencil first: GLX sorts larger buffers first.
	for (int i = 0; i < FBCONFIGS; i++)
		if (matches(i, attribs))
			out[k++] = (GLXFBConfig)(void *)&configs[i];
	if (!k) {
		free(out);
		return NULL;
	}
	*n = k;
	return out;
}

EXPORT GLXFBConfig *glXGetFBConfigs(Display *dpy, int screen, int *n)
{
	return glXChooseFBConfig(dpy, screen, NULL, n);
}

EXPORT int glXGetFBConfigAttrib(Display *dpy, GLXFBConfig config, int attribute, int *value)
{
	(void)dpy;
	return config_attrib(config_index(config), attribute, value);
}

static XVisualInfo *visual_info(Display *dpy, int screen)
{
	XVisualInfo *vi = calloc(1, sizeof(*vi));

	if (!vi || !dpy)
		return vi;
	vi->visual = DefaultVisual(dpy, screen);
	vi->visualid = XVisualIDFromVisual(vi->visual);
	vi->screen = screen;
	vi->depth = DefaultDepth(dpy, screen);
	vi->class = TrueColor;
	vi->red_mask = 0xff0000;
	vi->green_mask = 0x00ff00;
	vi->blue_mask = 0x0000ff;
	vi->colormap_size = 256;
	vi->bits_per_rgb = 8;
	return vi;
}

EXPORT XVisualInfo *glXGetVisualFromFBConfig(Display *dpy, GLXFBConfig config)
{
	(void)config;
	return visual_info(dpy, DefaultScreen(dpy));
}

EXPORT XVisualInfo *glXChooseVisual(Display *dpy, int screen, int *attribs)
{
	// GLX 1.2's list: booleans without values (GLX_RGBA, GLX_DOUBLEBUFFER).
	int depth = 0, stencil = 0;

	for (int *a = attribs; a && *a != None; a++) {
		if (*a == GLX_RGBA || *a == GLX_DOUBLEBUFFER || *a == GLX_STEREO)
			continue;
		if (*a == GLX_DEPTH_SIZE)
			depth = a[1];
		else if (*a == GLX_STENCIL_SIZE)
			stencil = a[1];
		else if ((*a == GLX_SAMPLE_BUFFERS || *a == GLX_SAMPLES) && a[1] > 0)
			return NULL;
		a++;
	}
	if (depth > 24 || stencil > 8 || !host_ok())
		return NULL;
	return visual_info(dpy, screen);
}

EXPORT int glXGetConfig(Display *dpy, XVisualInfo *vis, int attribute, int *value)
{
	(void)dpy;
	(void)vis;
	if (attribute == GLX_USE_GL) {
		*value = True;
		return Success;
	}
	if (attribute == GLX_RGBA) {
		*value = True;
		return Success;
	}
	return config_attrib(0, attribute, value) == Success ? Success : GLX_BAD_ATTRIBUTE;
}

// ---- contexts ----
static GLXContext new_context(int config, GLXContext share, int major, int minor, int flags)
{
	struct nx2host_gl_context req = { sizeof(req), (uint32_t)config, 0, (uint32_t)major, (uint32_t)minor,
					  (uint32_t)flags };
	struct nx2_glx_context *c;
	long id;

	if (!host_ok())
		return NULL;
	if (share)
		req.share = ((struct nx2_glx_context *)share)->id;
	id = nx2host_call(NX2HOST_GL, NX2HOST_GL_CONTEXT, &req, sizeof(req), NULL, 0);
	if (id <= 0 || !(c = calloc(1, sizeof(*c)))) {
		nx2gl_log("glx: no context (%ld)", id);
		return NULL;
	}
	c->id = (uint32_t)id;
	c->config = config;
	return (GLXContext)c;
}

EXPORT GLXContext glXCreateContext(Display *dpy, XVisualInfo *vis, GLXContext share, Bool direct)
{
	(void)dpy;
	(void)vis;
	(void)direct;
	return new_context(0, share, 0, 0, 0);
}

EXPORT GLXContext glXCreateNewContext(Display *dpy, GLXFBConfig config, int render_type, GLXContext share,
				      Bool direct)
{
	(void)dpy;
	(void)render_type;
	(void)direct;
	return new_context(config_index(config), share, 0, 0, 0);
}

EXPORT GLXContext glXCreateContextAttribsARB(Display *dpy, GLXFBConfig config, GLXContext share, Bool direct,
					     const int *attribs)
{
	int major = 1, minor = 0, flags = 0, profile = 0;

	(void)dpy;
	(void)direct;
	for (const int *a = attribs; a && a[0] != None; a += 2) {
		if (a[0] == GLX_CONTEXT_MAJOR_VERSION_ARB)
			major = a[1];
		else if (a[0] == GLX_CONTEXT_MINOR_VERSION_ARB)
			minor = a[1];
		else if (a[0] == GLX_CONTEXT_FLAGS_ARB)
			flags = a[1];
		else if (a[0] == GLX_CONTEXT_PROFILE_MASK_ARB)
			profile = a[1];
	}
	// The host's context is 4.x compatibility (or whatever it has, at least
	// 3.3): more than any version a program asks for here. A forward-
	// compatible or core request still gets compatibility (Budgets item 4).
	if (major > 4 || (major == 4 && minor > 6))
		return NULL;
	return new_context(config_index(config), share, major, minor, flags | (profile << 8));
}

EXPORT void glXDestroyContext(Display *dpy, GLXContext ctx)
{
	struct nx2_glx_context *c = (struct nx2_glx_context *)ctx;

	(void)dpy;
	if (!c)
		return;
	nx2host_call(NX2HOST_GL, NX2HOST_GL_CONTEXT_FREE, &c->id, sizeof(c->id), NULL, 0);
	if (c == cur)
		c->destroyed = 1;   // freed when released (GLX's rule)
	else
		free(c);
}

static Bool make_current(Display *dpy, GLXDrawable draw, GLXDrawable read, GLXContext ctx)
{
	struct nx2_glx_context *c = (struct nx2_glx_context *)ctx, *old = cur;
	struct nx2host_gl_current req = { sizeof(req), 0, 0, 0 };

	if (c) {
		req.context = c->id;
		req.draw = surface_of(draw, NULL, NULL);
		req.read = surface_of(read, NULL, NULL);
	}
	if (nx2host_call(NX2HOST_GL, NX2HOST_GL_MAKE_CURRENT, &req, sizeof(req), NULL, 0))
		return False;
	cur = c;
	cur_draw = c ? draw : None;
	cur_read = c ? read : None;
	cur_dpy = c ? dpy : NULL;
	if (old && old != c && old->destroyed)
		free(old);
	return True;
}

EXPORT Bool glXMakeCurrent(Display *dpy, GLXDrawable drawable, GLXContext ctx)
{
	return make_current(dpy, drawable, drawable, ctx);
}

EXPORT Bool glXMakeContextCurrent(Display *dpy, GLXDrawable draw, GLXDrawable read, GLXContext ctx)
{
	return make_current(dpy, draw, read, ctx);
}

EXPORT GLXContext glXGetCurrentContext(void) { return (GLXContext)cur; }
EXPORT Display *glXGetCurrentDisplay(void) { return cur_dpy; }
EXPORT GLXDrawable glXGetCurrentDrawable(void) { return cur_draw; }
EXPORT GLXDrawable glXGetCurrentReadDrawable(void) { return cur_read; }
EXPORT Bool glXIsDirect(Display *dpy, GLXContext ctx)
{
	(void)dpy;
	(void)ctx;
	return True;
}

EXPORT int glXQueryContext(Display *dpy, GLXContext ctx, int attribute, int *value)
{
	struct nx2_glx_context *c = (struct nx2_glx_context *)ctx;

	(void)dpy;
	if (!c)
		return GLX_BAD_CONTEXT;
	switch (attribute) {
	case GLX_FBCONFIG_ID: *value = configs[c->config].id; return Success;
	case GLX_RENDER_TYPE: *value = GLX_RGBA_TYPE; return Success;
	case GLX_SCREEN: *value = 0; return Success;
	default: return GLX_BAD_ATTRIBUTE;
	}
}

// ---- swapping ----
EXPORT void glXSwapBuffers(Display *dpy, GLXDrawable drawable)
{
	struct nx2host_gl_swap ans = { .size = sizeof(ans) };
	uint32_t s;
	int w = 0, h = 0;

	(void)dpy;
	s = surface_of(drawable, &w, &h);
	if (!s)
		return;
	if (s == NX2HOST_GL_WINDOW && cur && cur_draw == drawable)
		nx2gl_capture(window_frames + 1, w, h);
	// This program's frames, counted here: the host's count goes on across
	// the programs of a list in one process (the first console run captured
	// only the list's first program).
	if (nx2host_call(NX2HOST_GL, NX2HOST_GL_SWAP, &s, sizeof(s), &ans, sizeof(ans)) == 0 &&
	    s == NX2HOST_GL_WINDOW)
		window_frames++;
}

static int swap_interval(int interval)
{
	int32_t v = interval;

	return nx2host_call(NX2HOST_GL, NX2HOST_GL_INTERVAL, &v, sizeof(v), NULL, 0) ? GLX_BAD_VALUE : 0;
}

static int interval_now = 1;
EXPORT void glXSwapIntervalEXT(Display *dpy, GLXDrawable drawable, int interval)
{
	(void)dpy;
	(void)drawable;
	if (!swap_interval(interval))
		interval_now = interval;
}
EXPORT int glXSwapIntervalMESA(unsigned interval)
{
	int rc = swap_interval((int)interval);

	if (!rc)
		interval_now = (int)interval;
	return rc;
}
EXPORT int glXSwapIntervalSGI(int interval)
{
	return interval <= 0 ? GLX_BAD_VALUE : glXSwapIntervalMESA((unsigned)interval);
}
EXPORT int glXGetSwapIntervalMESA(void) { return interval_now; }

// ---- off-screen drawables ----
EXPORT GLXPbuffer glXCreatePbuffer(Display *dpy, GLXFBConfig config, const int *attribs)
{
	int w = 0, h = 0;

	(void)dpy;
	for (const int *a = attribs; a && a[0] != None; a += 2) {
		if (a[0] == GLX_PBUFFER_WIDTH)
			w = a[1];
		else if (a[0] == GLX_PBUFFER_HEIGHT)
			h = a[1];
	}
	return w > 0 && h > 0 ? new_drawable(config_index(config), w, h) : None;
}

EXPORT void glXDestroyPbuffer(Display *dpy, GLXPbuffer pbuf)
{
	(void)dpy;
	free_drawable(pbuf);
}

static GLXPixmap pixmap_drawable(Display *dpy, Pixmap pixmap, int config)
{
	Window root;
	int x, y;
	unsigned w = 0, h = 0, border, depth;

	if (!XGetGeometry(dpy, pixmap, &root, &x, &y, &w, &h, &border, &depth) || !w || !h)
		return None;
	// A host pbuffer of the pixmap's size: what is drawn stays in it (no X
	// server reads pixmaps here).
	return new_drawable(config, (int)w, (int)h);
}

EXPORT GLXPixmap glXCreateGLXPixmap(Display *dpy, XVisualInfo *vis, Pixmap pixmap)
{
	(void)vis;
	return pixmap_drawable(dpy, pixmap, 0);
}

EXPORT void glXDestroyGLXPixmap(Display *dpy, GLXPixmap pix)
{
	(void)dpy;
	free_drawable(pix);
}

EXPORT GLXPixmap glXCreatePixmap(Display *dpy, GLXFBConfig config, Pixmap pixmap, const int *attribs)
{
	(void)attribs;
	return pixmap_drawable(dpy, pixmap, config_index(config));
}

EXPORT void glXDestroyPixmap(Display *dpy, GLXPixmap pix)
{
	(void)dpy;
	free_drawable(pix);
}

EXPORT GLXWindow glXCreateWindow(Display *dpy, GLXFBConfig config, Window win, const int *attribs)
{
	(void)dpy;
	(void)config;
	(void)attribs;
	return win;
}

EXPORT void glXDestroyWindow(Display *dpy, GLXWindow win)
{
	(void)dpy;
	(void)win;
}

EXPORT void glXQueryDrawable(Display *dpy, GLXDrawable draw, int attribute, unsigned int *value)
{
	int w = 0, h = 0;

	(void)dpy;
	surface_of(draw, &w, &h);
	switch (attribute) {
	case GLX_WIDTH: *value = (unsigned)w; break;
	case GLX_HEIGHT: *value = (unsigned)h; break;
	case GLX_PRESERVED_CONTENTS: *value = True; break;
	case GLX_LARGEST_PBUFFER: *value = False; break;
	case GLX_FBCONFIG_ID: *value = 1; break;
	case GLX_SWAP_INTERVAL_EXT: *value = (unsigned)interval_now; break;
	case GLX_MAX_SWAP_INTERVAL_EXT: *value = 4; break;
	default: *value = 0; break;
	}
}

EXPORT void glXSelectEvent(Display *dpy, GLXDrawable draw, unsigned long mask)
{
	(void)dpy;
	(void)draw;
	(void)mask;
}

EXPORT void glXGetSelectedEvent(Display *dpy, GLXDrawable draw, unsigned long *mask)
{
	(void)dpy;
	(void)draw;
	*mask = 0;
}

// ---- the rest of GLX ----
static const char glx_extensions[] =
	"GLX_ARB_create_context GLX_ARB_create_context_profile GLX_ARB_get_proc_address "
	"GLX_EXT_swap_control GLX_EXT_visual_info GLX_MESA_swap_control GLX_SGI_swap_control "
	"GLX_SGIX_fbconfig GLX_SGIX_pbuffer";

EXPORT Bool glXQueryExtension(Display *dpy, int *error_base, int *event_base)
{
	(void)dpy;
	if (error_base)
		*error_base = 0;
	if (event_base)
		*event_base = 0;
	return host_ok() ? True : False;
}

EXPORT Bool glXQueryVersion(Display *dpy, int *major, int *minor)
{
	(void)dpy;
	if (major)
		*major = 1;
	if (minor)
		*minor = 4;
	return host_ok() ? True : False;
}

EXPORT const char *glXQueryExtensionsString(Display *dpy, int screen)
{
	(void)dpy;
	(void)screen;
	return glx_extensions;
}

static const char *glx_string(int name)
{
	switch (name) {
	case GLX_VENDOR: return "Toontown-Rewritten-NX (unofficial)";
	case GLX_VERSION: return "1.4";
	case GLX_EXTENSIONS: return glx_extensions;
	default: return NULL;
	}
}

EXPORT const char *glXGetClientString(Display *dpy, int name)
{
	(void)dpy;
	return glx_string(name);
}

EXPORT const char *glXQueryServerString(Display *dpy, int screen, int name)
{
	(void)dpy;
	(void)screen;
	return glx_string(name);
}

EXPORT void glXWaitGL(void) {}
EXPORT void glXWaitX(void) {}

EXPORT void glXUseXFont(Font font, int first, int count, int list)
{
	(void)font;
	(void)first;
	(void)count;
	(void)list;
	nx2gl_log("glx: glXUseXFont is not available (no X fonts)");
}

EXPORT void glXCopyContext(Display *dpy, GLXContext src, GLXContext dst, unsigned long mask)
{
	(void)dpy;
	(void)src;
	(void)dst;
	(void)mask;
	nx2gl_log("glx: glXCopyContext is not available");
}

static void *proc_address(const char *name)
{
	static const struct {
		const char *name;
		void *fn;
	} glx[] = {
#define F(n) { #n, (void *)n },
		F(glXChooseFBConfig) F(glXChooseVisual) F(glXCopyContext) F(glXCreateContext)
		F(glXCreateContextAttribsARB) F(glXCreateGLXPixmap) F(glXCreateNewContext) F(glXCreatePbuffer)
		F(glXCreatePixmap) F(glXCreateWindow) F(glXDestroyContext) F(glXDestroyGLXPixmap)
		F(glXDestroyPbuffer) F(glXDestroyPixmap) F(glXDestroyWindow) F(glXGetClientString)
		F(glXGetConfig) F(glXGetCurrentContext) F(glXGetCurrentDisplay) F(glXGetCurrentDrawable)
		F(glXGetCurrentReadDrawable) F(glXGetFBConfigAttrib) F(glXGetFBConfigs) F(glXGetSelectedEvent)
		F(glXGetSwapIntervalMESA) F(glXGetVisualFromFBConfig) F(glXIsDirect) F(glXMakeContextCurrent)
		F(glXMakeCurrent) F(glXQueryContext) F(glXQueryDrawable) F(glXQueryExtension)
		F(glXQueryExtensionsString) F(glXQueryServerString) F(glXQueryVersion) F(glXSelectEvent)
		F(glXSwapBuffers) F(glXSwapIntervalEXT) F(glXSwapIntervalMESA) F(glXSwapIntervalSGI)
		F(glXUseXFont) F(glXWaitGL) F(glXWaitX)
#undef F
	};

	if (!name)
		return NULL;
	if (!strncmp(name, "glX", 3)) {
		for (size_t i = 0; i < sizeof(glx) / sizeof(glx[0]); i++)
			if (!strcmp(glx[i].name, name))
				return glx[i].fn;
		if (!strcmp(name, "glXGetProcAddress") || !strcmp(name, "glXGetProcAddressARB"))
			return (void *)glXGetProcAddressARB;
		return NULL;
	}
	return nx2gl_lookup(name);
}

EXPORT __GLXextFuncPtr glXGetProcAddressARB(const GLubyte *name)
{
	return (__GLXextFuncPtr)proc_address((const char *)name);
}

EXPORT __GLXextFuncPtr glXGetProcAddress(const GLubyte *name)
{
	return (__GLXextFuncPtr)proc_address((const char *)name);
}

// ---- GL functions the shim writes itself (gen_list.py's OWN) ----
const GLubyte *nx2_host_glGetString(GLenum name) NX2GL_HIDDEN;
const GLubyte *nx2_host_glGetStringi(GLenum name, GLuint index) NX2GL_HIDDEN;
void nx2_host_glDebugMessageCallback(void *cb, const void *user) NX2GL_HIDDEN;

static const char *const unavailable[] = { "GL_ARB_debug_output", "GL_KHR_debug", "GL_AMD_debug_output" };
#define UNAVAILABLE (sizeof(unavailable) / sizeof(unavailable[0]))

static int is_unavailable(const char *name, size_t len)
{
	for (size_t i = 0; i < UNAVAILABLE; i++)
		if (strlen(unavailable[i]) == len && !memcmp(unavailable[i], name, len))
			return 1;
	return 0;
}

EXPORT const GLubyte *glGetString(GLenum name)
{
	static pthread_mutex_t ext_lock = PTHREAD_MUTEX_INITIALIZER;
	static const GLubyte *host_ext;
	static char *ours;
	const GLubyte *s = nx2_host_glGetString(name);

	if (name != GL_EXTENSIONS || !s)
		return s;
	pthread_mutex_lock(&ext_lock);
	if (s != host_ext) {
		// The host's list, less what cannot work here (once per string).
		const char *p = (const char *)s;
		char *out = malloc(strlen(p) + 1), *o = out;

		while (out && *p) {
			size_t len = strcspn(p, " ");

			if (len && !is_unavailable(p, len)) {
				if (o != out)
					*o++ = ' ';
				memcpy(o, p, len);
				o += len;
			}
			p += len;
			p += strspn(p, " ");
		}
		if (out) {
			*o = 0;
			free(ours);
			ours = out;
			host_ext = s;
		}
	}
	pthread_mutex_unlock(&ext_lock);
	return ours ? (const GLubyte *)ours : s;
}

EXPORT const GLubyte *glGetStringi(GLenum name, GLuint index)
{
	const GLubyte *s = nx2_host_glGetStringi(name, index);

	// The count (GL_NUM_EXTENSIONS) stays the host's: a removed one becomes
	// a name no program looks for.
	if (name == GL_EXTENSIONS && s && is_unavailable((const char *)s, strlen((const char *)s)))
		return (const GLubyte *)"GL_NX2_unavailable";
	return s;
}

static void debug_callback_taken(void)
{
	static int said;

	if (!said) {
		said = 1;
		nx2gl_log("gl: a debug message callback was set; it is never called here (ADR 0015)");
	}
}

EXPORT void glDebugMessageCallback(GLDEBUGPROC cb, const void *user)
{
	(void)cb;
	(void)user;
	debug_callback_taken();
}

EXPORT void glDebugMessageCallbackARB(GLDEBUGPROCARB cb, const void *user)
{
	(void)cb;
	(void)user;
	debug_callback_taken();
}

EXPORT void glDebugMessageCallbackAMD(GLDEBUGPROCAMD cb, void *user)
{
	(void)cb;
	(void)user;
	debug_callback_taken();
}
