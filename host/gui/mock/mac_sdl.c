// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - the login UI in a window on the Mac (SDL2): the
// same UI code as the console, the mock bridge in place of gx (ADR 0013).
//
//   ttr-nx2-gui [--stdio] [--replay FILE.scn] [--data DIR] [--light] [--720]
//
//   --stdio    the guest's lines on stdin, the UI's on stdout:
//              tools/gui_session.py runs the real adapter and the fake TTR
//              API and relays (make gui-mac-run);
//   --replay   plays the `guest` lines of a scenario, one every 0.4 s.
//
// Keys: arrows, Return or Space (A), Escape or Backspace (B), + and -;
// the mouse is the touch screen. F5 docks and undocks (1080p <-> 720p),
// F6 switches light and dark, F7 stands for HOME or sleep (20 s).
// The keyboard mock stands in for the system keyboard: it masks what is
// typed in password mode, as the system's does.
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include <SDL.h>
#include <SDL_syswm.h>
#ifdef __APPLE__
#include <objc/message.h>
#include <objc/runtime.h>
#endif
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../frametime.h"
#include "../gq.h"
#include "../ui.h"
#include "log.h"

static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;
static tk_canvas canvas;
static int fb_w = 1920, fb_h = 1080, dark = 1, use_stdio;
static gq inbound;
static ui *the_ui;

static uint64_t mono(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static uint64_t t0;
static uint64_t log_clock(void) { return mono() - t0; }
static uint64_t host_now(void *ctx) { (void)ctx; return mono(); }

/* Started from a terminal (make bench-play, gui-mac-run) the program is not
   an app bundle: macOS left its window behind the terminal, or on another
   desktop, and the person saw nothing. Move the window to the desktop in
   use when the app is activated (NSWindowCollectionBehaviorMoveToActiveSpace,
   1 << 1), and let it stand over another app's full-screen desktop
   (FullScreenAuxiliary, 1 << 8): with Chrome full screen on the live view's
   page the window showed for half a second and was moved away. */
static void bring_forward(SDL_Window *w)
{
#ifdef __APPLE__
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (SDL_GetWindowWMInfo(w, &info) && info.subsystem == SDL_SYSWM_COCOA) {
        id nswin = (id)info.info.cocoa.window;
        id app = ((id (*)(id, SEL))objc_msgSend)((id)objc_getClass("NSApplication"),
                                                 sel_registerName("sharedApplication"));
        ((void (*)(id, SEL, unsigned long))objc_msgSend)(nswin, sel_registerName("setCollectionBehavior:"),
                                                         (1UL << 1) | (1UL << 8));
        ((void (*)(id, SEL, BOOL))objc_msgSend)(app, sel_registerName("activateIgnoringOtherApps:"), YES);
        ((void (*)(id, SEL, id))objc_msgSend)(nswin, sel_registerName("makeKeyAndOrderFront:"), nil);
    }
#endif
    SDL_RaiseWindow(w);
}

static void make_texture(void)
{
    if (tex)
        SDL_DestroyTexture(tex);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, fb_w, fb_h);
    SDL_RenderSetLogicalSize(ren, fb_w, fb_h);
}

static void present(const tk_canvas *c)
{
    SDL_UpdateTexture(tex, NULL, c->px, c->w * 4);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, NULL, NULL);
    SDL_RenderPresent(ren);
}

static void host_send(void *ctx, const char *line, size_t len, int secret)
{
    (void)ctx;
    if (use_stdio) {
        fwrite(line, 1, len, stdout);
        fputc('\n', stdout);
        fflush(stdout);
    }
    if (secret)
        log_printf("mac: -> (a secret answer, not shown)\n");
    else
        log_printf("mac: -> %.*s\n", (int)len, line);
}

// The system keyboard's stand-in: a panel over the dimmed screen.
static int host_keyboard(void *ctx, const ui_kbd_request *req, char *out, size_t cap)
{
    char text[1024] = "", shown[1024];
    tk_canvas c;
    const tk_theme *t = dark ? &tk_dark : &tk_light;
    int done = -1;

    (void)ctx;
    if (tk_canvas_init(&c, fb_w, fb_h))
        return -1;
    SDL_StartTextInput();
    while (done < 0) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT)
                done = 0;
            else if (ev.type == SDL_TEXTINPUT && strlen(text) + strlen(ev.text.text) < (size_t)req->max_length + 1 &&
                     strlen(text) + strlen(ev.text.text) < sizeof(text))
                strcat(text, ev.text.text);
            else if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_BACKSPACE && text[0])
                text[strlen(text) - 1] = 0;
            else if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_RETURN)
                done = 1;
            else if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE)
                done = 0;
        }
        memcpy(c.px, canvas.px, (size_t)fb_w * (size_t)fb_h * 4);
        for (size_t i = 0; i < (size_t)fb_w * (size_t)fb_h; i++)
            c.px[i] = (c.px[i] >> 2 & 0x3F3F3F) | 0xFF000000u;   // dimmed
        int s = fb_h, x = 160 * s / 1080, y = 300 * s / 1080, w = fb_w - 2 * x, h = 420 * s / 1080;
        int px = 32 * s / 1080;
        tk_round_rect(&c, x, y, w, h, 24 * s / 1080, t->surface);
        tk_text(&c, TK_BOLD, 40 * s / 1080, x + 40 * s / 1080, y + 32 * s / 1080, req->header,
                (int)strlen(req->header), t->text);
        tk_text(&c, TK_REGULAR, px, x + 40 * s / 1080, y + 100 * s / 1080, req->guide, (int)strlen(req->guide),
                t->muted);
        size_t n = strlen(text);
        if (req->mode == UI_KBD_PASSWORD) {
            memset(shown, '*', n);   // the system keyboard's own masking
            shown[n] = 0;
        } else {
            snprintf(shown, sizeof(shown), "%s", text);
        }
        tk_round_rect(&c, x + 40 * s / 1080, y + 170 * s / 1080, w - 80 * s / 1080, 90 * s / 1080, 12, t->bg);
        tk_text(&c, TK_REGULAR, px, x + 64 * s / 1080, y + 192 * s / 1080, shown, (int)strlen(shown), t->text);
        const char *help = "Mock keyboard (the console shows its own). Return: OK. Escape: Cancel.";
        tk_text(&c, TK_REGULAR, 28 * s / 1080, x + 40 * s / 1080, y + 300 * s / 1080, help, (int)strlen(help),
                t->muted);
        gq_wipe(shown, sizeof(shown));
        present(&c);
        SDL_Delay(16);
    }
    SDL_StopTextInput();
    if (done == 1)
        snprintf(out, cap, "%s", text);
    gq_wipe(text, sizeof(text));
    gq_wipe(c.px, (size_t)fb_w * (size_t)fb_h * 4);
    tk_canvas_free(&c);
    return done;
}

static long long host_free(void *ctx) { (void)ctx; return 23456789012LL; }
static void host_storage_start(void *ctx) { (void)ctx; }
static int host_storage_poll(void *ctx, long long out[4])
{
    (void)ctx;
    out[0] = 4096;
    out[1] = 210644610;
    out[2] = 1048576;
    out[3] = 65536;
    return 1;
}

static void *stdin_reader(void *arg)
{
    char line[17000];

    (void)arg;
    while (fgets(line, sizeof(line), stdin)) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
            line[--n] = 0;
        gq_push(&inbound, line, n, 0);
    }
    gq_push(&inbound, "", 0, 1);
    return NULL;
}

static const char *replay_file;
static void *replayer(void *arg)
{
    FILE *f = fopen(replay_file, "r");
    char line[17000];

    (void)arg;
    if (!f)
        return NULL;
    while (fgets(line, sizeof(line), f)) {
        size_t n = strlen(line);
        while (n && line[n - 1] == '\n')
            line[--n] = 0;
        if (!strncmp(line, "guest ", 6)) {
            usleep(400000);
            gq_push(&inbound, line + 6, n - 6, 0);
        }
    }
    fclose(f);
    return NULL;
}

static tk_input_kind key_input(SDL_Keycode k)
{
    switch (k) {
    case SDLK_UP: return TK_IN_UP;
    case SDLK_DOWN: return TK_IN_DOWN;
    case SDLK_LEFT: return TK_IN_LEFT;
    case SDLK_RIGHT: return TK_IN_RIGHT;
    case SDLK_RETURN:
    case SDLK_SPACE: return TK_IN_A;
    case SDLK_ESCAPE:
    case SDLK_BACKSPACE: return TK_IN_B;
    case SDLK_PLUS:
    case SDLK_EQUALS: return TK_IN_PLUS;
    case SDLK_MINUS: return TK_IN_MINUS;
    default: return TK_IN_NONE;
    }
}

int main(int argc, char **argv)
{
    const char *data = "build/gui-mac/data";
    char line[256];
    frametime ft;
    int running = 1, released = 0, mouse_down = 0;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--stdio"))
            use_stdio = 1;
        else if (!strcmp(argv[i], "--replay") && i + 1 < argc)
            replay_file = argv[++i];
        else if (!strcmp(argv[i], "--data") && i + 1 < argc)
            data = argv[++i];
        else if (!strcmp(argv[i], "--light"))
            dark = 0;
        else if (!strcmp(argv[i], "--720")) {
            fb_w = 1280;
            fb_h = 720;
        } else {
            fprintf(stderr, "usage: ttr-nx2-gui [--stdio] [--replay FILE.scn] [--data DIR] [--light] [--720]\n");
            return 2;
        }
    }
    t0 = mono();
    log_init(log_clock);
    char logpath[600];
    snprintf(logpath, sizeof(logpath), "%s/ui.log", data);
    mkdir(data, 0755);
    log_open_file(logpath);
    gq_init(&inbound);
    if (SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    win = SDL_CreateWindow("TTR NX2 (unofficial) - Mac mock", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 960, 540,
                           SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!win || !ren) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    bring_forward(win);
    make_texture();
    tk_canvas_init(&canvas, fb_w, fb_h);
    ui_host host = { .send = host_send, .keyboard = host_keyboard, .free_space = host_free,
                     .storage_start = host_storage_start, .storage_poll = host_storage_poll, .now_ns = host_now };
    ui_config cfg = { .width = fb_w, .height = fb_h, .dark = dark, .data_dir = data,
                      .version = "0.6.0 (Mac mock)", .project_url = "https://github.com/adobro020/ttr-nx2" };
    the_ui = ui_create(&host, &cfg);
    if (!the_ui)
        return 1;
    pthread_t th;
    if (use_stdio)
        pthread_create(&th, NULL, stdin_reader, NULL);
    else if (replay_file)
        pthread_create(&th, NULL, replayer, NULL);
    ft_init(&ft, mono());
    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            tk_input in = { 0 };
            if (ev.type == SDL_QUIT) {
                /* Say why the program ends: a window that closed itself
                   on the owner's Mac left nothing to go on. */
                log_printf("ui: quit asked (window closed, Cmd-Q or a signal)\n");
                running = 0;
            } else if (ev.type == SDL_WINDOWEVENT && (ev.window.event == SDL_WINDOWEVENT_CLOSE ||
                                                      ev.window.event == SDL_WINDOWEVENT_HIDDEN ||
                                                      ev.window.event == SDL_WINDOWEVENT_SHOWN ||
                                                      ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
                                                      ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED)) {
                static const char *const names[] = { [SDL_WINDOWEVENT_SHOWN] = "shown",
                                                     [SDL_WINDOWEVENT_HIDDEN] = "hidden",
                                                     [SDL_WINDOWEVENT_FOCUS_GAINED] = "focus gained",
                                                     [SDL_WINDOWEVENT_FOCUS_LOST] = "focus lost",
                                                     [SDL_WINDOWEVENT_CLOSE] = "close" };
                log_printf("ui: window %s\n", names[ev.window.event]);
            } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                if (ev.key.keysym.sym == SDLK_F5) {
                    fb_w = fb_w == 1920 ? 1280 : 1920;
                    fb_h = fb_h == 1080 ? 720 : 1080;
                    tk_canvas_free(&canvas);
                    tk_canvas_init(&canvas, fb_w, fb_h);
                    make_texture();
                    ui_resize(the_ui, fb_w, fb_h);
                } else if (ev.key.keysym.sym == SDLK_F6) {
                    dark = !dark;
                    ui_set_dark(the_ui, dark);
                } else if (ev.key.keysym.sym == SDLK_F7) {
                    ui_resumed(the_ui, 20000000000ULL);
                } else {
                    in.kind = key_input(ev.key.keysym.sym);
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                in = (tk_input){ TK_IN_TOUCH_DOWN, ev.button.x, ev.button.y };
                mouse_down = 1;
            } else if (ev.type == SDL_MOUSEMOTION && mouse_down) {
                in = (tk_input){ TK_IN_TOUCH_MOVE, ev.motion.x, ev.motion.y };
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                in = (tk_input){ TK_IN_TOUCH_UP, ev.button.x, ev.button.y };
                mouse_down = 0;
            }
            if (in.kind != TK_IN_NONE && !released)
                ui_input(the_ui, &in);
        }
        gq_item *it;
        while ((it = gq_pop(&inbound))) {
            if (!it->len && it->flags) {
                ui_guest_gone(the_ui, "the guest closed its end");
                if (released)
                    running = 0;
            } else {
                ui_guest_line(the_ui, it->text, it->len);
            }
            gq_free(it);
        }
        if (released) {
            SDL_Delay(16);
            continue;
        }
        int flags = ui_tick(the_ui);
        if (flags & UI_QUIT)
            break;
        if (flags & UI_REDRAW) {
            uint64_t d0 = mono();
            ui_render(the_ui, &canvas);
            present(&canvas);
            ft_draw(&ft, mono() - d0);
        } else {
            SDL_RenderPresent(ren);
        }
        ft_frame(&ft, mono(), 0);
        ui_set_frame_text(the_ui, ft_text(&ft));
        if (ft_window(&ft, mono(), "mac", line, sizeof(line)))
            log_printf("%s", line);
        if (flags & UI_RELEASE) {
            log_printf("mac: releasing the texture and %zu bytes of glyphs\n", tk_text_release());
            SDL_DestroyTexture(tex);
            tex = NULL;
            ui_released(the_ui);
            released = 1;
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
            SDL_RenderClear(ren);
            SDL_RenderPresent(ren);
        }
    }
    ft_summary(&ft, line, sizeof(line), 0);
    log_printf("%s", line);
    log_shutdown();
    SDL_Quit();
    return 0;
}
