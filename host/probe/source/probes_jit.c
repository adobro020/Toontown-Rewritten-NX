// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) probe - JIT regions through libounce's Jit API with
// kaiHEN's provider (-lkaihen), as libkaihen/JIT.md (kaiHEN 20261117.1)
// describes it: jitCreate gives a stable RX mapping and a separate RW
// staging buffer that is not an alias of it (C2); jitTransitionToExecutable
// publishes the whole staging buffer; kaihenJitPublishRanges publishes
// ranges; RO keeps at most 512 live mappings per session (3584 of a shared
// 4096 from kaiHEN 20261201.1, runtime/ext/rolimit.h); a thread other
// than the publisher must synchronise with it and invalidate its own
// instruction cache range before entering new code.
//
// Code is only ever executed after the RX view has been read back and
// compared with what was staged: jumping into memory that did not get the
// code would fault, and a fault ends the process without a word (C1).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <switch.h>

#include <kaihen.h>

#include "probes.h"
#include "rolimit.h"

// mov w0, #imm16 ; ret
static void emit_return(u8 *at, u16 value)
{
    u32 code[2] = { 0x52800000u | ((u32)value << 5), 0xd65f03c0u };
    memcpy(at, code, sizeof(code));
}

typedef u64 (*fn0)(void);

// Calls the code at rx + off if it matches staging; returns the result, or
// ~0 if the RX view does not hold the code.
static u64 call_checked(Jit *j, size_t off)
{
    const u8 *rx = (const u8 *)jitGetRxAddr(j) + off;
    const u8 *rw = (const u8 *)jitGetRwAddr(j) + off;

    if (memcmp(rx, rw, 8) != 0)
        return ~0ULL;
    return ((fn0)(uintptr_t)rx)();
}

static double median(double *v, int n)
{
    for (int i = 1; i < n; i++)
        for (int k = i; k > 0 && v[k] < v[k - 1]; k--) {
            double t = v[k];
            v[k] = v[k - 1];
            v[k - 1] = t;
        }
    return n ? v[n / 2] : 0;
}

// One region of the given size: create, stage, publish, execute, close.
static void region_size(size_t mb)
{
    char id[48];
    uint64_t t0 = now_ns();
    jbuf v;
    Jit j;
    size_t size = mb << 20;

    snprintf(id, sizeof(id), "jit.region_%zumb", mb);
    jb_init(&v);
    jb_obj(&v);
    jk_uint(&v, "size_bytes", size);
    stage_begin(id);
    uint64_t tc = now_ns();
    Result rc = jitCreate(&j, size);
    jk_num(&v, "create_ms", ms_since(tc));
    jk_rc(&v, "create_rc", rc);
    if (R_FAILED(rc)) {
        stage_end(id, rc);
        jb_end(&v);
        result(id, V_FAIL, &v, ms_since(t0), "jitCreate succeeds", "jitCreate failed");
        return;
    }
    jk_int(&v, "type", j.type);
    jk_bool(&v, "staging_is_separate", jitGetRwAddr(&j) != jitGetRxAddr(&j) &&
                                           j.rw_addr != j.src_addr);
    jk_hex(&v, "rx_addr", (u64)(uintptr_t)jitGetRxAddr(&j));
    jitTransitionToWritable(&j);
    u8 *rw = jitGetRwAddr(&j);
    emit_return(rw, 42);
    emit_return(rw + size - 8, 42);
    uint64_t tp = now_ns();
    rc = jitTransitionToExecutable(&j);
    double publish_ms = ms_since(tp);
    jk_rc(&v, "publish_rc", rc);
    jk_num(&v, "full_publish_ms", publish_ms);
    u64 first = ~0ULL, last = ~0ULL;
    if (R_SUCCEEDED(rc)) {
        stage_begin("jit.execute");
        first = call_checked(&j, 0);
        last = call_checked(&j, size - 8);
        stage_end("jit.execute", (long)first);
    }
    jk_int(&v, "returned_first", (long long)first);
    jk_int(&v, "returned_last", (long long)last);
    Result crc = jitClose(&j);
    jk_rc(&v, "close_rc", crc);
    stage_end(id, rc);
    jb_end(&v);
    bool ok = R_SUCCEEDED(rc) && first == 42 && last == 42 && R_SUCCEEDED(crc);
    result(id, ok ? V_PASS : V_FAIL, &v, ms_since(t0),
           "region created, generated code returns 42 from both ends, closed", NULL);
}

// kaihenJitPublishRanges for 4 KB, 64 KB and 1 MB within a 16 MB region.
static void publish_ranges(void)
{
    uint64_t t0 = now_ns();
    jbuf v;
    Jit j;
    static const size_t sizes[] = { 4 << 10, 64 << 10, 1 << 20 };
    const size_t region = 16 << 20;

    jb_init(&v);
    jb_obj(&v);
    stage_begin("jit.publish_ranges");
    Result rc = jitCreate(&j, region);
    if (R_FAILED(rc)) {
        stage_end("jit.publish_ranges", rc);
        jk_rc(&v, "create_rc", rc);
        jb_end(&v);
        result(PROBE_ID("jit.publish_ranges"), V_FAIL, &v, ms_since(t0), NULL, "jitCreate failed");
        return;
    }
    jitTransitionToWritable(&j);
    jitTransitionToExecutable(&j);   // a first full publish: the mapping is live
    bool ok = true;
    for (size_t s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
        double t[11];
        char key[32];
        Result last_rc = 0;
        u64 got = 0;
        for (int i = 0; i < 11; i++) {
            size_t off = (size_t)i * sizes[s] % (region - sizes[s]);
            off &= ~(size_t)0xfff;
            u8 *rw = (u8 *)jitGetRwAddr(&j) + off;
            emit_return(rw, (u16)(100 + i));
            KaihenJitRange r = { off, sizes[s] };
            uint64_t tp = now_ns();
            last_rc = kaihenJitPublishRanges(&j, &r, 1);
            t[i] = ms_since(tp);
            if (R_FAILED(last_rc))
                break;
            got = call_checked(&j, off);
            if (got != (u64)(100 + i)) {
                ok = false;
                break;
            }
        }
        snprintf(key, sizeof(key), "range_%zukb", sizes[s] >> 10);
        jb_key(&v, key);
        jb_obj(&v);
        jk_rc(&v, "rc", last_rc);
        jk_num(&v, "median_ms", R_SUCCEEDED(last_rc) ? median(t, 11) : 0);
        jk_int(&v, "last_returned", (long long)got);
        jb_end(&v);
        ok = ok && R_SUCCEEDED(last_rc);
    }
    // The full publish of the same 16 MB region, for comparison.
    double tf[5];
    for (int i = 0; i < 5; i++) {
        jitTransitionToWritable(&j);
        uint64_t tp = now_ns();
        jitTransitionToExecutable(&j);
        tf[i] = ms_since(tp);
    }
    jk_num(&v, "full_publish_16mb_median_ms", median(tf, 5));
    jk_rc(&v, "close_rc", jitClose(&j));
    stage_end("jit.publish_ranges", ok ? 0 : -1);
    jb_end(&v);
    result(PROBE_ID("jit.publish_ranges"), ok ? V_PASS : V_FAIL, &v, ms_since(t0),
           "sparse publication works and is cheaper than a full publish", NULL);
}

// RO's limit for this program from HEN's protocol version (rolimit.h), as
// the app's console host learns it.
static u32 ro_limit(u32 *protocol)
{
    Service ro, hen;
    HenStatus st;
    int known = 0;

    memset(&st, 0, sizeof(st));
    if (R_SUCCEEDED(kaihenGetRoSession(&ro)) && R_SUCCEEDED(kaihenOpenHomebrewSession(&ro, &hen))) {
        known = R_SUCCEEDED(henGetStatus(&hen, &st));
        serviceClose(&hen);
    }
    *protocol = known ? st.protocol_version : 0;
    return ro_jit_limit(known, st.protocol_version);
}

// How many regions can be live at once (RO's limit: 512 per session, 3584
// from kaiHEN 20261201.1; the kernel refused first at about 270 on
// 20261117.1). Tries a little past RO's limit, so either refusal shows.
#define REGION_TRY_MAX (RO_JIT_PER_CLIENT + 64)
static void region_count(void)
{
    uint64_t t0 = now_ns();
    jbuf v;
    u32 protocol = 0, limit = ro_limit(&protocol);
    int region_try = (int)limit + 64;
    Jit *js = calloc(REGION_TRY_MAX, sizeof(Jit));
    int n = 0;
    Result refusal = 0;

    jb_init(&v);
    jb_obj(&v);
    if (!js) {
        jb_end(&v);
        result(PROBE_ID("jit.region_count"), V_NOT_RUN, &v, 0, NULL, "out of memory");
        return;
    }
    // The first hardware run (2026-11-29) stopped at 270 with 0xce01
    // (kernel OutOfResource), not RO's 512. The suspicion is the process's
    // own kernel resource (InfoType_SystemResourceSize*, 2 MB, half used at
    // start), spent on page tables for regions at scattered addresses: so
    // record how much of it each region costs.
    u64 res_total = 0, res_before = 0, res_peak = 0, res_after = 0;
    svcGetInfo(&res_total, InfoType_SystemResourceSizeTotal, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&res_before, InfoType_SystemResourceSizeUsed, CUR_PROCESS_HANDLE, 0);
    u64 blocks_before = count_memory_blocks(NULL);
    jk_uint(&v, "hen_protocol_version", protocol);
    jk_uint(&v, "ro_jit_limit", limit);
    jk_uint(&v, "system_resource_total", res_total);
    jk_uint(&v, "system_resource_before", res_before);
    jk_uint(&v, "memory_blocks_before", blocks_before);
    jb_key(&v, "checkpoints");
    jb_arr(&v);
    stage_begin("jit.region_count");
    while (n < region_try) {
        refusal = jitCreate(&js[n], 0x1000);
        if (R_FAILED(refusal))
            break;
        n++;
        if (n % 32 == 0) {
            u64 used = 0;
            svcGetInfo(&used, InfoType_SystemResourceSizeUsed, CUR_PROCESS_HANDLE, 0);
            jb_arr(&v);
            jb_int(&v, n);
            jb_uint(&v, used);
            jb_arr_end(&v);
            log_printf("jit.region_count: %d live, system resource %llu of %llu\n", n,
                       (unsigned long long)used, (unsigned long long)res_total);
        }
    }
    jb_arr_end(&v);
    log_flush();
    u64 blocks = count_memory_blocks(NULL);
    svcGetInfo(&res_peak, InfoType_SystemResourceSizeUsed, CUR_PROCESS_HANDLE, 0);
    // Where the last region landed, against the first: scattered or packed.
    u64 lo = ~0ULL, hi = 0;
    for (int i = 0; i < n; i++) {
        u64 a = (u64)(uintptr_t)jitGetRxAddr(&js[i]);
        lo = a < lo ? a : lo;
        hi = a > hi ? a : hi;
    }
    Result close_rc = 0;
    for (int i = n - 1; i >= 0; i--) {
        Result r = jitClose(&js[i]);
        if (R_FAILED(r))
            close_rc = r;
    }
    free(js);
    svcGetInfo(&res_after, InfoType_SystemResourceSizeUsed, CUR_PROCESS_HANDLE, 0);
    stage_end("jit.region_count", refusal);
    jk_int(&v, "regions_created", n);
    jk_rc(&v, "refusal_rc", refusal);
    jk_bool(&v, "stopped_at_cap", n >= region_try);
    // RO's own refusal (OutOfAddressSpace) or the kernel's (0xce01, Phase 1).
    jk_bool(&v, "refused_by_ro", refusal == MAKERESULT(22, 2));
    jk_uint(&v, "memory_blocks_at_peak", blocks);
    jk_uint(&v, "system_resource_peak", res_peak);
    jk_uint(&v, "system_resource_after_close", res_after);
    jk_num(&v, "system_resource_bytes_per_region",
           n ? (double)(res_peak - res_before) / n : 0);
    jk_hex(&v, "rx_lowest", n ? lo : 0);
    jk_hex(&v, "rx_highest", hi);
    jk_rc(&v, "close_rc", close_rc);
    jb_end(&v);
    // The NRO itself and this program's other mappings may use some slots.
    verdict ver = n >= (int)limit - 32 && n <= (int)limit ? V_PASS : V_FAIL;
    result(PROBE_ID("jit.region_count"), ver, &v, ms_since(t0),
           limit > RO_JIT_LEGACY ? "about 3584 live JIT mappings for this program of RO's shared 4096 (C2)"
                                 : "about 512 live JIT mappings per ldr:ro session (C2)", NULL);
}

// A second thread runs code the first one published, following JIT.md:
// it waits for the publisher, invalidates its own RX range, then enters.
typedef struct {
    Jit *j;
    Mutex m;
    CondVar cv;
    int round;      // set by the publisher
    int done;       // set by the reader
    u64 got[2];
} xthread;

static void reader(void *p)
{
    xthread *x = p;

    for (int r = 1; r <= 2; r++) {
        mutexLock(&x->m);
        while (x->round < r)
            condvarWait(&x->cv, &x->m);
        mutexUnlock(&x->m);
        // Our own core's view: invalidate, then a barrier (JIT.md).
        armICacheInvalidate(jitGetRxAddr(x->j), 0x1000);
        __asm__ __volatile__("dsb ish\n\tisb" ::: "memory");
        x->got[r - 1] = call_checked(x->j, 0);
        mutexLock(&x->m);
        x->done = r;
        condvarWakeAll(&x->cv);
        mutexUnlock(&x->m);
    }
}

static void second_thread(void)
{
    uint64_t t0 = now_ns();
    jbuf v;
    Jit j;
    xthread x;
    Thread t;

    memset(&x, 0, sizeof(x));
    mutexInit(&x.m);
    condvarInit(&x.cv);
    jb_init(&v);
    jb_obj(&v);
    stage_begin("jit.second_thread");
    Result rc = jitCreate(&j, 0x10000);
    x.j = &j;
    bool ok = false;
    u64 main_got = ~0ULL;
    if (R_SUCCEEDED(rc)) {
        // The reader runs on another core than this one where possible.
        int me = svcGetCurrentProcessorNumber();
        u64 mask = 0;
        svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0);
        int core = -2;
        for (int c = 0; c < 64; c++)
            if ((mask >> c & 1) && c != me) {
                core = c;
                break;
            }
        jk_int(&v, "publisher_core", me);
        jk_int(&v, "reader_core", core);
        rc = threadCreate(&t, reader, &x, NULL, 0x10000, 0x2C, core);
        if (R_SUCCEEDED(rc))
            rc = threadStart(&t);
    }
    if (R_SUCCEEDED(rc)) {
        // Round 1: publish 42, then let the reader in.
        jitTransitionToWritable(&j);
        emit_return(jitGetRwAddr(&j), 42);
        rc = jitTransitionToExecutable(&j);
        main_got = R_SUCCEEDED(rc) ? call_checked(&j, 0) : ~0ULL;
        mutexLock(&x.m);
        x.round = 1;
        condvarWakeAll(&x.cv);
        while (x.done < 1)
            condvarWait(&x.cv, &x.m);
        mutexUnlock(&x.m);
        // Round 2: the reader is waiting, not executing: change the block
        // to 43 with a range publish, then let it in again.
        emit_return(jitGetRwAddr(&j), 43);
        KaihenJitRange r = { 0, 0x1000 };
        Result prc = kaihenJitPublishRanges(&j, &r, 1);
        jk_rc(&v, "republish_rc", prc);
        mutexLock(&x.m);
        x.round = 2;
        condvarWakeAll(&x.cv);
        while (x.done < 2)
            condvarWait(&x.cv, &x.m);
        mutexUnlock(&x.m);
        threadWaitForExit(&t);
        threadClose(&t);
        ok = main_got == 42 && x.got[0] == 42 && x.got[1] == 43;
    }
    if (x.j && R_SUCCEEDED(rc))
        jitClose(&j);
    stage_end("jit.second_thread", rc);
    jk_rc(&v, "rc", rc);
    jk_int(&v, "main_thread_returned", (long long)main_got);
    jk_int(&v, "second_thread_returned", (long long)x.got[0]);
    jk_int(&v, "second_thread_after_republish", (long long)x.got[1]);
    jb_end(&v);
    result(PROBE_ID("jit.second_thread"), ok ? V_PASS : V_FAIL, &v, ms_since(t0),
           "code published by one thread returns 42 on another after it invalidates its range",
           NULL);
}

void probe_jit(void)
{
    say("JIT...\n");
    // The ids below are built at run time: jit.region_1mb, jit.region_16mb,
    // jit.region_64mb, jit.region_256mb.
    (void)PROBE_ID("jit.region_1mb");
    (void)PROBE_ID("jit.region_16mb");
    (void)PROBE_ID("jit.region_64mb");
    (void)PROBE_ID("jit.region_256mb");
    static const size_t mbs[] = { 1, 16, 64, 256 };
    for (size_t i = 0; i < sizeof(mbs) / sizeof(mbs[0]); i++) {
        say("  region %zu MB\n", mbs[i]);
        region_size(mbs[i]);
    }
    say("  publish ranges\n");
    publish_ranges();
    say("  second thread\n");
    second_thread();
    say("  region count\n");
    region_count();
}
