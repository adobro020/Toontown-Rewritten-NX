// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the login UI on the console (gui_nx.h, ADR 0013).
//
// The toolkit draws every frame into a framebuffer in memory; this file
// shows it as one texture on a full-screen quad with GLES 3 through
// OunceVK's EGL on the default window (the set-up Phase 1's probe ran on
// this console), uploading only the rows that changed. Input is libounce's
// pad and touch screen; text entry is the system keyboard (password mode
// for every secret prompt). Applet hooks give the operation mode and resume.
//
// C1: a fault ends the process without a word, so every risky step (EGL,
// shaders, the first frame, the keyboard, the release) is wrapped in stage
// markers, flushed to the card before it runs.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <dirent.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <switch.h>
#include "frametime.h"
#include "gq.h"
#include "gui_nx.h"
#include "log.h"
#include "tk.h"
#include "ui.h"

#define GUI_STACK (8UL << 20)
// The heartbeat's report of host threads (runtime/host/nx.c).
void gx_know_thread(Handle handle, const char *what) __attribute__((weak));
void gx_forget_thread(Handle handle) __attribute__((weak));

#define GUI_PRIO 0x2C          // above the guest's 0x3B: the UI never waits for Python
#define REPEAT_FIRST_NS 400000000ULL
#define REPEAT_NEXT_NS 120000000ULL
#define GAP_NS 500000000ULL    // a frame this late: the process was stopped (HOME, sleep)

static gq inbound;
static volatile int keyboard_shown;   // a frame that waited for the keyboard is not a slow frame
static const gui_nx_config *conf;
static int result = 0;
// The loading screen (ADR 0031): the handoff answered (gui_nx_run returns),
// the game ended behind it, the UI thread ended, and that thread.
static volatile int handed, game_ended, ui_ended;
static Thread ui_thread;
static int ui_joined;

static EGLDisplay dpy = EGL_NO_DISPLAY;
static EGLSurface surf = EGL_NO_SURFACE;
static EGLContext ctx = EGL_NO_CONTEXT;
static GLuint tex, prog, vao, vbo;
static tk_canvas canvas, shadow;
static int fb_w, fb_h;

static uint64_t now_ns(void) { return armTicksToNs(armGetSystemTick()); }

void gui_nx_prepare(void) { gq_init(&inbound); }

void gui_nx_line(const char *line) { gq_push(&inbound, line, strlen(line), 0); }

void gui_nx_gone(const char *why)
{
    // An empty line with the flag: the end, carrying why.
    gq_push(&inbound, why, strlen(why), GQ_SECRET + 1);
}

// ---- the ui_host -------------------------------------------------------------------
static void host_send(void *c, const char *line, size_t len, int secret)
{
    (void)c;
    conf->send(line, len, secret);
}

static int host_keyboard(void *c, const ui_kbd_request *req, char *out, size_t cap)
{
    SwkbdConfig kbd;
    Result rc;

    (void)c;
    stage_begin("ui-keyboard");
    rc = swkbdCreate(&kbd, 0);
    if (R_FAILED(rc)) {
        stage_end("ui-keyboard", (long)rc);
        log_printf("ui: no system keyboard (0x%x)\n", rc);
        return -1;
    }
    // Password mode for every secret prompt (rule 4). Usernames get the
    // default keyboard: the "user name" preset disables '@', '%' and '\',
    // which could lock out an account's name.
    if (req->mode == UI_KBD_PASSWORD)
        swkbdConfigMakePresetPassword(&kbd);
    else
        swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetHeaderText(&kbd, req->header);
    swkbdConfigSetGuideText(&kbd, req->guide);
    swkbdConfigSetStringLenMax(&kbd, (u32)req->max_length);
    memset(out, 0, cap);
    rc = swkbdShow(&kbd, out, cap);
    swkbdClose(&kbd);
    keyboard_shown = 1;
    stage_end("ui-keyboard", R_SUCCEEDED(rc) ? 0 : (long)rc);
    if (R_FAILED(rc)) {
        gq_wipe(out, cap);
        // Cancel comes back as a failure of the applet's reply.
        return 0;
    }
    return 1;
}

// For gui_nx_report(): frames drawn, and a free-space question to the card
// that has not come back. On the console both runs with a login stopped as
// the update screen opened, which asks the card at once, while the download
// writes to it: these say whether the screen waits there (C1: the log is
// all a silent end leaves).
static volatile uint64_t frames_drawn, free_asked_ns, free_slowest_ns;

static long long host_free(void *c)
{
    FsFileSystem *sd = fsdevGetDeviceFileSystem("sdmc");
    s64 n = 0;
    int ok;
    uint64_t took;

    (void)c;
    free_asked_ns = now_ns();
    ok = sd && R_SUCCEEDED(fsFsGetFreeSpace(sd, "/", &n));
    took = now_ns() - free_asked_ns;
    free_asked_ns = 0;
    if (took > free_slowest_ns)
        free_slowest_ns = took;
    if (took > 500000000ULL)
        log_printf("ui: the card's free space took %llu ms\n", (unsigned long long)(took / 1000000));
    return ok ? (long long)n : -1;
}

void gui_nx_report(void)
{
    static uint64_t last_frames;
    uint64_t frames = frames_drawn, asked = free_asked_ns;

    log_printf("ui: %llu frames since the last report; free space slowest %llu ms\n",
               (unsigned long long)(frames - last_frames), (unsigned long long)(free_slowest_ns / 1000000));
    last_frames = frames;
    free_slowest_ns = 0;
    if (asked)
        log_printf("ui: a free-space question to the card waiting for %llu ms\n",
                   (unsigned long long)((now_ns() - asked) / 1000000));
}

static int host_save_report(void *c, char *where, size_t cap)
{
    (void)c;
    return conf->save_report ? conf->save_report(where, cap) : -1;
}

// Storage use: a walk of the app's own folders (rule 6), on a thread.
static volatile int storage_done;
static long long storage[4];
static Thread storage_thread;

static long long walk(const char *dir, int depth)
{
    long long sum = 0;
    DIR *d = opendir(dir);
    struct dirent *e;
    char path[768];
    struct stat st;

    if (!d)
        return 0;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        if (stat(path, &st))
            continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth < 16)
                sum += walk(path, depth + 1);
        } else {
            sum += st.st_size;
        }
    }
    closedir(d);
    return sum;
}

static void storage_main(void *arg)
{
    static const char *const sub[4] = { "data", "game", "cache", "logs" };
    char dir[512];

    (void)arg;
    for (int i = 0; i < 4; i++) {
        snprintf(dir, sizeof(dir), "%s/%s", conf->app_dir, sub[i]);
        storage[i] = walk(dir, 0);
    }
    __atomic_store_n(&storage_done, 1, __ATOMIC_RELEASE);
}

static void host_storage_start(void *c)
{
    (void)c;
    if (storage_thread.handle) {
        threadWaitForExit(&storage_thread);
        if (gx_forget_thread)
            gx_forget_thread(storage_thread.handle);
        threadClose(&storage_thread);
        memset(&storage_thread, 0, sizeof(storage_thread));
    }
    storage_done = 0;
    if (R_SUCCEEDED(threadCreate(&storage_thread, storage_main, NULL, NULL, 0x10000, 0x3B, -2))) {
        if (gx_know_thread)
            gx_know_thread(storage_thread.handle, "ui storage");
        threadStart(&storage_thread);
    }
}

static int host_storage_poll(void *c, long long out[4])
{
    (void)c;
    if (!__atomic_load_n(&storage_done, __ATOMIC_ACQUIRE))
        return 0;
    memcpy(out, storage, sizeof(storage));
    return 1;
}

static uint64_t host_now(void *c) { (void)c; return now_ns(); }

// The loading screen's lines: the log as written (redacted, log.h's tap).
static int host_log_line(void *c, uint64_t *seq, char *out, size_t cap)
{
    (void)c;
    return log_tap_read(seq, out, cap);
}

static void host_counts(void *c, unsigned long long *blocks, unsigned long long *bytes)
{
    (void)c;
    if (conf->loading_counts)
        conf->loading_counts(blocks, bytes);
}

static int host_display_wanted(void *c)
{
    (void)c;
    return conf->display_wanted ? conf->display_wanted() : 1;
}

// ---- the display ----------------------------------------------------------------------
static const char *const vs_src =
    "#version 300 es\n"
    "layout(location = 0) in vec2 pos;\n"
    "out vec2 uv;\n"
    "void main() {\n"
    "    uv = vec2((pos.x + 1.0) * 0.5, (1.0 - pos.y) * 0.5);\n"   // row 0 of the canvas at the top
    "    gl_Position = vec4(pos, 0.0, 1.0);\n"
    "}\n";
static const char *const fs_src =
    "#version 300 es\n"
    "precision mediump float;\n"
    "in vec2 uv;\n"
    "uniform sampler2D tex;\n"
    "out vec4 color;\n"
    "void main() { color = texture(tex, uv); }\n";

static GLuint shader(GLenum kind, const char *src)
{
    GLuint s = glCreateShader(kind);
    GLint ok = 0;
    char msg[256];

    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glGetShaderInfoLog(s, sizeof(msg), NULL, msg);
        log_printf("ui: shader: %s\n", msg);
    }
    return s;
}

static int display_start(void)
{
    static const EGLint want[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
                                   EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE };
    static const EGLint ctx_attrs[] = { EGL_CONTEXT_MAJOR_VERSION_KHR, 3, EGL_CONTEXT_MINOR_VERSION_KHR, 2,
                                        EGL_NONE };
    static const GLfloat quad[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
    EGLConfig cfg;
    EGLint n = 0;
    s32 w = 0, h = 0;
    Result rc = appletGetDefaultDisplayResolution(&w, &h);
    NWindow *win = nwindowGetDefault();

    // 1080p (the handheld screen, and what the TV gets scaled from), or
    // 720p when the system says so.
    fb_w = R_SUCCEEDED(rc) && h > 0 && h < 1080 ? 1280 : 1920;
    fb_h = fb_w == 1280 ? 720 : 1080;
    log_printf("ui: default display %dx%d (rc 0x%x), %s mode: framebuffer %dx%d\n", (int)w, (int)h, rc,
               appletGetOperationMode() == AppletOperationMode_Console ? "docked" : "handheld", fb_w, fb_h);
    stage_begin("ui-egl");
    nwindowSetDimensions(win, (u32)fb_w, (u32)fb_h);
    dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, NULL, NULL) || !eglBindAPI(EGL_OPENGL_ES_API) ||
        !eglChooseConfig(dpy, want, &cfg, 1, &n) || n < 1) {
        stage_end("ui-egl", (long)eglGetError());
        return -1;
    }
    surf = eglCreateWindowSurface(dpy, cfg, (EGLNativeWindowType)win, NULL);
    if (surf == EGL_NO_SURFACE) {
        stage_end("ui-egl", (long)eglGetError());
        return -1;
    }
    ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attrs);
    if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, surf, surf, ctx)) {
        stage_end("ui-egl", (long)eglGetError());
        return -1;
    }
    eglSwapInterval(dpy, 1);
    stage_end("ui-egl", 0);
    log_printf("ui: GL %s, %s\n", (const char *)glGetString(GL_VERSION), (const char *)glGetString(GL_RENDERER));

    stage_begin("ui-shaders");
    GLuint vs = shader(GL_VERTEX_SHADER, vs_src), fs = shader(GL_FRAGMENT_SHADER, fs_src);
    GLint linked = 0;
    prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    glDeleteShader(vs);
    glDeleteShader(fs);
    stage_end("ui-shaders", linked ? 0 : -1);
    if (!linked)
        return -1;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, fb_w, fb_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "tex"), 0);
    glViewport(0, 0, fb_w, fb_h);
    if (tk_canvas_init(&canvas, fb_w, fb_h) || tk_canvas_init(&shadow, fb_w, fb_h))
        return -1;
    shadow.w = 0;   // nothing uploaded yet: the first frame sends every row
    return glGetError() == GL_NO_ERROR ? 0 : -1;
}

// Sends the rows that changed since the last upload; returns how many.
static int upload(void)
{
    int first, last;

    tk_diff_rows(&canvas, &shadow, &first, &last);
    if (first < 0)
        return 0;
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, first, fb_w, last - first + 1, GL_RGBA, GL_UNSIGNED_BYTE,
                    canvas.px + (size_t)first * (size_t)fb_w);
    shadow.w = fb_w;
    memcpy(shadow.px + (size_t)first * (size_t)fb_w, canvas.px + (size_t)first * (size_t)fb_w,
           (size_t)(last - first + 1) * (size_t)fb_w * 4);
    return last - first + 1;
}

static void draw(void)
{
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    eglSwapBuffers(dpy, surf);
}

// The handover (docs/ui.md, screen 17; ADR 0031): everything the UI holds
// goes when the game asks for the screen (its X display opens), before its
// EGL starts; the game has been loading behind the loading screen.
static void display_release(void)
{
    struct mallinfo before = mallinfo(), after;
    size_t glyphs;

    stage_begin("ui-release");
    glyphs = tk_text_release();
    tk_canvas_free(&canvas);
    tk_canvas_free(&shadow);
    glDeleteTextures(1, &tex);
    glDeleteBuffers(1, &vbo);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(dpy, ctx);
    log_printf("ui: GL context destroyed\n");
    eglDestroySurface(dpy, surf);
    log_printf("ui: window surface destroyed\n");
    eglTerminate(dpy);
    ctx = EGL_NO_CONTEXT;
    surf = EGL_NO_SURFACE;
    dpy = EGL_NO_DISPLAY;
    after = mallinfo();
    stage_end("ui-release", 0);
    log_printf("ui: released: fonts (%zu KB of glyphs), framebuffers (%d KB), texture, GL context, window "
               "surface; host heap in use %zu KB -> %zu KB (%ld KB freed)\n",
               glyphs / 1024, fb_w * fb_h * 4 * 2 / 1024, (size_t)before.uordblks / 1024,
               (size_t)after.uordblks / 1024, ((long)before.uordblks - (long)after.uordblks) / 1024);
}

// ---- input ------------------------------------------------------------------------
static PadState pad;
static int touch_down, touch_x, touch_y, touch_raw_logged, touch_native;
static uint64_t held_since, repeat_at;
static u64 held_dir;

static void send_input(ui *u, tk_input_kind k, int x, int y)
{
    tk_input in = { .kind = k, .x = x, .y = y };

    ui_input(u, &in);
}

static void read_pad(ui *u, uint64_t t)
{
    static const struct {
        u64 mask;
        tk_input_kind kind;
    } map[] = {
        { HidNpadButton_Up | HidNpadButton_StickLUp, TK_IN_UP },
        { HidNpadButton_Down | HidNpadButton_StickLDown, TK_IN_DOWN },
        { HidNpadButton_Left | HidNpadButton_StickLLeft, TK_IN_LEFT },
        { HidNpadButton_Right | HidNpadButton_StickLRight, TK_IN_RIGHT },
        { HidNpadButton_A, TK_IN_A },
        { HidNpadButton_B, TK_IN_B },
        { HidNpadButton_Plus, TK_IN_PLUS },
        { HidNpadButton_Minus, TK_IN_MINUS },
    };
    u64 down, held;

    padUpdate(&pad);
    down = padGetButtonsDown(&pad);
    held = padGetButtons(&pad);
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (down & map[i].mask) {
            send_input(u, map[i].kind, 0, 0);
            if (i < 4) {
                held_dir = map[i].mask;
                held_since = t;
                repeat_at = t + REPEAT_FIRST_NS;
            }
        }
    // A direction held down repeats.
    if (held_dir && (held & held_dir) && t >= repeat_at) {
        for (size_t i = 0; i < 4; i++)
            if (map[i].mask == held_dir)
                send_input(u, map[i].kind, 0, 0);
        repeat_at = t + REPEAT_NEXT_NS;
    } else if (held_dir && !(held & held_dir)) {
        held_dir = 0;
    }
    (void)held_since;
}

// Touch: the Switch 1 range is 1280x720; a coordinate beyond it means the
// Switch 2's native 1920x1080 (not measured yet: the first points are
// logged so the hardware log settles it).
static void read_touch(ui *u)
{
    HidTouchScreenState st = { 0 };
    int x, y;

    if (!hidGetTouchScreenStates(&st, 1))
        return;
    if (st.count <= 0) {
        if (touch_down) {
            send_input(u, TK_IN_TOUCH_UP, touch_x, touch_y);
            touch_down = 0;
        }
        return;
    }
    if (!touch_native && (st.touches[0].x > 1280 || st.touches[0].y > 720)) {
        touch_native = 1;
        log_printf("ui: touch coordinates beyond 1280x720: the native 1920x1080 range\n");
    }
    if (touch_raw_logged < 5 && !touch_down) {
        touch_raw_logged++;
        log_printf("ui: touch raw %u,%u\n", st.touches[0].x, st.touches[0].y);
    }
    int range_w = touch_native ? 1920 : 1280, range_h = touch_native ? 1080 : 720;
    x = (int)((long)st.touches[0].x * fb_w / range_w);
    y = (int)((long)st.touches[0].y * fb_h / range_h);
    if (!touch_down) {
        touch_down = 1;
        send_input(u, TK_IN_TOUCH_DOWN, x, y);
    } else if (x != touch_x || y != touch_y) {
        send_input(u, TK_IN_TOUCH_MOVE, x, y);
    }
    touch_x = x;
    touch_y = y;
}

// ---- lifecycle ----------------------------------------------------------------------
static volatile int mode_changed, resumed;

static void on_applet(AppletHookType hook, void *param)
{
    (void)param;
    if (hook == AppletHookType_OnOperationMode || hook == AppletHookType_OnPerformanceMode)
        mode_changed = 1;
    else if (hook == AppletHookType_OnResume)
        resumed = 1;
}

static int dark_setting(void)
{
    ColorSetId id = ColorSetId_Dark;
    Result rc = setsysInitialize();

    // Read only (rule 6: the app never changes a system setting).
    if (R_SUCCEEDED(rc)) {
        rc = setsysGetColorSetId(&id);
        setsysExit();
    }
    log_printf("ui: console colour setting %s (rc 0x%x)\n",
               R_FAILED(rc) ? "unreadable: dark" : id == ColorSetId_Light ? "light" : "dark", rc);
    return R_FAILED(rc) || id != ColorSetId_Light;
}

static void gui_main(void *arg)
{
    AppletHookCookie cookie;
    frametime ft;
    char line[256];
    ui *u;
    uint64_t last;
    int frames = 0;

    (void)arg;
    result = -1;
    if (display_start()) {
        log_printf("ui: the display could not start\n");
        ui_ended = 1;
        return;
    }
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    hidInitializeTouchScreen();
    appletHook(&cookie, on_applet, NULL);
    ui_host host = { .send = host_send, .keyboard = host_keyboard, .free_space = host_free,
                     .storage_start = host_storage_start, .storage_poll = host_storage_poll, .now_ns = host_now,
                     .save_report = host_save_report, .log_line = host_log_line, .loading_counts = host_counts,
                     .display_wanted = host_display_wanted };
    char data_dir[512];
    snprintf(data_dir, sizeof(data_dir), "%s/data", conf->app_dir);
    ui_config cfg = { .width = fb_w, .height = fb_h, .dark = dark_setting(), .data_dir = data_dir,
                      .version = conf->version, .project_url = "https://github.com/adobro020/Toontown-Rewritten-NX",
                      .last_session = conf->last_session };
    u = ui_create(&host, &cfg);
    if (!u) {
        log_printf("ui: no fonts\n");
        ui_ended = 1;
        return;
    }
    result = 0;
    last = now_ns();
    ft_init(&ft, last);
    // After the handoff the main thread runs appletMainLoop() (it is not for
    // two threads at once); this loop ends with the release, or the close
    // after the game stopped, or the process.
    while (handed || appletMainLoop()) {
        uint64_t t = now_ns();
        gq_item *it;

        frames_drawn++;
        if (t - last > GAP_NS || resumed) {
            // HOME or sleep stopped the process (Budgets 7): redraw all.
            ui_resumed(u, t - last);
            shadow.w = 0;
            resumed = 0;
        }
        if (mode_changed) {
            mode_changed = 0;
            log_printf("ui: operation mode now %s; framebuffer kept at %dx%d\n",
                       appletGetOperationMode() == AppletOperationMode_Console ? "docked" : "handheld", fb_w,
                       fb_h);
            shadow.w = 0;
            ui_resize(u, fb_w, fb_h);
        }
        read_pad(u, t);
        read_touch(u);
        if (keyboard_shown) {
            // The keyboard had the screen: time from here, as after a pause.
            keyboard_shown = 0;
            ft.last_ns = now_ns();
            shadow.w = 0;
        }
        while ((it = gq_pop(&inbound))) {
            if (it->flags == GQ_SECRET + 1)
                ui_guest_gone(u, it->text);
            else
                ui_guest_line(u, it->text, it->len);
            gq_free(it);
        }
        if (game_ended == 1) {
            game_ended = 2;
            ui_game_ended(u);
        }
        int flags = ui_tick(u);
        if (flags & UI_QUIT) {
            log_printf("ui: quit\n");
            break;
        }
        if (!handed && ui_handoff_answered(u)) {
            // The game starts behind the loading screen: gui_nx_run returns.
            log_printf("ui: handoff answered; the loading screen stays up\n");
            log_flush();
            handed = 1;
        }
        if (flags & UI_REDRAW) {
            uint64_t d0 = now_ns();
            ui_render(u, &canvas);
            upload();
            ft_draw(&ft, now_ns() - d0);
        }
        if (!frames)
            stage_begin("ui-first-frame");
        draw();
        if (!frames++)
            stage_end("ui-first-frame", (long)glGetError());
        last = now_ns();
        ft_frame(&ft, last, !strcmp(ui_screen_name(u), "update"));
        ui_set_frame_text(u, ft_text(&ft));
        if (ft_window(&ft, last, ui_screen_name(u), line, sizeof(line)))
            log_printf("%s", line);
        if (flags & UI_RELEASE) {
            ft_summary(&ft, line, sizeof(line), 0);
            log_printf("%s", line);
            ft_summary(&ft, line, sizeof(line), 1);
            log_printf("%s", line);
            appletUnhook(&cookie);
            display_release();
            ui_released(u);
            ui_destroy(u);
            result = 1;
            log_flush();
            ui_ended = 1;
            // The game's EGL waits for this (nx_av.c acquire()).
            if (conf->display_released)
                conf->display_released();
            return;
        }
    }
    ft_summary(&ft, line, sizeof(line), 0);
    log_printf("%s", line);
    appletUnhook(&cookie);
    result = 0;
    ui_ended = 1;
}

static void join_ui(void)
{
    if (ui_joined)
        return;
    threadWaitForExit(&ui_thread);
    if (gx_forget_thread)
        gx_forget_thread(ui_thread.handle);
    threadClose(&ui_thread);
    ui_joined = 1;
}

int gui_nx_run(const gui_nx_config *cfg)
{
    Result rc;

    conf = cfg;
    rc = threadCreate(&ui_thread, gui_main, NULL, NULL, GUI_STACK, GUI_PRIO, -2);
    if (R_FAILED(rc)) {
        log_printf("ui: no thread for the UI (0x%x)\n", rc);
        return -1;
    }
    if (gx_know_thread)
        gx_know_thread(ui_thread.handle, "ui");
    threadStart(&ui_thread);
    while (!handed && !ui_ended)
        svcSleepThread(10000000ULL);
    if (handed)
        return 1;
    join_ui();
    return result;
}

int gui_nx_poll_end(void)
{
    if (!ui_ended)
        return -1;
    join_ui();
    return result;
}

void gui_nx_game_ended(void)
{
    if (!game_ended)
        game_ended = 1;
}
