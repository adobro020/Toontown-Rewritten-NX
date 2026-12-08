// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) probe - the three destructive probes, opt-in, one per
// launch, each behind its own confirmation:
//   - read an unmapped address (C1: a fault ends the process);
//   - mrs x0, cntvct_el0 (C4: the virtual counter read kills the process);
//   - ask the kernel for writable and executable memory (C2).
// They are expected to end this program, nothing more: each touches only
// this process's own address space, and nothing is written anywhere but our
// log. Before the risky step the probe writes and syncs a marker and a
// stage line (C1); if the step returns, the marker is removed and the
// survival is recorded; if not, the next start records the outcome
// (marker_conclude()).
#include <malloc.h>
#include <string.h>

#include <switch.h>

#include "probes.h"

#define ID_UNMAPPED PROBE_ID("destructive.unmapped_read")
#define ID_CNTVCT PROBE_ID("destructive.cntvct")
#define ID_WX PROBE_ID("destructive.wx_request")

#define EXPECT_UNMAPPED "the process ends without a word (C1)"
#define EXPECT_CNTVCT "the process ends (C4: gx must turn cntvct_el0 into cntpct_el0)"
#define EXPECT_WX "refused with an error, or the process ends; never granted (C2)"

// A free address far from every mapping: the middle of the largest unmapped
// block of the address space.
static u64 unmapped_address(void)
{
    u64 base = 0, size = 0, addr, best = 0, best_size = 0;

    svcGetInfo(&base, InfoType_AslrRegionAddress, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&size, InfoType_AslrRegionSize, CUR_PROCESS_HANDLE, 0);
    for (addr = base; addr < base + size;) {
        MemoryInfo mi;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, addr)) || !mi.size)
            break;
        if (mi.type == MemType_Unmapped && mi.size > best_size) {
            best = mi.addr;
            best_size = mi.size;
        }
        if (mi.addr + mi.size <= addr)
            break;
        addr = mi.addr + mi.size;
    }
    return best_size >= (1ULL << 20) ? (best + best_size / 2) & ~0xfffULL : 0;
}

static void run_unmapped(void)
{
    uint64_t t0 = now_ns();
    u64 addr = unmapped_address();
    jbuf v;

    jb_init(&v);
    jb_obj(&v);
    jk_hex(&v, "address", addr);
    if (!addr) {
        jb_end(&v);
        result(ID_UNMAPPED, V_NOT_RUN, &v, 0, EXPECT_UNMAPPED, "no unmapped block found");
        return;
    }
    MemoryInfo mi;
    u32 pi;
    svcQueryMemory(&mi, &pi, addr);
    if (mi.type != MemType_Unmapped) {
        jb_end(&v);
        result(ID_UNMAPPED, V_NOT_RUN, &v, 0, EXPECT_UNMAPPED, "address turned out mapped");
        return;
    }
    marker_set(ID_UNMAPPED, V_PASS, EXPECT_UNMAPPED);
    stage_begin(ID_UNMAPPED);
    u64 value = *(volatile u64 *)(uintptr_t)addr;
    stage_end(ID_UNMAPPED, 0);
    marker_clear();
    jk_bool(&v, "process_survived", true);
    jk_hex(&v, "value_read", value);
    jb_end(&v);
    result(ID_UNMAPPED, V_FAIL, &v, ms_since(t0), EXPECT_UNMAPPED,
           "the read returned: faults are delivered or ignored (C1 refuted, favourable)");
}

static void run_cntvct(void)
{
    uint64_t t0 = now_ns();
    jbuf v;
    u64 x = 0;

    marker_set(ID_CNTVCT, V_PASS, EXPECT_CNTVCT);
    stage_begin(ID_CNTVCT);
    __asm__ __volatile__("mrs %0, cntvct_el0" : "=r"(x));
    stage_end(ID_CNTVCT, 0);
    marker_clear();
    jb_init(&v);
    jb_obj(&v);
    jk_bool(&v, "process_survived", true);
    jk_uint(&v, "cntvct", x);
    jk_uint(&v, "cntpct", armGetSystemTick());
    jb_end(&v);
    result(ID_CNTVCT, V_FAIL, &v, ms_since(t0), EXPECT_CNTVCT,
           "cntvct_el0 was readable (C4 refuted, favourable)");
}

static void run_wx(void)
{
    uint64_t t0 = now_ns();
    jbuf v;
    bool granted = false;

    jb_init(&v);
    jb_obj(&v);
    marker_set(ID_WX, V_PASS, EXPECT_WX);
    stage_begin(ID_WX);

    // 1. A heap page: read-write-execute through svcSetMemoryPermission.
    void *page = memalign(0x1000, 0x1000);
    if (page) {
        memset(page, 0, 0x1000);
        Result rc = svcSetMemoryPermission(page, 0x1000, (Perm_Rw | Perm_X));
        jk_rc(&v, "heap_rwx_rc", rc);
        if (R_SUCCEEDED(rc)) {
            granted = true;
            // Never executed; back to read-write at once.
            jk_rc(&v, "heap_restore_rc", svcSetMemoryPermission(page, 0x1000, Perm_Rw));
        }
    }
    log_flush();

    // 2. Fresh memory in the alias region, then read-write-execute.
    u64 base = 0, size = 0;
    svcGetInfo(&base, InfoType_AliasRegionAddress, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&size, InfoType_AliasRegionSize, CUR_PROCESS_HANDLE, 0);
    void *alias = (void *)(uintptr_t)(base + size / 2);
    MemoryInfo mi;
    u32 pi;
    svcQueryMemory(&mi, &pi, (u64)(uintptr_t)alias);
    if (mi.type == MemType_Unmapped) {
        Result rc = svcMapPhysicalMemory(alias, 0x1000);
        jk_rc(&v, "alias_map_rc", rc);
        if (R_SUCCEEDED(rc)) {
            Result prc = svcSetMemoryPermission(alias, 0x1000, (Perm_Rw | Perm_X));
            jk_rc(&v, "alias_rwx_rc", prc);
            if (R_SUCCEEDED(prc)) {
                granted = true;
                svcSetMemoryPermission(alias, 0x1000, Perm_Rw);
            }
            jk_rc(&v, "alias_unmap_rc", svcUnmapPhysicalMemory(alias, 0x1000));
        }
    } else {
        jk_str(&v, "alias", "middle of the alias region is in use; skipped");
    }
    stage_end(ID_WX, granted);
    marker_clear();
    free(page);
    jk_bool(&v, "process_survived", true);
    jk_bool(&v, "granted", granted);
    jb_end(&v);
    result(ID_WX, granted ? V_FAIL : V_PASS, &v, ms_since(t0), EXPECT_WX,
           granted ? "writable and executable memory was granted (C2 refuted)" : NULL);
}

static bool confirm(const char *title, const char *what, const char *expect)
{
    PadState *pad = probe_pad();

    say("\x1b[2J\x1b[1;1H");
    say("DESTRUCTIVE PROBE: %s\n\n%s\n\nExpected: %s\n\n", title, what, expect);
    say("This should only end this program. It writes nothing outside\n"
        "sdmc:/switch/Toontown-Rewritten-NX2/. If the screen freezes, press HOME and close the\n"
        "game; if HOME does not answer, hold POWER for 12 seconds.\n\n");
    say("To run it: hold ZL and ZR, then press A.   B: back.\n");
    for (;;) {
        u64 down = wait_buttons(HidNpadButton_A | HidNpadButton_B, 0);
        if (!down || (down & HidNpadButton_B))
            return false;
        padUpdate(pad);
        u64 held = padGetButtons(pad);
        if ((held & HidNpadButton_ZL) && (held & HidNpadButton_ZR))
            return true;
        say("Hold ZL and ZR while pressing A.\n");
    }
}

void probe_destructive_menu(void)
{
    say("Destructive probes: one per launch. Choose one:\n");
    say("  A    read an unmapped address (C1)\n");
    say("  X    read the virtual counter cntvct_el0 (C4)\n");
    say("  Y    ask for writable and executable memory (C2)\n");
    say("  B    back\n");
    u64 b = wait_buttons(HidNpadButton_A | HidNpadButton_X | HidNpadButton_Y | HidNpadButton_B, 0);
    if (b & HidNpadButton_A) {
        if (confirm("unmapped read", "Reads 8 bytes from an address nothing is mapped at.",
                    EXPECT_UNMAPPED))
            run_unmapped();
    } else if (b & HidNpadButton_X) {
        if (confirm("cntvct_el0", "Executes mrs x0, cntvct_el0 once.", EXPECT_CNTVCT))
            run_cntvct();
    } else if (b & HidNpadButton_Y) {
        if (confirm("writable and executable memory",
                    "Asks svcSetMemoryPermission for read-write-execute on one heap page and on\n"
                    "one fresh page; nothing is ever executed there.",
                    EXPECT_WX))
            run_wx();
    }
}
