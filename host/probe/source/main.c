// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) hardware probe, Phase 1 (gate G3).
//
// Measures the platform constraints C1-C9 of docs/ARCHITECTURE.md on the
// owner's console and writes sdmc:/switch/Toontown-Rewritten-NX2/logs/probe-report.json
// (this launch) and logs/probe-results.jsonl (every launch, one line per
// probe). docs/hardware/phase-01-checklist.md is the procedure.
//
// What this program may touch (CLAUDE.md rule 6): files under
// sdmc:/switch/Toontown-Rewritten-NX2/ only, through probe_path(). It reads settings
// (firmware version) and never writes any; it opens no save data and no
// other title's data.
//
// Two builds from this source:
//   probe.nro          the probe sets below; returns to hbmenu.
//   probe-memory.nro   (PROBE_GIVEBACK) gives most of the heap back to the
//                      system at start, as gx will (Chromium NX's
//                      __libnx_initheap), to measure the guest memory that
//                      svcMapPhysicalMemory gets and the memory-record
//                      budget (C5, C6). A program that did this cannot go
//                      back to hbmenu (C9): it always ends the process.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <switch.h>

#include "log.h"
#include "probes.h"
#include "report.h"

#ifdef PROBE_GIVEBACK
#define VARIANT "memory"
#else
#define VARIANT "main"
#endif

// ---- the heap (memory variant) -----------------------------------------------

#ifdef PROBE_GIVEBACK
// What the host keeps: enough for the probe's own allocations. The rest is
// handed back so that svcMapPhysicalMemory can take it, as gx does.
#define HOST_KEEP (512UL << 20)
u64 giveback_bytes, giveback_heap_before;
Result giveback_rc = 1;

void __libnx_initheap(void)
{
    extern char *fake_heap_start, *fake_heap_end;
    void *addr = NULL;
    u64 size = 0, region = 0;

    if (envHasHeapOverride()) {
        addr = envGetHeapOverrideAddr();
        size = envGetHeapOverrideSize();
        giveback_heap_before = size;
        svcGetInfo(&region, InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE, 0);
        u64 total = (u64)addr + size - region;
        // Only when the numbers look like a heap (Chromium NX's checks).
        if (size > HOST_KEEP && region && region <= (u64)addr && !(total & 0x1fffff)) {
            u64 out = (size - HOST_KEEP) & ~0x1fffffUL;
            void *base;
            giveback_rc = svcSetHeapSize(&base, total - out);
            if (R_SUCCEEDED(giveback_rc)) {
                size -= out;
                giveback_bytes = out;
            }
        }
    } else {
        u64 avail = 0, used = 0;
        svcGetInfo(&avail, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
        svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
        size = HOST_KEEP;
        giveback_heap_before = avail > used ? avail - used : 0;
        giveback_rc = svcSetHeapSize(&addr, size);
        if (R_FAILED(giveback_rc))
            diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_HeapAllocFailed));
        giveback_bytes = giveback_heap_before > size ? giveback_heap_before - size : 0;
    }
    fake_heap_start = addr;
    fake_heap_end = (char *)addr + size;
}
#endif

#ifdef PROBE_GIVEBACK
// Ends the process the way hbloader ends a program that returns: tell AM
// first, or the HOME menu reports an error (Chromium NX's leave()).
static void NX_NORETURN leave(void)
{
    AppletType type = appletGetAppletType();

    log_printf("probe: ending the process\n");
    log_shutdown();
    if (type == AppletType_Application || type == AppletType_SystemApplication) {
        Service *self = appletGetServiceSession_SelfController();
        if (self && serviceIsActive(self) && R_SUCCEEDED(serviceDispatch(self, 0)))
            for (int i = 0; i < 500; i++)
                svcSleepThread(10000000ULL);
    }
    svcExitProcess();
    __builtin_unreachable();
}
#endif

// ---- screen and pad ------------------------------------------------------------

static PadState pad;
static bool screen_up;

PadState *probe_pad(void)
{
    return &pad;
}

void screen_update(void)
{
    if (screen_up)
        consoleUpdate(NULL);
}

void screen_off(void)
{
    if (screen_up) {
        consoleExit(NULL);
        screen_up = false;
    }
}

void screen_on(void)
{
    if (!screen_up) {
        consoleInit(NULL);
        screen_up = true;
    }
}

void say(const char *fmt, ...)
{
    va_list ap, ap2;

    va_start(ap, fmt);
    va_copy(ap2, ap);
    if (screen_up) {
        vprintf(fmt, ap);
        consoleUpdate(NULL);
    }
    log_vprintf(fmt, ap2);
    va_end(ap2);
    va_end(ap);
}

u64 wait_buttons(u64 buttons, u64 timeout_ms)
{
    u64 start = now_ns();

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 down = padGetButtonsDown(&pad) & buttons;
        if (down)
            return down;
        if (timeout_ms && now_ns() - start > timeout_ms * 1000000ULL)
            return 0;
        screen_update();
        svcSleepThread(16000000ULL);
    }
    return 0;
}

// ---- optional TCP log sink -------------------------------------------------------

static void open_tcp_sink(void)
{
    char path[256], line[128], host[64] = "";
    unsigned port = 0;
    FILE *f = fopen(probe_path(path, sizeof(path), "data/logsink.conf"), "r");

    if (!f)
        return;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "host=%63s", host) == 1)
            continue;
        sscanf(line, "port=%u", &port);
    }
    fclose(f);
    if (!host[0] || !port || port > 65535)
        return;
    if (log_open_tcp(host, (uint16_t)port) == 0)
        log_printf("probe: streaming the log to %s:%u\n", host, port);
    else
        log_printf("probe: no log server at %s:%u (not running?); file log only\n", host, port);
}

// ---- menu ---------------------------------------------------------------------

static void banner(void)
{
    say("\x1b[2J\x1b[1;1H");
    say("Toontown-Rewritten-NX hardware probe (unofficial) - %s build, commit %s\n", VARIANT, PROBE_COMMIT);
    say("Not affiliated with Nintendo, Disney or the Toontown Rewritten team.\n");
    say("Writes only under sdmc:/switch/Toontown-Rewritten-NX2/. Session %d, %s mode.\n\n", results_session(),
        results_mode());
}

static void done_message(const char *set)
{
    int pass, fail, measured, not_run;
    int n = results_count(&pass, &fail, &measured, &not_run);

    results_write_report();
    say("\n%s: done. %d results so far this launch: %d pass, %d fail, %d measured, %d not run.\n",
        set, n, pass, fail, measured, not_run);
    say("Report: sdmc:/switch/Toontown-Rewritten-NX2/logs/probe-report.json\n");
}

#ifndef PROBE_GIVEBACK
static void menu_main(void)
{
    bool destructive_done = false;

    for (;;) {
        banner();
        say("  A    safe set: identity, memory, CPU, JIT, network, storage (about 1 min)\n");
        say("  X    graphics (the screen goes dark for a few seconds)\n");
        say("  Y    audio, input and keyboard (follow the prompts)\n");
        say("  R    lifecycle (press HOME, sleep and wake when told)\n");
        say("  L    destructive probes (one per launch, run last)\n");
        say("  +    quit to hbmenu\n");
        if (destructive_done)
            say("\nA destructive probe ran in this launch: quit and start probe.nro again.\n");
        u64 b = wait_buttons(HidNpadButton_A | HidNpadButton_X | HidNpadButton_Y | HidNpadButton_R |
                                 HidNpadButton_L | HidNpadButton_Plus,
                             0);
        if (!b || (b & HidNpadButton_Plus))
            return;
        if (destructive_done)
            continue;
        banner();
        if (b & HidNpadButton_A) {
            probe_identity();
            probe_memory(false);
            probe_cpu();
            probe_jit();
            probe_network();
            probe_storage();
            done_message("Safe set");
        } else if (b & HidNpadButton_X) {
            probe_graphics();
            done_message("Graphics");
        } else if (b & HidNpadButton_Y) {
            probe_audio();
            probe_input();
            done_message("Audio and input");
        } else if (b & HidNpadButton_R) {
            probe_lifecycle();
            done_message("Lifecycle");
        } else if (b & HidNpadButton_L) {
            probe_destructive_menu();
            destructive_done = true;
            done_message("Destructive probe");
        }
        say("\nPress A for the menu, + to quit (then pull the logs with OunceShell's FTP).\n");
        if (wait_buttons(HidNpadButton_A | HidNpadButton_Plus, 0) & HidNpadButton_Plus)
            return;
    }
}
#endif

#ifdef PROBE_GIVEBACK
static void menu_memory(void)
{
    banner();
    if (giveback_bytes)
        say("%llu MB of the heap went back to the system at start.\n",
            (unsigned long long)(giveback_bytes >> 20));
    say("This build cannot return to hbmenu (C9): at the end it closes the game,\n"
        "and the HOME menu shows. That is expected.\n\n");
    say("  A    memory: guest memory and the memory-record budget (about 2 min)\n");
    say("       The record test may stop the console from answering. If nothing\n"
        "       on the screen moves for 60 seconds, hold POWER for 12 seconds.\n");
    say("  +    quit (also closes the game)\n");
    if (wait_buttons(HidNpadButton_A | HidNpadButton_Plus, 0) & HidNpadButton_A) {
        banner();
        jbuf v;
        jb_init(&v);
        jb_obj(&v);
        jk_uint(&v, "heap_before_bytes", giveback_heap_before);
        jk_uint(&v, "given_back_bytes", giveback_bytes);
        jk_rc(&v, "svcSetHeapSize_rc", giveback_rc);
        jk_uint(&v, "host_keep_bytes", HOST_KEEP);
        jb_end(&v);
        result(PROBE_ID("memory.giveback"), giveback_bytes ? V_MEASURED : V_FAIL, &v, 0,
               "the loader's heap can be shrunk so the rest is free for svcMapPhysicalMemory (C5)",
               giveback_bytes ? NULL : "no heap was given back");
        probe_identity();
        probe_memory(true);
        probe_records();
        done_message("Memory");
        say("\nPress A to end (closes the game).\n");
        wait_buttons(HidNpadButton_A | HidNpadButton_Plus, 120000);
    }
}
#endif

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    screen_on();
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);

    if (probe_dirs() != 0) {
        say("Cannot create sdmc:/switch/Toontown-Rewritten-NX2/: is the SD card in?\nPress + to quit.\n");
        wait_buttons(HidNpadButton_Plus, 0);
        screen_off();
#ifdef PROBE_GIVEBACK
        leave();
#endif
        return 0;
    }

    const char *mode = appletGetOperationMode() == AppletOperationMode_Console ? "docked" : "handheld";
    log_init(now_ns);
    results_open(mode, VARIANT);
    // Before this launch writes to the log: did the last one end inside a
    // destructive probe? (Its last log line is part of the evidence.)
    bool concluded = marker_conclude();

    char path[256];
    log_open_file(probe_path(path, sizeof(path), "logs/probe.log"));
    Result sock_rc = socketInitializeDefault();
    if (R_SUCCEEDED(sock_rc))
        open_tcp_sink();
    log_printf("probe: start, session %d, %s build, %s mode, commit %s\n", results_session(),
               VARIANT, mode, PROBE_COMMIT);
    if (R_FAILED(sock_rc))
        log_printf("probe: socketInitializeDefault failed (0x%x)\n", sock_rc);
    if (concluded)
        say("The previous launch ended during a destructive probe: its outcome is recorded.\n\n");

#ifdef PROBE_GIVEBACK
    menu_memory();
    results_write_report();
    if (R_SUCCEEDED(sock_rc))
        socketExit();
    leave();
#else
    menu_main();
    results_write_report();
    log_printf("probe: quit to hbmenu\n");
    log_shutdown();
    if (R_SUCCEEDED(sock_rc))
        socketExit();
    screen_off();
    return 0;
#endif
}
