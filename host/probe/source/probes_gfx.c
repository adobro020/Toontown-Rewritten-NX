// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) probe - graphics: EGL configurations, which OpenGL
// contexts OunceVK (Zink over NVK, per Chromium NX's source) gives, their
// strings and limits, a fixed-function triangle in a compatibility context,
// and the Vulkan device. Architecture decision 7 (desktop GL or gl4es) is
// made from these numbers.
//
// The console text screen and the GPU cannot be used at once (ounce-examples
// graphics/opengl/README.md): the screen goes down for the probe.
//
// Everything runs on a thread with a 4 MB stack: Zink's shader compiler
// wants more than a default stack, and an overflow is a fault, which ends
// the process without a word (C1; Chromium NX host_nx.c THREAD_STACK).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GL_GLEXT_PROTOTYPES 1
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <vulkan/vulkan.h>

#include <switch.h>

#include "probes.h"

#ifndef EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR
#define EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR 0x30FD
#endif
#ifndef EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR
#define EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR 0x00000001
#endif
#ifndef EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT_KHR
#define EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT_KHR 0x00000002
#endif

typedef struct {
    const char *id;
    EGLenum api;
    EGLint renderable;
    int major, minor;
    EGLint profile;   // 0: none given
    bool fixed_function;
} ctx_try;

static const ctx_try tries[] = {
    { PROBE_ID("gfx.gl_default"), EGL_OPENGL_API, EGL_OPENGL_BIT, 0, 0, 0, true },
    { PROBE_ID("gfx.gl_compat_2_1"), EGL_OPENGL_API, EGL_OPENGL_BIT, 2, 1, 0, true },
    { PROBE_ID("gfx.gl_compat_3_3"), EGL_OPENGL_API, EGL_OPENGL_BIT, 3, 3,
      EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT_KHR, true },
    { PROBE_ID("gfx.gl_core_4_3"), EGL_OPENGL_API, EGL_OPENGL_BIT, 4, 3,
      EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR, false },
    { PROBE_ID("gfx.gles_3_2"), EGL_OPENGL_ES_API, EGL_OPENGL_ES3_BIT, 3, 2, 0, false },
};

static void gl_strings(jbuf *v, bool core_style)
{
    const char *s;

    s = (const char *)glGetString(GL_VERSION);
    jk_str(v, "GL_VERSION", s);
    s = (const char *)glGetString(GL_RENDERER);
    jk_str(v, "GL_RENDERER", s);
    s = (const char *)glGetString(GL_VENDOR);
    jk_str(v, "GL_VENDOR", s);
    s = (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION);
    jk_str(v, "GL_SHADING_LANGUAGE_VERSION", s);
    GLint max_tex = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_tex);
    jk_int(v, "GL_MAX_TEXTURE_SIZE", max_tex);
    jb_key(v, "extensions");
    jb_arr(v);
    int count = 0;
    if (core_style) {
        GLint n = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &n);
        for (GLint i = 0; i < n; i++) {
            const char *e = (const char *)glGetStringi(GL_EXTENSIONS, (GLuint)i);
            if (e) {
                jb_str(v, e);
                count++;
            }
        }
    } else {
        const char *all = (const char *)glGetString(GL_EXTENSIONS);
        char name[128];
        while (all && *all) {
            size_t n = strcspn(all, " ");
            if (n && n < sizeof(name)) {
                memcpy(name, all, n);
                name[n] = 0;
                jb_str(v, name);
                count++;
            }
            all += n;
            all += strspn(all, " ");
        }
    }
    jb_arr_end(v);
    jk_int(v, "extension_count", count);
    jk_hex(v, "gl_error", glGetError());
}

// A red triangle over a blue clear, with glBegin/glEnd; true if the centre
// pixel reads back red.
static bool fixed_function_triangle(EGLDisplay d, EGLSurface s, jbuf *v)
{
    bool red = false;

    for (int frame = 0; frame < 30; frame++) {
        glViewport(0, 0, 1280, 720);
        glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glBegin(GL_TRIANGLES);
        glColor3f(1.0f, 0.0f, 0.0f);
        glVertex2f(-0.8f, -0.8f);
        glVertex2f(0.8f, -0.8f);
        glVertex2f(0.0f, 0.8f);
        glEnd();
        if (frame == 0) {
            GLubyte px[4] = { 0 };
            glReadPixels(640, 300, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
            red = px[0] > 200 && px[2] < 50;
            jb_key(v, "centre_pixel");
            jb_arr(v);
            for (int i = 0; i < 4; i++)
                jb_int(v, px[i]);
            jb_arr_end(v);
        }
        eglSwapBuffers(d, s);
    }
    jk_hex(v, "draw_gl_error", glGetError());
    return red;
}

static void egl_info(EGLDisplay d)
{
    uint64_t t0 = now_ns();
    jbuf v;

    jb_init(&v);
    jb_obj(&v);
    jk_str(&v, "EGL_VENDOR", eglQueryString(d, EGL_VENDOR));
    jk_str(&v, "EGL_VERSION", eglQueryString(d, EGL_VERSION));
    jk_str(&v, "EGL_CLIENT_APIS", eglQueryString(d, EGL_CLIENT_APIS));
    jk_str(&v, "EGL_EXTENSIONS", eglQueryString(d, EGL_EXTENSIONS));
    EGLint n = 0;
    eglGetConfigs(d, NULL, 0, &n);
    jk_int(&v, "config_count", n);
    EGLConfig cfgs[128];
    EGLint got = 0;
    eglGetConfigs(d, cfgs, n < 128 ? n : 128, &got);
    jk_str(&v, "config_fields",
           "id red green blue alpha depth stencil renderable_type surface_type samples");
    jb_key(&v, "configs");
    jb_arr(&v);
    static const EGLint attrs[] = { EGL_CONFIG_ID,  EGL_RED_SIZE,      EGL_GREEN_SIZE,
                                    EGL_BLUE_SIZE,  EGL_ALPHA_SIZE,    EGL_DEPTH_SIZE,
                                    EGL_STENCIL_SIZE, EGL_RENDERABLE_TYPE, EGL_SURFACE_TYPE,
                                    EGL_SAMPLES };
    for (EGLint i = 0; i < got; i++) {
        jb_arr(&v);
        for (size_t a = 0; a < sizeof(attrs) / sizeof(attrs[0]); a++) {
            EGLint x = 0;
            eglGetConfigAttrib(d, cfgs[i], attrs[a], &x);
            jb_int(&v, x);
        }
        jb_arr_end(&v);
    }
    jb_arr_end(&v);
    jb_end(&v);
    result(PROBE_ID("gfx.egl"), n > 0 ? V_MEASURED : V_FAIL, &v, ms_since(t0), NULL,
           n > 0 ? NULL : "no EGL configuration");
}

static void try_context(EGLDisplay d, const ctx_try *t)
{
    uint64_t t0 = now_ns();
    jbuf v;
    EGLConfig cfg;
    EGLint n = 0;

    jb_init(&v);
    jb_obj(&v);
    stage_begin(t->id);
    if (!eglBindAPI(t->api)) {
        jk_hex(&v, "egl_error", eglGetError());
        stage_end(t->id, -1);
        jb_end(&v);
        result(t->id, V_FAIL, &v, ms_since(t0), NULL, "eglBindAPI failed");
        return;
    }
    const EGLint want[] = { EGL_RENDERABLE_TYPE, t->renderable, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
                            EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24,
                            EGL_STENCIL_SIZE, 8, EGL_NONE };
    if (!eglChooseConfig(d, want, &cfg, 1, &n) || n < 1) {
        jk_hex(&v, "egl_error", eglGetError());
        stage_end(t->id, -1);
        jb_end(&v);
        result(t->id, V_FAIL, &v, ms_since(t0), NULL, "no matching EGL configuration");
        return;
    }
    EGLSurface s = eglCreateWindowSurface(d, cfg, (EGLNativeWindowType)nwindowGetDefault(), NULL);
    if (s == EGL_NO_SURFACE) {
        jk_hex(&v, "egl_error", eglGetError());
        stage_end(t->id, -1);
        jb_end(&v);
        result(t->id, V_FAIL, &v, ms_since(t0), NULL, "eglCreateWindowSurface failed");
        return;
    }
    EGLint attrs[16], k = 0;
    if (t->major) {
        attrs[k++] = EGL_CONTEXT_MAJOR_VERSION_KHR;
        attrs[k++] = t->major;
        attrs[k++] = EGL_CONTEXT_MINOR_VERSION_KHR;
        attrs[k++] = t->minor;
    }
    if (t->profile) {
        attrs[k++] = EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR;
        attrs[k++] = t->profile;
    }
    attrs[k] = EGL_NONE;
    EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, attrs);
    bool ok = c != EGL_NO_CONTEXT;
    jk_bool(&v, "context_created", ok);
    if (!ok)
        jk_hex(&v, "egl_error", eglGetError());
    bool drawn = false, got_core = false;
    if (ok && eglMakeCurrent(d, s, s, c)) {
        GLint profile = 0;
        if (t->api == EGL_OPENGL_API) {
            glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
            jk_int(&v, "GL_CONTEXT_PROFILE_MASK", profile);
            glGetError();   // a 2.x context does not know the query
        }
        // What the context is, not what was asked: on the first hardware
        // run a request with no profile, or for 2.1, came back core, where
        // glGetString(GL_EXTENSIONS) is an error.
        got_core = (profile & GL_CONTEXT_CORE_PROFILE_BIT) != 0;
        gl_strings(&v, t->api == EGL_OPENGL_ES_API || got_core);
        if (t->fixed_function && !got_core) {
            stage_begin("gfx.fixed_function_triangle");
            drawn = fixed_function_triangle(d, s, &v);
            stage_end("gfx.fixed_function_triangle", drawn);
            jk_bool(&v, "fixed_function_triangle", drawn);
        } else {
            glClearColor(0.0f, 0.5f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            eglSwapBuffers(d, s);
        }
        eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    } else if (ok) {
        jk_hex(&v, "make_current_error", eglGetError());
        ok = false;
    }
    if (c != EGL_NO_CONTEXT)
        eglDestroyContext(d, c);
    eglDestroySurface(d, s);
    stage_end(t->id, ok);
    jb_end(&v);
    verdict ver = !ok ? V_FAIL : t->fixed_function ? (drawn ? V_PASS : V_FAIL) : V_MEASURED;
    result(t->id, ver, &v, ms_since(t0),
           t->fixed_function ? "a desktop GL context with fixed-function drawing (the engine uses "
                               "GL up to 2.1, docs/recon/engine-91bff107.md)"
                             : NULL,
           !ok ? "context not available"
           : t->fixed_function && got_core ? "the context came back core: no fixed-function"
                                           : NULL);
}

static void vulkan_info(void)
{
    uint64_t t0 = now_ns();
    jbuf v;
    VkInstance inst = VK_NULL_HANDLE;

    jb_init(&v);
    jb_obj(&v);
    stage_begin("gfx.vulkan");
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                              .pApplicationName = "Toontown-Rewritten-NX probe (unofficial)",
                              .apiVersion = VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                                .pApplicationInfo = &app };
    VkResult vr = vkCreateInstance(&ci, NULL, &inst);
    jk_int(&v, "vkCreateInstance", vr);
    int devices = 0;
    if (vr == VK_SUCCESS) {
        uint32_t n = 0;
        vkEnumeratePhysicalDevices(inst, &n, NULL);
        VkPhysicalDevice pd[4];
        if (n > 4)
            n = 4;
        vkEnumeratePhysicalDevices(inst, &n, pd);
        devices = (int)n;
        jb_key(&v, "devices");
        jb_arr(&v);
        for (uint32_t i = 0; i < n; i++) {
            VkPhysicalDeviceProperties p;
            VkPhysicalDeviceMemoryProperties m;
            vkGetPhysicalDeviceProperties(pd[i], &p);
            vkGetPhysicalDeviceMemoryProperties(pd[i], &m);
            jb_obj(&v);
            jk_str(&v, "deviceName", p.deviceName);
            jb_key(&v, "apiVersion");
            jb_strf(&v, "%u.%u.%u", VK_API_VERSION_MAJOR(p.apiVersion),
                    VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion));
            jk_hex(&v, "driverVersion", p.driverVersion);
            jk_hex(&v, "vendorID", p.vendorID);
            jk_hex(&v, "deviceID", p.deviceID);
            jk_int(&v, "deviceType", p.deviceType);
            jk_uint(&v, "maxImageDimension2D", p.limits.maxImageDimension2D);
            jb_key(&v, "memory_heaps");
            jb_arr(&v);
            for (uint32_t h = 0; h < m.memoryHeapCount; h++)
                jb_uint(&v, m.memoryHeaps[h].size);
            jb_arr_end(&v);
            jb_end(&v);
        }
        jb_arr_end(&v);
        vkDestroyInstance(inst, NULL);
    }
    stage_end("gfx.vulkan", vr);
    jb_end(&v);
    result(PROBE_ID("gfx.vulkan"), devices > 0 ? V_MEASURED : V_FAIL, &v, ms_since(t0), NULL,
           devices > 0 ? NULL : "no Vulkan device");
}

static void gfx_thread(void *arg)
{
    (void)arg;
    uint64_t t0 = now_ns();
    stage_begin("gfx.egl_init");
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint maj = 0, min = 0;
    EGLBoolean ok = d != EGL_NO_DISPLAY && eglInitialize(d, &maj, &min);
    stage_end("gfx.egl_init", ok);
    if (!ok) {
        jbuf v;
        jb_init(&v);
        jb_obj(&v);
        jk_hex(&v, "egl_error", eglGetError());
        jb_end(&v);
        result(PROBE_ID("gfx.egl"), V_FAIL, &v, ms_since(t0), NULL, "eglInitialize failed");
        for (size_t i = 0; i < sizeof(tries) / sizeof(tries[0]); i++)
            result(tries[i].id, V_NOT_RUN, NULL, 0, NULL, "eglInitialize failed");
    } else {
        egl_info(d);
        for (size_t i = 0; i < sizeof(tries) / sizeof(tries[0]); i++)
            try_context(d, &tries[i]);
        eglTerminate(d);
    }
    vulkan_info();
}

void probe_graphics(void)
{
    Thread t;

    say("graphics: the screen goes dark, then a red triangle on blue, then green.\n");
    svcSleepThread(1500000000ULL);
    screen_off();
    Result rc = threadCreate(&t, gfx_thread, NULL, NULL, 4UL << 20, 0x2C, -2);
    if (R_SUCCEEDED(rc) && R_SUCCEEDED(rc = threadStart(&t))) {
        threadWaitForExit(&t);
        threadClose(&t);
    }
    screen_on();
    if (R_FAILED(rc))
        result(PROBE_ID("gfx.egl"), V_NOT_RUN, NULL, 0, NULL, "no thread for graphics (0x%x)", rc);
}
