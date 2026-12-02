// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - the gl namespace of the bridge (Phase 8, ADR 0015):
// EGL for the guest's GLX shim. The same file serves the bench (Mesa's EGL
// without a display, llvmpipe, the window a pbuffer) and the console
// (OunceVK's EGL on the default window, Zink over NVK).
//
// What is here is what happens a few times per frame at most: contexts,
// surfaces, make-current, swap. The GL calls themselves never come through
// the bridge: the shim asks gx for each host function by name
// (host_symbol -> bridge_symbol -> gl_resolve) and calls it directly through
// gx_hostcall on its own thread, with the context current there. No lock and
// no copy on that path (the PR's review note; docs/display-audio-input.md).
//
// Every context is a desktop GL compatibility context, whatever the program
// asked for (Budgets item 4: a request with no profile, or for 2.1, comes back
// core on the console, where the engine's fixed-function calls fail).
//
// C1: a fault ends the process on the console without a word, so EGL's first
// use is wrapped in stage markers.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <stdio.h>
#include <string.h>
#include "bridge.h"
#include "av.h"
#include "gx.h"
#include "log.h"
#include "../../guest/shims/nx2host.h"

#ifndef EGL_PLATFORM_SURFACELESS_MESA
#define EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#endif
#ifndef EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR
#define EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR 0x30FD
#endif
#ifndef EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT_KHR
#define EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT_KHR 0x00000002
#endif

#define E_NOSYS 38
#define E_INVAL 22
#define E_NOMEM 12
#define E_IO 5
#define MAX_CONTEXTS 32
#define MAX_SURFACES 32
#define GL_RENDERER_ENUM 0x1F01
#define GL_VERSION_ENUM 0x1F02

static const struct gl_platform *plat;
static struct host_lock *lock;
static int state;                 // 0 not started, 1 ready, -1 failed
static EGLDisplay dpy = EGL_NO_DISPLAY;
static EGLConfig config;
static EGLContext contexts[MAX_CONTEXTS];
static EGLSurface surfaces[MAX_SURFACES];   // [NX2HOST_GL_WINDOW]: the window
static uint32_t window_w, window_h;
static uint64_t frames;
static char renderer[128];
static uint32_t version;
static int interval = 1;

// The names the resolver gave out, for the call log (gl_name()).
#define NAMES 4096
static struct {
	void *fn;
	char name[60];
} names[NAMES];
static size_t name_count;

static void (*glGetIntegerv_p)(unsigned, int *);
static void (*glFinish_p)(void);
static const unsigned char *(*glGetString_p)(unsigned);

static int start(void)
{
	static const EGLint want[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
				       EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8,
				       EGL_SURFACE_TYPE, 0, EGL_NONE };
	EGLint attrs[sizeof(want) / sizeof(want[0])];
	EGLint n = 0, major = 0, minor = 0;
	uint32_t hz = 0, docked = 0, serial = 0;

	if (state)
		return state > 0 ? 0 : -1;
	state = -1;
	if (!plat)
		return -1;
	if (plat->acquire && plat->acquire())
		return -1;
	stage_begin("gl-egl");
	if (plat->surfaceless) {
		PFNEGLGETPLATFORMDISPLAYEXTPROC get =
			(PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");

		dpy = get ? get(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL) : EGL_NO_DISPLAY;
	} else {
		dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	}
	memcpy(attrs, want, sizeof(want));
	// The window is a pbuffer on the bench, the console's window there.
	attrs[sizeof(want) / sizeof(want[0]) - 2] = plat->surfaceless ? EGL_PBUFFER_BIT : EGL_WINDOW_BIT;
	if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_API) ||
	    !eglChooseConfig(dpy, attrs, &config, 1, &n) || n < 1) {
		stage_end("gl-egl", (long)eglGetError());
		log_printf("gl: no EGL display or configuration (0x%x)\n", eglGetError());
		return -1;
	}
	plat->mode(&window_w, &window_h, &hz, &docked, &serial);
	if (plat->surfaceless) {
		const EGLint pb[] = { EGL_WIDTH, (EGLint)window_w, EGL_HEIGHT, (EGLint)window_h, EGL_NONE };

		surfaces[NX2HOST_GL_WINDOW] = eglCreatePbufferSurface(dpy, config, pb);
	} else {
		surfaces[NX2HOST_GL_WINDOW] =
			eglCreateWindowSurface(dpy, config, (EGLNativeWindowType)plat->window(), NULL);
	}
	if (surfaces[NX2HOST_GL_WINDOW] == EGL_NO_SURFACE) {
		stage_end("gl-egl", (long)eglGetError());
		log_printf("gl: no window surface (0x%x)\n", eglGetError());
		return -1;
	}
	stage_end("gl-egl", 0);
	log_printf("gl: EGL %d.%d (%s), window %ux%u%s\n", major, minor, eglQueryString(dpy, EGL_VENDOR), window_w,
		   window_h, plat->surfaceless ? " (pbuffer)" : "");
	glGetIntegerv_p = (void (*)(unsigned, int *))eglGetProcAddress("glGetIntegerv");
	glGetString_p = (const unsigned char *(*)(unsigned))eglGetProcAddress("glGetString");
	glFinish_p = (void (*)(void))eglGetProcAddress("glFinish");
	state = 1;
	return 0;
}

int gl_ready(void)
{
	int rc;

	if (!lock)
		return -1;
	host_lock_acquire(lock);
	rc = start();
	host_lock_release(lock);
	return rc;
}

void *gl_resolve(const char *name)
{
	void *fn;

	if (gl_ready())
		return NULL;
	fn = (void *)eglGetProcAddress(name);
	if (fn) {
		host_lock_acquire(lock);
		if (name_count < NAMES) {
			names[name_count].fn = fn;
			snprintf(names[name_count].name, sizeof(names[0].name), "%s", name);
			name_count++;
		}
		host_lock_release(lock);
	}
	return fn;
}

const char *gl_name(void *fn)
{
	// Read without the lock: entries are only ever appended, and a name a
	// trace misses is a "?" in a debugging log.
	for (size_t i = 0; i < name_count; i++)
		if (names[i].fn == fn)
			return names[i].name;
	return NULL;
}

uint64_t gl_frames(void)
{
	return frames;
}

static uint32_t read_u32(const void *in, size_t in_len)
{
	uint32_t v = 0;

	if (in_len >= sizeof(v))
		memcpy(&v, in, sizeof(v));
	return v;
}

static long gl_info(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_gl_info info;
	uint32_t w = 0, h = 0, hz = 0, docked = 0, serial = 0;

	(void)in;
	(void)in_len;
	if (gl_ready())
		return -E_IO;
	memset(&info, 0, sizeof(info));
	info.size = sizeof(info);
	plat->mode(&w, &h, &hz, &docked, &serial);
	info.width = w;
	info.height = h;
	info.refresh_hz = hz;
	info.docked = docked;
	info.serial = serial;
	info.version = version;
	memcpy(info.renderer, renderer, sizeof(info.renderer));
	if (out_len > sizeof(info))
		out_len = sizeof(info);
	memcpy(out, &info, out_len);
	return 0;
}

static long gl_context(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_gl_context req;
	EGLint attrs[] = { EGL_CONTEXT_MAJOR_VERSION_KHR, 3, EGL_CONTEXT_MINOR_VERSION_KHR, 3,
			   EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR, EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT_KHR,
			   EGL_NONE };
	EGLContext share = EGL_NO_CONTEXT, c;
	long id = -E_NOMEM;

	(void)out;
	(void)out_len;
	if (in_len < sizeof(req))
		return -E_INVAL;
	memcpy(&req, in, sizeof(req));
	if (gl_ready())
		return -E_IO;
	host_lock_acquire(lock);
	if (req.share && req.share < MAX_CONTEXTS)
		share = contexts[req.share];
	eglBindAPI(EGL_OPENGL_API);
	c = eglCreateContext(dpy, config, share, attrs);
	if (c == EGL_NO_CONTEXT) {
		log_printf("gl: no context for a request of %u.%u flags %#x (0x%x)\n", req.major, req.minor, req.flags,
			   eglGetError());
		id = -E_IO;
	} else {
		for (int i = 1; i < MAX_CONTEXTS; i++)
			if (!contexts[i]) {
				contexts[i] = c;
				id = i;
				break;
			}
		if (id < 0)
			eglDestroyContext(dpy, c);
		else
			log_printf("gl: context %ld (asked for %u.%u, flags %#x; given compatibility%s)\n", id,
				   req.major, req.minor, req.flags, share ? ", shared" : "");
	}
	host_lock_release(lock);
	return id;
}

static long gl_context_free(const void *in, size_t in_len, void *out, size_t out_len)
{
	uint32_t id = read_u32(in, in_len);

	(void)out;
	(void)out_len;
	if (state <= 0 || !id || id >= MAX_CONTEXTS || !contexts[id])
		return -E_INVAL;
	host_lock_acquire(lock);
	// EGL keeps a context current elsewhere alive until it is released.
	eglDestroyContext(dpy, contexts[id]);
	contexts[id] = NULL;
	host_lock_release(lock);
	return 0;
}

static long gl_surface(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_gl_surface req;
	EGLSurface s;
	long id = -E_NOMEM;

	(void)out;
	(void)out_len;
	if (in_len < sizeof(req))
		return -E_INVAL;
	memcpy(&req, in, sizeof(req));
	if (gl_ready())
		return -E_IO;
	if (!req.width || !req.height || req.width > 16384 || req.height > 16384)
		return -E_INVAL;
	host_lock_acquire(lock);
	{
		const EGLint pb[] = { EGL_WIDTH, (EGLint)req.width, EGL_HEIGHT, (EGLint)req.height, EGL_NONE };

		// An off-screen buffer (GLX pbuffer or pixmap). On the console the
		// configuration is a window's; Mesa gives pbuffers from it too.
		s = eglCreatePbufferSurface(dpy, config, pb);
	}
	if (s == EGL_NO_SURFACE) {
		id = -E_IO;
	} else {
		for (int i = NX2HOST_GL_WINDOW + 1; i < MAX_SURFACES; i++)
			if (!surfaces[i]) {
				surfaces[i] = s;
				id = i;
				break;
			}
		if (id < 0)
			eglDestroySurface(dpy, s);
	}
	host_lock_release(lock);
	return id;
}

static long gl_surface_free(const void *in, size_t in_len, void *out, size_t out_len)
{
	uint32_t id = read_u32(in, in_len);

	(void)out;
	(void)out_len;
	if (state <= 0 || id <= NX2HOST_GL_WINDOW || id >= MAX_SURFACES || !surfaces[id])
		return -E_INVAL;
	host_lock_acquire(lock);
	eglDestroySurface(dpy, surfaces[id]);
	surfaces[id] = NULL;
	host_lock_release(lock);
	return 0;
}

// On the calling thread (a guest thread's host thread: gx_hostcall), as EGL
// binds a context to a thread.
static long gl_make_current(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_gl_current req;
	EGLContext c = EGL_NO_CONTEXT;
	EGLSurface d = EGL_NO_SURFACE, r = EGL_NO_SURFACE;

	(void)out;
	(void)out_len;
	if (in_len < sizeof(req))
		return -E_INVAL;
	memcpy(&req, in, sizeof(req));
	if (state <= 0)
		return -E_IO;
	if (req.context >= MAX_CONTEXTS || req.draw >= MAX_SURFACES || req.read >= MAX_SURFACES)
		return -E_INVAL;
	if (req.context) {
		c = contexts[req.context];
		d = req.draw ? surfaces[req.draw] : EGL_NO_SURFACE;
		r = req.read ? surfaces[req.read] : EGL_NO_SURFACE;
		if (!c || (req.draw && !d) || (req.read && !r))
			return -E_INVAL;
	}
	eglBindAPI(EGL_OPENGL_API);
	if (!eglMakeCurrent(dpy, d, r, c)) {
		log_printf("gl: make current %u (%u, %u) failed (0x%x)\n", req.context, req.draw, req.read,
			   eglGetError());
		return -E_IO;
	}
	if (c != EGL_NO_CONTEXT && !version && glGetIntegerv_p && glGetString_p) {
		int maj = 0, min = 0;
		const unsigned char *r_str = glGetString_p(GL_RENDERER_ENUM);
		const unsigned char *v_str = glGetString_p(GL_VERSION_ENUM);

		glGetIntegerv_p(0x821B /* GL_MAJOR_VERSION */, &maj);
		glGetIntegerv_p(0x821C /* GL_MINOR_VERSION */, &min);
		version = (uint32_t)(maj * 10 + min);
		snprintf(renderer, sizeof(renderer), "%s", r_str ? (const char *)r_str : "?");
		log_printf("gl: GL %s, renderer %s\n", v_str ? (const char *)v_str : "?", renderer);
		if (c != EGL_NO_CONTEXT && d == surfaces[NX2HOST_GL_WINDOW])
			eglSwapInterval(dpy, interval);
	}
	return 0;
}

static long gl_swap(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_gl_swap ans = { sizeof(ans), 0, 0, 0 };
	uint32_t id = read_u32(in, in_len);

	if (state <= 0 || !id || id >= MAX_SURFACES || !surfaces[id])
		return -E_INVAL;
	// The bench's window is a pbuffer, whose swap does nothing: finish the
	// frame, so the frame rate counts its drawing as the console's does.
	if (plat->surfaceless && id == NX2HOST_GL_WINDOW && glFinish_p)
		glFinish_p();
	if (!eglSwapBuffers(dpy, surfaces[id]))
		return -E_IO;
	if (id == NX2HOST_GL_WINDOW)
		ans.frame = __atomic_add_fetch(&frames, 1, __ATOMIC_RELAXED);
	ans.ns = host_now_ns();
	if (out_len > sizeof(ans))
		out_len = sizeof(ans);
	memcpy(out, &ans, out_len);
	return 0;
}

static long gl_interval(const void *in, size_t in_len, void *out, size_t out_len)
{
	int32_t v = (int32_t)read_u32(in, in_len);

	(void)out;
	(void)out_len;
	if (state <= 0 || v < 0 || v > 4)
		return -E_INVAL;
	interval = v;
	// Applies to the surface current on this thread (EGL's rule).
	return eglSwapInterval(dpy, v) ? 0 : -E_IO;
}

// The program is replaced (execve): what it held goes with it.
static void gl_on_exec(void)
{
	if (state <= 0)
		return;
	host_lock_acquire(lock);
	eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	for (int i = 1; i < MAX_CONTEXTS; i++)
		if (contexts[i]) {
			eglDestroyContext(dpy, contexts[i]);
			contexts[i] = NULL;
		}
	for (int i = NX2HOST_GL_WINDOW + 1; i < MAX_SURFACES; i++)
		if (surfaces[i]) {
			eglDestroySurface(dpy, surfaces[i]);
			surfaces[i] = NULL;
		}
	host_lock_release(lock);
	log_printf("gl: %llu frames on the window\n", (unsigned long long)frames);
}

void gl_service_init(const struct gl_platform *p)
{
	plat = p;
	lock = host_lock_new();
	bridge_register(NX2HOST_GL, NX2HOST_GL_INFO, 1, gl_info);
	bridge_register(NX2HOST_GL, NX2HOST_GL_CONTEXT, 1, gl_context);
	bridge_register(NX2HOST_GL, NX2HOST_GL_CONTEXT_FREE, 1, gl_context_free);
	bridge_register(NX2HOST_GL, NX2HOST_GL_SURFACE, 1, gl_surface);
	bridge_register(NX2HOST_GL, NX2HOST_GL_SURFACE_FREE, 1, gl_surface_free);
	bridge_register(NX2HOST_GL, NX2HOST_GL_MAKE_CURRENT, 1, gl_make_current);
	bridge_register(NX2HOST_GL, NX2HOST_GL_SWAP, 1, gl_swap);
	bridge_register(NX2HOST_GL, NX2HOST_GL_INTERVAL, 1, gl_interval);
	bridge_on_exec_register(NX2HOST_GL, gl_on_exec);
	bridge_set_resolver(gl_resolve);
}

void gl_service_release(void)
{
	if (state <= 0)
		return;
	gl_on_exec();
	eglDestroySurface(dpy, surfaces[NX2HOST_GL_WINDOW]);
	surfaces[NX2HOST_GL_WINDOW] = NULL;
	eglTerminate(dpy);
	dpy = EGL_NO_DISPLAY;
	state = 0;
}
