// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - what the Phase 8 x86-64 display tests share: an X
// display, one window, a GLX context made the way Panda3D's glxGraphicsPipe
// makes it (FBConfig, glXCreateContextAttribsARB found with
// glXGetProcAddress), and GL functions past 1.1 found by name, as the engine
// finds its 174 (docs/recon/engine-91bff107.md §3). Linked like the engine:
// libOpenGL.so.0 + libGLX.so.0 (GLVND) + libX11.so.6.
#ifndef X64GL_H
#define X64GL_H

#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../x64test.h"

struct x64gl {
	Display *dpy;
	Window win;
	GLXContext ctx;
	int width, height;
};

typedef GLXContext (*create_attribs_fn)(Display *, GLXFBConfig, GLXContext, Bool, const int *);

static inline double x64gl_now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static inline void *x64gl_proc(const char *name)
{
	void *p = (void *)glXGetProcAddress((const GLubyte *)name);

	CHECK(p != NULL, "glXGetProcAddress(%s) is NULL", name);
	if (!p)
		exit(x64_done());
	return p;
}

// Opens the display and a window with a GL context current; the window's
// size is what the first ConfigureNotify says (the screen's).
static inline int x64gl_open(struct x64gl *g, const char *title, long event_mask)
{
	static const int attribs[] = { GLX_X_RENDERABLE, True, GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT,
				       GLX_RENDER_TYPE, GLX_RGBA_BIT, GLX_DOUBLEBUFFER, True,
				       GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8, GLX_BLUE_SIZE, 8,
				       GLX_DEPTH_SIZE, 24, GLX_STENCIL_SIZE, 8, None };
	static const int ctx_attribs[] = { GLX_CONTEXT_MAJOR_VERSION_ARB, 2, GLX_CONTEXT_MINOR_VERSION_ARB, 1,
					   None };
	XSetWindowAttributes swa;
	GLXFBConfig *configs;
	XVisualInfo *vi;
	XEvent ev;
	int n = 0, major = 0, minor = 0, mapped = 0;
	create_attribs_fn create;

	memset(g, 0, sizeof(*g));
	XInitThreads();
	g->dpy = XOpenDisplay(NULL);
	CHECK(g->dpy != NULL, "XOpenDisplay");
	if (!g->dpy)
		return -1;
	CHECK(glXQueryVersion(g->dpy, &major, &minor) && (major > 1 || minor >= 3), "GLX %d.%d", major, minor);
	configs = glXChooseFBConfig(g->dpy, DefaultScreen(g->dpy), attribs, &n);
	CHECK(configs && n > 0, "glXChooseFBConfig: %d", n);
	if (!configs || n < 1)
		return -1;
	vi = glXGetVisualFromFBConfig(g->dpy, configs[0]);
	CHECK(vi != NULL, "glXGetVisualFromFBConfig");
	if (!vi)
		return -1;
	memset(&swa, 0, sizeof(swa));
	swa.colormap = XCreateColormap(g->dpy, RootWindow(g->dpy, vi->screen), vi->visual, AllocNone);
	swa.event_mask = StructureNotifyMask | ExposureMask | FocusChangeMask | event_mask;
	g->win = XCreateWindow(g->dpy, RootWindow(g->dpy, vi->screen), 0, 0, 1280, 720, 0, vi->depth, InputOutput,
			       vi->visual, CWColormap | CWEventMask, &swa);
	XStoreName(g->dpy, g->win, title);
	XMapWindow(g->dpy, g->win);
	// Wait for the window manager's answer: mapped, and its size (in either
	// order).
	while (!mapped || !g->width) {
		XNextEvent(g->dpy, &ev);
		if (ev.type == ConfigureNotify) {
			g->width = ev.xconfigure.width;
			g->height = ev.xconfigure.height;
		} else if (ev.type == MapNotify) {
			mapped = 1;
		}
	}
	while (XPending(g->dpy)) {
		XNextEvent(g->dpy, &ev);
		if (ev.type == ConfigureNotify) {
			g->width = ev.xconfigure.width;
			g->height = ev.xconfigure.height;
		}
	}
	create = (create_attribs_fn)glXGetProcAddressARB((const GLubyte *)"glXCreateContextAttribsARB");
	CHECK(create != NULL, "glXCreateContextAttribsARB");
	g->ctx = create ? create(g->dpy, configs[0], NULL, True, ctx_attribs) : NULL;
	CHECK(g->ctx != NULL, "context");
	XFree(vi);
	XFree(configs);
	if (!g->ctx || !glXMakeCurrent(g->dpy, g->win, g->ctx)) {
		CHECK(0, "glXMakeCurrent");
		return -1;
	}
	printf("window %dx%d, GL %s, GLSL %s, renderer %s\n", g->width, g->height, glGetString(GL_VERSION),
	       glGetString(GL_SHADING_LANGUAGE_VERSION), glGetString(GL_RENDERER));
	fflush(stdout);
	return 0;
}

static inline void x64gl_close(struct x64gl *g)
{
	glXMakeCurrent(g->dpy, None, NULL);
	glXDestroyContext(g->dpy, g->ctx);
	XDestroyWindow(g->dpy, g->win);
	XCloseDisplay(g->dpy);
}

static inline void x64gl_check_error(const char *where)
{
	GLenum e = glGetError();

	CHECK(e == GL_NO_ERROR, "GL error 0x%x at %s", e, where);
}

// Draws `frames` frames with draw(); the shim captures the ones the bench
// asks for (NX2_GL_CAPTURE_FRAMES).
static inline void x64gl_run(struct x64gl *g, int frames, void (*draw)(struct x64gl *, int))
{
	for (int f = 1; f <= frames; f++) {
		while (XPending(g->dpy)) {
			XEvent ev;

			XNextEvent(g->dpy, &ev);
			if (ev.type == ConfigureNotify) {
				g->width = ev.xconfigure.width;
				g->height = ev.xconfigure.height;
			}
		}
		draw(g, f);
		glXSwapBuffers(g->dpy, g->win);
	}
}

#endif
