// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) probe - audio out, input devices, the software
// keyboard, and what the program sees of HOME, sleep and wake.
//
// The software keyboard probe never records or logs what was typed, only
// whether the applet returned and how long the text was (rule 4): the
// password-mode run is exactly the path the login screen will use.
#include <malloc.h>
#include <math.h>
#include <string.h>

#include <switch.h>

#include "probes.h"

// ---- audio -------------------------------------------------------------------

void probe_audio(void)
{
    uint64_t t0 = now_ns();
    jbuf v;
    const u32 rate = 48000, channels = 2, frames = rate;   // one second
    u32 size = (frames * channels * 2 + 0xfff) & ~0xfffu;
    s16 *pcm = memalign(0x1000, size);

    say("audio: a one-second tone (440 Hz)...\n");
    jb_init(&v);
    jb_obj(&v);
    if (!pcm) {
        jb_end(&v);
        result(PROBE_ID("audio.tone"), V_NOT_RUN, &v, 0, NULL, "out of memory");
        return;
    }
    memset(pcm, 0, size);
    for (u32 i = 0; i < frames; i++) {
        s16 s = (s16)(0.25 * 0x7fff * sin(2 * M_PI * 440.0 * i / rate));
        pcm[i * 2] = s;
        pcm[i * 2 + 1] = s;
    }
    stage_begin("audio.tone");
    Result rc = audoutInitialize();
    jk_rc(&v, "audoutInitialize_rc", rc);
    bool played = false;
    if (R_SUCCEEDED(rc)) {
        jk_uint(&v, "sample_rate", audoutGetSampleRate());
        jk_uint(&v, "channels", audoutGetChannelCount());
        jk_int(&v, "pcm_format", audoutGetPcmFormat());
        rc = audoutStartAudioOut();
        jk_rc(&v, "start_rc", rc);
        if (R_SUCCEEDED(rc)) {
            AudioOutBuffer buf = { .next = NULL, .buffer = pcm, .buffer_size = size,
                                   .data_size = frames * channels * 2, .data_offset = 0 };
            AudioOutBuffer *released = NULL;
            uint64_t tp = now_ns();
            rc = audoutPlayBuffer(&buf, &released);
            jk_rc(&v, "play_rc", rc);
            jk_num(&v, "play_ms", ms_since(tp));
            played = R_SUCCEEDED(rc);
            audoutStopAudioOut();
        }
        audoutExit();
    }
    stage_end("audio.tone", rc);
    free(pcm);
    jb_end(&v);
    result(PROBE_ID("audio.tone"), played ? V_PASS : V_FAIL, &v, ms_since(t0),
           "audout plays a buffer (whether it was heard goes in the checklist notes)", NULL);
}

// ---- input -------------------------------------------------------------------

// Waits up to seconds for test() to see something; returns ms or -1.
typedef bool (*seen_fn)(void *state);

static double wait_seen(seen_fn test, void *state, int seconds)
{
    uint64_t t0 = now_ns();
    PadState *pad = probe_pad();

    while (appletMainLoop() && now_ns() - t0 < (u64)seconds * 1000000000ULL) {
        padUpdate(pad);
        if (padGetButtonsDown(pad) & HidNpadButton_B)
            return -2;   // skipped by the person
        if (test(state))
            return ms_since(t0);
        screen_update();
        svcSleepThread(10000000ULL);
    }
    return -1;
}

static bool seen_a(void *s)
{
    (void)s;
    return padGetButtons(probe_pad()) & HidNpadButton_A;
}

static bool seen_touch(void *s)
{
    HidTouchScreenState st = { 0 };
    int *count = s;

    if (hidGetTouchScreenStates(&st, 1) && st.count > 0) {
        *count = st.count;
        return true;
    }
    return false;
}

static bool seen_key(void *s)
{
    HidKeyboardState st;
    bool *any = s;

    memset(&st, 0, sizeof(st));
    if (hidGetKeyboardStates(&st, 1))
        for (int i = 0; i < 4; i++)
            if (st.keys[i]) {
                *any = true;
                return true;
            }
    return false;
}

static bool seen_mouse(void *s)
{
    HidMouseState st;
    HidMouseState *out = s;

    memset(&st, 0, sizeof(st));
    if (hidGetMouseStates(&st, 1) && (st.delta_x || st.delta_y || st.buttons)) {
        *out = st;
        return true;
    }
    return false;
}

typedef struct {
    HidNmouseHandle handles[HID_NMOUSE_HANDLES_PER_NPAD * 9];
    s32 n;
    HidNmouseState last;
} nmouse_state;

static bool seen_nmouse(void *s)
{
    nmouse_state *m = s;

    if (R_FAILED(hidGetAllNmouseHandles(m->handles, (s32)(sizeof(m->handles) /
                                                           sizeof(m->handles[0])),
                                        &m->n)))
        return false;
    for (s32 i = 0; i < m->n; i++) {
        HidNmouseState st[2];
        size_t got = 0;
        memset(st, 0, sizeof(st));
        if (R_SUCCEEDED(hidGetNmouseStates(m->handles[i], st, 2, &got)) && got >= 2 &&
            (st[0].x != st[1].x || st[0].y != st[1].y)) {
            m->last = st[0];
            return true;
        }
    }
    return false;
}

static void input_result(const char *id, double ms, jbuf *v, const char *what)
{
    jk_num(v, "seen_after_ms", ms);
    jb_end(v);
    if (ms == -2) {
        result(id, V_NOT_RUN, v, 0, NULL, "skipped with B (%s)", what);
        return;
    }
    result(id, ms >= 0 ? V_PASS : V_NOT_RUN, v, ms > 0 ? ms : 0, NULL,
           ms >= 0 ? NULL : "nothing seen in time (%s)", what);
}

static void swkbd_probe(const char *id, bool password)
{
    uint64_t t0 = now_ns();
    jbuf v;
    SwkbdConfig kbd;
    char text[128];

    say(password ? "  keyboard (password mode): type anything (it is not recorded), then OK\n"
                 : "  keyboard (text mode): type anything (it is not recorded), then OK\n");
    jb_init(&v);
    jb_obj(&v);
    stage_begin(id);
    Result rc = swkbdCreate(&kbd, 0);
    jk_rc(&v, "create_rc", rc);
    if (R_SUCCEEDED(rc)) {
        if (password)
            swkbdConfigMakePresetPassword(&kbd);
        else
            swkbdConfigMakePresetDefault(&kbd);
        swkbdConfigSetHeaderText(&kbd, password ? "Toontown-Rewritten-NX probe: password mode"
                                                : "Toontown-Rewritten-NX probe: text mode");
        swkbdConfigSetGuideText(&kbd, "Type anything; it is not recorded");
        memset(text, 0, sizeof(text));
        uint64_t ts = now_ns();
        rc = swkbdShow(&kbd, text, sizeof(text));
        jk_num(&v, "shown_ms", ms_since(ts));
        jk_rc(&v, "show_rc", rc);
        // Length only; the text is wiped at once.
        jk_uint(&v, "length", strnlen(text, sizeof(text)));
        volatile char *w = text;
        for (size_t i = 0; i < sizeof(text); i++)
            w[i] = 0;
        swkbdClose(&kbd);
    }
    stage_end(id, rc);
    jb_end(&v);
    result(id, R_SUCCEEDED(rc) ? V_PASS : V_FAIL, &v, ms_since(t0),
           "the software keyboard applet opens from the homebrew process", NULL);
}

void probe_input(void)
{
    jbuf v;

    say("input: follow the prompts; B skips one.\n");

    // Pad.
    jb_init(&v);
    jb_obj(&v);
    PadState *pad = probe_pad();
    padUpdate(pad);
    jk_hex(&v, "style_set", padGetStyleSet(pad));
    jk_hex(&v, "attributes", padGetAttributes(pad));
    jk_bool(&v, "handheld", padIsHandheld(pad));
    say("  press and hold A\n");
    // Wait for A to be up first, so the menu's press does not count.
    while (appletMainLoop() && (padUpdate(pad), padGetButtons(pad) & HidNpadButton_A))
        svcSleepThread(10000000ULL);
    input_result(PROBE_ID("input.pad"), wait_seen(seen_a, NULL, 15), &v, "A");

    // Touch screen (handheld only).
    jb_init(&v);
    jb_obj(&v);
    if (appletGetOperationMode() == AppletOperationMode_Console) {
        jb_end(&v);
        result(PROBE_ID("input.touch"), V_NOT_RUN, &v, 0, NULL, "docked: no touch screen");
    } else {
        hidInitializeTouchScreen();
        int count = 0;
        say("  touch the screen\n");
        double ms = wait_seen(seen_touch, &count, 15);
        jk_int(&v, "touches", count);
        input_result(PROBE_ID("input.touch"), ms, &v, "touch");
    }

    // Joy-Con 2 mouse mode (Nmouse).
    jb_init(&v);
    jb_obj(&v);
    stage_begin("input.joycon_mouse");
    Result rc = hidInitializeNmouse(NULL, 0, 1280, 720, HidNmousePointerType_Default);
    jk_rc(&v, "init_rc", rc);
    if (R_SUCCEEDED(rc)) {
        nmouse_state m;
        memset(&m, 0, sizeof(m));
        say("  Joy-Con mouse: put a Joy-Con 2 on a table on its side and slide it\n");
        double ms = wait_seen(seen_nmouse, &m, 20);
        jk_int(&v, "devices", m.n);
        jk_int(&v, "x", m.last.x);
        jk_int(&v, "y", m.last.y);
        hidFinalizeNmouse();
        stage_end("input.joycon_mouse", 0);
        input_result(PROBE_ID("input.joycon_mouse"), ms, &v, "Joy-Con mouse");
    } else {
        stage_end("input.joycon_mouse", rc);
        jb_end(&v);
        result(PROBE_ID("input.joycon_mouse"), V_FAIL, &v, 0, NULL, "hidInitializeNmouse failed");
    }

    // USB keyboard and mouse, if attached.
    hidInitializeKeyboard();
    hidInitializeMouse();
    jb_init(&v);
    jb_obj(&v);
    bool any = false;
    say("  USB keyboard (if attached): press a key; otherwise wait 10 s or press B\n");
    input_result(PROBE_ID("input.usb_keyboard"), wait_seen(seen_key, &any, 10), &v, "USB keyboard");
    jb_init(&v);
    jb_obj(&v);
    HidMouseState ms_state;
    memset(&ms_state, 0, sizeof(ms_state));
    say("  USB mouse (if attached): move it; otherwise wait 10 s or press B\n");
    double mms = wait_seen(seen_mouse, &ms_state, 10);
    jk_int(&v, "delta_x", ms_state.delta_x);
    jk_int(&v, "delta_y", ms_state.delta_y);
    input_result(PROBE_ID("input.usb_mouse"), mms, &v, "USB mouse");

    swkbd_probe(PROBE_ID("input.swkbd_text"), false);
    swkbd_probe(PROBE_ID("input.swkbd_password"), true);
}

// ---- lifecycle ---------------------------------------------------------------

#define EVENTS_MAX 64
static struct {
    u64 t_ms;
    int hook;
    int focus;
    int mode;
} events[EVENTS_MAX];
static int n_events;
static uint64_t lifecycle_t0;

static void on_applet(AppletHookType hook, void *param)
{
    (void)param;
    if (n_events < EVENTS_MAX) {
        events[n_events].t_ms = (now_ns() - lifecycle_t0) / 1000000;
        events[n_events].hook = hook;
        events[n_events].focus = appletGetFocusState();
        events[n_events].mode = appletGetOperationMode();
        n_events++;
    }
}

void probe_lifecycle(void)
{
    jbuf v;
    AppletHookCookie cookie;
    PadState *pad = probe_pad();

    say("lifecycle, about 2 minutes:\n"
        "  1. press HOME, wait 5 seconds, come back to this program;\n"
        "  2. press POWER once to sleep, wait 10 seconds, press POWER to wake\n"
        "     and come back;\n"
        "  3. press A here when both are done (or wait 2 minutes).\n");
    n_events = 0;
    lifecycle_t0 = now_ns();
    stage_begin("lifecycle");
    appletHook(&cookie, on_applet, NULL);
    Result frc = appletSetFocusHandlingMode(AppletFocusHandlingMode_SuspendHomeSleepNotify);
    u64 last = now_ns(), max_gap = 0, tick_last = armGetSystemTick();
    u64 max_tick_gap = 0;
    // The first hardware run saw one hook call and a 29 s pause, nothing
    // else: so also poll the focus state, and note every pause over 0.5 s.
    struct {
        u64 t_ms, gap_ms;
        int focus;
    } polled[EVENTS_MAX];
    int n_polled = 0, focus_was = appletGetFocusState();
    while (appletMainLoop() && now_ns() - lifecycle_t0 < 120000000000ULL) {
        padUpdate(pad);
        if (padGetButtonsDown(pad) & HidNpadButton_A)
            break;
        u64 t = now_ns(), tk = armGetSystemTick();
        int focus = appletGetFocusState();
        if ((focus != focus_was || t - last > 500000000ULL) && n_polled < EVENTS_MAX) {
            polled[n_polled].t_ms = (t - lifecycle_t0) / 1000000;
            polled[n_polled].gap_ms = (t - last) / 1000000;
            polled[n_polled].focus = focus;
            n_polled++;
            log_printf("lifecycle: t=%llu ms focus %d, loop gap %llu ms\n",
                       (unsigned long long)((t - lifecycle_t0) / 1000000), focus,
                       (unsigned long long)((t - last) / 1000000));
            log_flush();
        }
        focus_was = focus;
        if (t - last > max_gap)
            max_gap = t - last;
        if (tk - tick_last > max_tick_gap)
            max_tick_gap = tk - tick_last;
        last = t;
        tick_last = tk;
        screen_update();
        svcSleepThread(16000000ULL);
    }
    appletSetFocusHandlingMode(AppletFocusHandlingMode_SuspendHomeSleep);
    appletUnhook(&cookie);
    stage_end("lifecycle", n_events);

    jb_init(&v);
    jb_obj(&v);
    jk_rc(&v, "focus_mode_rc", frc);
    jk_num(&v, "longest_main_loop_gap_ms", (double)max_gap / 1e6);
    jk_num(&v, "longest_counter_gap_ms", (double)armTicksToNs(max_tick_gap) / 1e6);
    jk_str(&v, "hook_names", "0 focus, 1 operation mode, 2 performance mode, 3 exit request, "
                             "4 resume, 5 capture button, 6 screenshot, 7 request to display");
    jb_key(&v, "events");
    jb_arr(&v);
    bool saw_focus = false, saw_resume = false;
    for (int i = 0; i < n_events; i++) {
        jb_obj(&v);
        jk_uint(&v, "t_ms", events[i].t_ms);
        jk_int(&v, "hook", events[i].hook);
        jk_int(&v, "focus_state", events[i].focus);
        jk_int(&v, "operation_mode", events[i].mode);
        jb_end(&v);
        saw_focus = saw_focus || events[i].hook == AppletHookType_OnFocusState;
        saw_resume = saw_resume || events[i].hook == AppletHookType_OnResume;
    }
    jb_arr_end(&v);
    jk_bool(&v, "saw_focus_change", saw_focus);
    jk_bool(&v, "saw_resume", saw_resume);
    jk_str(&v, "polled_fields", "t_ms gap_ms focus_state (pauses over 0.5 s, focus changes)");
    jb_key(&v, "polled");
    jb_arr(&v);
    for (int i = 0; i < n_polled; i++) {
        jb_arr(&v);
        jb_uint(&v, polled[i].t_ms);
        jb_uint(&v, polled[i].gap_ms);
        jb_int(&v, polled[i].focus);
        jb_arr_end(&v);
    }
    jb_arr_end(&v);
    jb_end(&v);
    bool seen = n_events > 1 || n_polled > 0;
    result(PROBE_ID("lifecycle.home_sleep"), seen ? V_MEASURED : V_NOT_RUN, &v,
           ms_since(lifecycle_t0), "HOME and sleep are seen as focus and resume messages",
           seen ? NULL : "no pause or applet message seen (HOME and sleep not tried?)");
}
