// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) probe - identity, memory, memory records, CPU,
// storage and network.
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <switch.h>

#include <kaihen.h>

#include "probes.h"

static u64 info(u32 type, Handle h, u64 sub, Result *rc_out)
{
    u64 v = 0;
    Result rc = svcGetInfo(&v, type, h, sub);

    if (rc_out)
        *rc_out = rc;
    return R_SUCCEEDED(rc) ? v : 0;
}

// ---- identity --------------------------------------------------------------

void probe_identity(void)
{
    uint64_t t0 = now_ns();
    jbuf v;
    char tmp[256];

    say("identity...\n");
    stage_begin("identity.firmware");
    jb_init(&v);
    jb_obj(&v);
    u32 hv = hosversionGet();
    jb_key(&v, "hosversion");
    jb_strf(&v, "%u.%u.%u", HOSVER_MAJOR(hv), HOSVER_MINOR(hv), HOSVER_MICRO(hv));
    Result rc = setsysInitialize();
    jk_rc(&v, "setsysInitialize_rc", rc);
    if (R_SUCCEEDED(rc)) {
        SetSysFirmwareVersion fw;
        memset(&fw, 0, sizeof(fw));
        Result frc = setsysGetFirmwareVersion(&fw);
        jk_rc(&v, "setsysGetFirmwareVersion_rc", frc);
        if (R_SUCCEEDED(frc)) {
            fw.display_version[sizeof(fw.display_version) - 1] = 0;
            jk_str(&v, "display_version", fw.display_version);
            jb_key(&v, "version");
            jb_strf(&v, "%u.%u.%u", fw.major, fw.minor, fw.micro);
        }
        setsysExit();
    }
    jb_end(&v);
    stage_end("identity.firmware", rc);
    result(PROBE_ID("identity.firmware"), V_MEASURED, &v, ms_since(t0),
           "a firmware kaiHEN 20261117.1 supports (23.0.1 or earlier, per news coverage)", NULL);

    // kaiHEN: the ldr:ro override from hbloader, then HEN's status.
    t0 = now_ns();
    stage_begin("identity.kaihen");
    jb_init(&v);
    jb_obj(&v);
    Service ro, hen;
    rc = kaihenGetRoSession(&ro);
    jk_rc(&v, "kaihenGetRoSession_rc", rc);
    verdict ver = V_FAIL;
    if (R_SUCCEEDED(rc)) {
        Result hrc = kaihenOpenHomebrewSession(&ro, &hen);
        jk_rc(&v, "kaihenOpenHomebrewSession_rc", hrc);
        if (R_SUCCEEDED(hrc)) {
            HenStatus st;
            memset(&st, 0, sizeof(st));
            Result src = henGetStatus(&hen, &st);
            jk_rc(&v, "henGetStatus_rc", src);
            if (R_SUCCEEDED(src)) {
                jk_uint(&v, "protocol_version", st.protocol_version);
                jk_uint(&v, "protocol_version_built_against", HEN_PROTOCOL_VERSION);
                jk_rc(&v, "initialization_result", st.initialization_result);
                ver = st.protocol_version == HEN_PROTOCOL_VERSION ? V_PASS : V_FAIL;
            }
            u32 plugins = 0;
            if (R_SUCCEEDED(henGetPluginCount(&hen, &plugins))) {
                jk_uint(&v, "plugin_count", plugins);
                jb_key(&v, "plugins");
                jb_arr(&v);
                for (u32 i = 0; i < plugins && i < HEN_MAX_PLUGINS; i++) {
                    HenPluginName name;
                    memset(&name, 0, sizeof(name));
                    if (R_SUCCEEDED(henGetPluginName(&hen, i, &name))) {
                        name.name[sizeof(name.name) - 1] = 0;
                        jb_str(&v, name.name);
                    }
                }
                jb_arr_end(&v);
            }
            serviceClose(&hen);
        }
    }
    jb_end(&v);
    stage_end("identity.kaihen", rc);
    result(PROBE_ID("identity.kaihen"), ver, &v, ms_since(t0),
           "HEN protocol version 7 (kaiHEN 20261117.1)", NULL);

    // How this program was started.
    t0 = now_ns();
    jb_init(&v);
    jb_obj(&v);
    jk_bool(&v, "is_nso", envIsNso());
    jk_bool(&v, "has_argv", envHasArgv());
    if (envHasArgv() && envGetArgv())
        jk_str(&v, "argv", (const char *)envGetArgv());
    const char *li = envGetLoaderInfo();
    u64 lis = envGetLoaderInfoSize();
    if (li && lis) {
        size_t n = lis < sizeof(tmp) - 1 ? lis : sizeof(tmp) - 1;
        memcpy(tmp, li, n);
        tmp[n] = 0;
        tmp[strcspn(tmp, "\r\n")] = 0;
        jk_str(&v, "loader_info", tmp);
    }
    jk_bool(&v, "heap_override", envHasHeapOverride());
    if (envHasHeapOverride())
        jk_uint(&v, "heap_override_bytes", envGetHeapOverrideSize());
    jk_int(&v, "applet_type", appletGetAppletType());
    jk_uint(&v, "is_application", info(InfoType_IsApplication, CUR_PROCESS_HANDLE, 0, NULL));
    jk_bool(&v, "own_process_handle", envGetOwnProcessHandle() != INVALID_HANDLE);
    jb_key(&v, "syscalls_hinted");
    jb_arr(&v);
    for (unsigned s = 0; s < 0x80; s++)
        if (envIsSyscallHinted(s))
            jb_hex(&v, s);
    jb_arr_end(&v);
    jb_end(&v);
    result(PROBE_ID("identity.start"), V_MEASURED, &v, ms_since(t0),
           "started by hbloader inside a game's process", NULL);

    // Operation mode and display.
    t0 = now_ns();
    jb_init(&v);
    jb_obj(&v);
    jk_str(&v, "operation_mode",
           appletGetOperationMode() == AppletOperationMode_Console ? "docked" : "handheld");
    jk_int(&v, "performance_mode", appletGetPerformanceMode());
    s32 w = 0, h = 0;
    rc = appletGetDefaultDisplayResolution(&w, &h);
    jk_rc(&v, "appletGetDefaultDisplayResolution_rc", rc);
    jk_int(&v, "display_width", w);
    jk_int(&v, "display_height", h);
    jb_end(&v);
    result(PROBE_ID("identity.display"), V_MEASURED, &v, ms_since(t0), NULL, NULL);
}

// ---- memory ------------------------------------------------------------------

u64 count_memory_blocks(u64 *all_blocks)
{
    u64 addr = 0, mapped = 0, all = 0;
    u64 end = info(InfoType_AslrRegionAddress, CUR_PROCESS_HANDLE, 0, NULL) +
              info(InfoType_AslrRegionSize, CUR_PROCESS_HANDLE, 0, NULL);

    while (addr < end) {
        MemoryInfo mi;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, addr)) || !mi.size)
            break;
        all++;
        if (mi.type != MemType_Unmapped && mi.type != MemType_Reserved)
            mapped++;
        if (mi.addr + mi.size <= addr)
            break;
        addr = mi.addr + mi.size;
    }
    if (all_blocks)
        *all_blocks = all;
    return mapped;
}

// The largest free block inside the alias region.
static bool find_alias_space(u64 *start, u64 *size)
{
    u64 base = info(InfoType_AliasRegionAddress, CUR_PROCESS_HANDLE, 0, NULL);
    u64 end = base + info(InfoType_AliasRegionSize, CUR_PROCESS_HANDLE, 0, NULL);
    u64 addr = base, best = 0, best_size = 0;

    while (addr < end) {
        MemoryInfo mi;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, addr)) || !mi.size)
            break;
        if (mi.type == MemType_Unmapped) {
            u64 s = mi.addr < base ? base : mi.addr;
            u64 e = mi.addr + mi.size > end ? end : mi.addr + mi.size;
            s = (s + 0x1fffff) & ~0x1fffffUL;
            if (e > s && e - s > best_size) {
                best = s;
                best_size = e - s;
            }
        }
        if (mi.addr + mi.size <= addr)
            break;
        addr = mi.addr + mi.size;
    }
    *start = best;
    *size = best_size & ~0x1fffffUL;
    return best_size != 0;
}

#define STEP (64UL << 20)
#define MAP_CAP (24ULL << 30)   // stop well past the console's 12 GB

void probe_memory(bool giveback)
{
    uint64_t t0 = now_ns();
    jbuf v;
    Result rc;

    say("memory...\n");
    jb_init(&v);
    jb_obj(&v);
    static const struct {
        const char *name;
        u32 addr, size;
    } regions[] = {
        { "alias", InfoType_AliasRegionAddress, InfoType_AliasRegionSize },
        { "heap", InfoType_HeapRegionAddress, InfoType_HeapRegionSize },
        { "stack", InfoType_StackRegionAddress, InfoType_StackRegionSize },
        { "aslr", InfoType_AslrRegionAddress, InfoType_AslrRegionSize },
    };
    for (size_t i = 0; i < sizeof(regions) / sizeof(regions[0]); i++) {
        jb_key(&v, regions[i].name);
        jb_obj(&v);
        jk_hex(&v, "address", info(regions[i].addr, CUR_PROCESS_HANDLE, 0, NULL));
        jk_hex(&v, "size", info(regions[i].size, CUR_PROCESS_HANDLE, 0, NULL));
        jb_end(&v);
    }
    u64 x = info(InfoType_AliasRegionExtraSize, CUR_PROCESS_HANDLE, 0, &rc);
    jk_hex(&v, "alias_extra_size", x);
    jk_rc(&v, "alias_extra_size_rc", rc);
    x = info(InfoType_AddressSpaceSize, CUR_PROCESS_HANDLE, 0, &rc);
    jk_hex(&v, "address_space_size", x);
    jk_rc(&v, "address_space_size_rc", rc);
    jk_uint(&v, "total_memory", info(InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0, NULL));
    jk_uint(&v, "used_memory", info(InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0, NULL));
    jk_uint(&v, "total_non_system_memory",
            info(InfoType_TotalNonSystemMemorySize, CUR_PROCESS_HANDLE, 0, NULL));
    jk_uint(&v, "used_non_system_memory",
            info(InfoType_UsedNonSystemMemorySize, CUR_PROCESS_HANDLE, 0, NULL));
    jk_uint(&v, "system_resource_total",
            info(InfoType_SystemResourceSizeTotal, CUR_PROCESS_HANDLE, 0, NULL));
    jk_uint(&v, "system_resource_used",
            info(InfoType_SystemResourceSizeUsed, CUR_PROCESS_HANDLE, 0, NULL));
    jk_bool(&v, "heap_override", envHasHeapOverride());
    jk_uint(&v, "heap_override_bytes", envHasHeapOverride() ? envGetHeapOverrideSize() : 0);
    jk_uint(&v, "malloc_heap_total", heapGetTotalSize());
    jk_uint(&v, "malloc_heap_free", heapGetFreeSize());
    u64 all = 0, blocks = count_memory_blocks(&all);
    jk_uint(&v, "memory_blocks_mapped", blocks);
    jk_uint(&v, "memory_blocks_all", all);
    jb_end(&v);
    result(giveback ? PROBE_ID("memory.regions_giveback") : PROBE_ID("memory.regions"),
           V_MEASURED, &v, ms_since(t0),
           "alias region 128 GB; stack region 2 GB (C5)", NULL);

    // svcMapPhysicalMemory in 64 MB steps until the kernel refuses (C5).
    t0 = now_ns();
    u64 start = 0, space = 0, mapped = 0;
    Result refusal = 0;
    jb_init(&v);
    jb_obj(&v);
    if (!find_alias_space(&start, &space)) {
        jb_end(&v);
        result(giveback ? PROBE_ID("memory.physical_giveback") : PROBE_ID("memory.physical"),
               V_FAIL, &v, ms_since(t0), "svcMapPhysicalMemory maps guest data in the alias region (C5)",
               "no free space found in the alias region");
        return;
    }
    jk_hex(&v, "alias_free_start", start);
    jk_hex(&v, "alias_free_size", space);
    stage_begin(giveback ? "memory.physical_giveback" : "memory.physical");
    uint64_t tmap = now_ns();
    while (mapped + STEP <= space && mapped < MAP_CAP) {
        refusal = svcMapPhysicalMemory((void *)(start + mapped), STEP);
        if (R_FAILED(refusal))
            break;
        // Fresh memory is usable and (Chromium NX says) cleared.
        volatile u64 *p = (volatile u64 *)(start + mapped);
        if (p[0] != 0 || p[STEP / 8 - 1] != 0)
            jk_bool(&v, "fresh_memory_not_cleared", true);
        p[0] = 1;
        p[STEP / 8 - 1] = 1;
        mapped += STEP;
        if ((mapped & ((1ULL << 30) - 1)) == 0) {
            say("  mapped %llu MB\n", (unsigned long long)(mapped >> 20));
            log_flush();
        }
    }
    double map_ms = ms_since(tmap);
    u64 blocks_mapped = count_memory_blocks(NULL);
    u64 free_after = info(InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0, NULL) -
                     info(InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0, NULL);
    uint64_t tun = now_ns();
    Result unmap_rc = 0;
    for (u64 off = mapped; off; off -= STEP) {
        Result r = svcUnmapPhysicalMemory((void *)(start + off - STEP), STEP);
        if (R_FAILED(r))
            unmap_rc = r;
    }
    stage_end(giveback ? "memory.physical_giveback" : "memory.physical", refusal);
    jk_uint(&v, "mapped_bytes", mapped);
    jk_uint(&v, "mapped_mb", mapped >> 20);
    jk_rc(&v, "refusal_rc", refusal);
    jk_bool(&v, "stopped_at_cap", mapped >= MAP_CAP);
    jk_num(&v, "map_ms", map_ms);
    jk_num(&v, "unmap_ms", ms_since(tun));
    jk_rc(&v, "unmap_rc", unmap_rc);
    jk_uint(&v, "memory_blocks_while_mapped", blocks_mapped);
    jk_uint(&v, "free_after_mapping", free_after);
    jb_end(&v);
    result(giveback ? PROBE_ID("memory.physical_giveback") : PROBE_ID("memory.physical"),
           giveback ? (mapped >= (2ULL << 30) ? V_PASS : V_FAIL) : V_MEASURED, &v, ms_since(t0),
           giveback ? "several GB for the guest once the heap is given back (C5; Chromium NX's "
                      "guest had 1.6 GB+)"
                    : "little or nothing while the loader's heap holds the memory",
           NULL);
}

// ---- memory records (C6), memory variant only ---------------------------------

#define PIECE (64UL << 10)       // see ADR 0007: records, not bytes, are measured
#define PIECE_STRIDE (128UL << 10)
#define PIECE_CAP 12000
#define CHECK_EVERY 250

// Whether the SD card still answers: a small write, read back.
static bool sd_alive(unsigned n)
{
    char path[256], buf[32] = "";
    FILE *f = fopen(probe_path(path, sizeof(path), "cache/records-probe.txt"), "w");

    if (!f)
        return false;
    bool ok = fprintf(f, "%u\n", n) > 0;
    ok = fflush(f) == 0 && ok;
    ok = fsync(fileno(f)) == 0 && ok;
    fclose(f);
    f = fopen(path, "r");
    if (!f)
        return false;
    ok = fgets(buf, sizeof(buf), f) && (unsigned)strtoul(buf, NULL, 10) == n && ok;
    fclose(f);
    return ok;
}

void probe_records(void)
{
    uint64_t t0 = now_ns();
    jbuf v;
    u64 start = 0, space = 0;
    unsigned pieces = 0;
    Result refusal = 0;
    bool sd_ok = true, resource_stop = false;
    u64 blocks0 = count_memory_blocks(NULL);
    u64 res_total = info(InfoType_SystemResourceSizeTotal, CUR_PROCESS_HANDLE, 0, NULL);

    say("memory records (up to %d pieces of %lu KB)...\n", PIECE_CAP, PIECE >> 10);
    jb_init(&v);
    jb_obj(&v);
    jk_uint(&v, "piece_bytes", PIECE);
    jk_uint(&v, "stride_bytes", PIECE_STRIDE);
    jk_uint(&v, "blocks_before", blocks0);
    jk_uint(&v, "system_resource_total", res_total);
    if (!find_alias_space(&start, &space) || space < (u64)PIECE_CAP * PIECE_STRIDE) {
        jb_end(&v);
        result(PROBE_ID("memory.records"), V_NOT_RUN, &v, ms_since(t0),
               "about 10,000 records before the kernel stops serving the process (C6)",
               "not enough free alias space (%llu MB)", (unsigned long long)(space >> 20));
        return;
    }
    jb_key(&v, "checkpoints");
    jb_arr(&v);
    stage_begin("memory.records");
    while (pieces < PIECE_CAP) {
        refusal = svcMapPhysicalMemory((void *)(start + (u64)pieces * PIECE_STRIDE), PIECE);
        if (R_FAILED(refusal))
            break;
        pieces++;
        if (pieces % CHECK_EVERY == 0) {
            u64 all = 0, mapped = count_memory_blocks(&all);
            u64 used = info(InfoType_SystemResourceSizeUsed, CUR_PROCESS_HANDLE, 0, NULL);
            // A breadcrumb first (C1), then the test that may hang.
            log_printf("records: %u pieces, %llu mapped blocks, %llu all, resource %llu/%llu\n",
                       pieces, (unsigned long long)mapped, (unsigned long long)all,
                       (unsigned long long)used, (unsigned long long)res_total);
            log_flush();
            say("  %u pieces, %llu blocks\n", pieces, (unsigned long long)mapped);
            sd_ok = sd_alive(pieces);
            jb_obj(&v);
            jk_uint(&v, "pieces", pieces);
            jk_uint(&v, "blocks_mapped", mapped);
            jk_uint(&v, "blocks_all", all);
            jk_uint(&v, "system_resource_used", used);
            jk_bool(&v, "sd_ok", sd_ok);
            jb_end(&v);
            if (!sd_ok)
                break;
            // Leave headroom in the process's own kernel resource: past it,
            // nothing (not even the SD card) answers.
            if (res_total && used > res_total / 100 * 95) {
                resource_stop = true;
                break;
            }
        }
    }
    jb_arr_end(&v);
    u64 blocks_peak = count_memory_blocks(NULL);
    u64 res_peak = info(InfoType_SystemResourceSizeUsed, CUR_PROCESS_HANDLE, 0, NULL);
    // Give every piece back before anything else needs the kernel.
    Result unmap_rc = 0;
    for (unsigned i = pieces; i; i--) {
        Result r = svcUnmapPhysicalMemory((void *)(start + (u64)(i - 1) * PIECE_STRIDE), PIECE);
        if (R_FAILED(r))
            unmap_rc = r;
    }
    stage_end("memory.records", refusal);
    bool sd_after = sd_alive(0);
    jk_uint(&v, "pieces_mapped", pieces);
    jk_rc(&v, "refusal_rc", refusal);
    jk_bool(&v, "stopped_at_cap", pieces >= PIECE_CAP);
    jk_bool(&v, "stopped_for_sd", !sd_ok);
    jk_uint(&v, "blocks_peak", blocks_peak);
    jk_uint(&v, "system_resource_peak", res_peak);
    jk_rc(&v, "unmap_rc", unmap_rc);
    jk_bool(&v, "sd_ok_after_unmap", sd_after);
    jk_bool(&v, "stopped_for_resource", resource_stop);
    jb_end(&v);
    char path[256];
    remove(probe_path(path, sizeof(path), "cache/records-probe.txt"));
    // Expected: refusal or SD failure around 10,000 records (C6).
    // Pass: a limit showed itself (refusal, SD failure, or the kernel
    // resource nearly spent) at 8,000-12,500 blocks. Anything else changes C6.
    bool limit_seen = R_FAILED(refusal) || !sd_ok || resource_stop;
    verdict ver = limit_seen && blocks_peak >= 8000 && blocks_peak <= 12500 ? V_PASS : V_FAIL;
    result(PROBE_ID("memory.records"), ver, &v, ms_since(t0),
           "about 10,000 records before the kernel stops serving the process (C6); gx stops at 8,500",
           NULL);
}

// ---- CPU ---------------------------------------------------------------------

#define WORK_ITERATIONS 200000000ULL

typedef struct {
    u64 ticks;
    u64 sink;
    int core;
} work_arg;

static void work(void *p)
{
    work_arg *a = p;
    u64 x = 88172645463325252ULL, t = armGetSystemTick();

    for (u64 i = 0; i < WORK_ITERATIONS; i++) {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
    }
    a->ticks = armGetSystemTick() - t;
    a->sink = x;
    a->core = svcGetCurrentProcessorNumber();
}

void probe_cpu(void)
{
    uint64_t t0 = now_ns();
    jbuf v;
    u64 mask = info(InfoType_CoreMask, CUR_PROCESS_HANDLE, 0, NULL);
    u64 prio = info(InfoType_PriorityMask, CUR_PROCESS_HANDLE, 0, NULL);
    work_arg args[64];
    Thread th[64];
    int cores[64], n = 0;

    say("CPU...\n");
    for (int c = 0; c < 64; c++)
        if (mask >> c & 1)
            cores[n++] = c;
    jb_init(&v);
    jb_obj(&v);
    jk_hex(&v, "core_mask", mask);
    jk_hex(&v, "priority_mask", prio);
    jk_int(&v, "cores_usable", n);
    jk_uint(&v, "tick_frequency", armGetSystemTickFreq());
    jk_uint(&v, "free_threads", info(InfoType_FreeThreadCount, CUR_PROCESS_HANDLE, 0, NULL));
    jk_uint(&v, "iterations", WORK_ITERATIONS);
    stage_begin("cpu.workload");
    jb_key(&v, "one_at_a_time_ms");
    jb_obj(&v);
    for (int i = 0; i < n; i++) {
        char k[16];
        memset(&args[i], 0, sizeof(args[i]));
        snprintf(k, sizeof(k), "core%d", cores[i]);
        Result rc = threadCreate(&th[i], work, &args[i], NULL, 0x10000, 0x2C, cores[i]);
        if (R_SUCCEEDED(rc) && R_SUCCEEDED(rc = threadStart(&th[i]))) {
            threadWaitForExit(&th[i]);
            jk_num(&v, k, (double)armTicksToNs(args[i].ticks) / 1e6);
        } else {
            jk_rc(&v, k, rc);
        }
        threadClose(&th[i]);
    }
    jb_end(&v);
    // All at once.
    for (int i = 0; i < n; i++) {
        memset(&args[i], 0, sizeof(args[i]));
        if (R_FAILED(threadCreate(&th[i], work, &args[i], NULL, 0x10000, 0x2C, cores[i])))
            args[i].core = -1;
    }
    for (int i = 0; i < n; i++)
        if (args[i].core >= 0)
            threadStart(&th[i]);
    jb_key(&v, "all_at_once_ms");
    jb_obj(&v);
    for (int i = 0; i < n; i++) {
        char k[16];
        snprintf(k, sizeof(k), "core%d", cores[i]);
        if (args[i].core >= 0) {
            threadWaitForExit(&th[i]);
            threadClose(&th[i]);
            jk_num(&v, k, (double)armTicksToNs(args[i].ticks) / 1e6);
        }
    }
    jb_end(&v);
    stage_end("cpu.workload", 0);
    jb_end(&v);
    result(PROBE_ID("cpu.cores"), n >= 3 ? V_MEASURED : V_FAIL, &v, ms_since(t0),
           "more than three cores usable on Switch 2 (Chromium NX host_nx.c cores_init)", NULL);
}

// ---- storage -----------------------------------------------------------------

#define IO_CHUNK (1UL << 20)
#define IO_TOTAL (64UL << 20)
#define SMALL_FILES 2000

void probe_storage(void)
{
    uint64_t t0 = now_ns();
    jbuf v;
    char path[256], name[64];
    s64 free_space = 0, total_space = 0;
    FsFileSystem *sd = fsdevGetDeviceFileSystem("sdmc");

    say("storage...\n");
    jb_init(&v);
    jb_obj(&v);
    if (sd) {
        jk_rc(&v, "free_space_rc", fsFsGetFreeSpace(sd, "/", &free_space));
        jk_rc(&v, "total_space_rc", fsFsGetTotalSpace(sd, "/", &total_space));
    }
    jk_int(&v, "free_bytes", free_space);
    jk_int(&v, "total_bytes", total_space);
    jb_end(&v);
    result(PROBE_ID("storage.space"), V_MEASURED, &v, ms_since(t0), NULL, NULL);

    if (free_space < (s64)(256UL << 20)) {
        result(PROBE_ID("storage.sequential"), V_NOT_RUN, NULL, 0, NULL,
               "less than 256 MB free on the SD card");
        result(PROBE_ID("storage.small_files"), V_NOT_RUN, NULL, 0, NULL,
               "less than 256 MB free on the SD card");
        return;
    }

    // 64 MB written, synced, read back and checked.
    t0 = now_ns();
    jb_init(&v);
    jb_obj(&v);
    u8 *buf = malloc(IO_CHUNK);
    bool ok = buf != NULL;
    probe_path(path, sizeof(path), "cache/probe-io.bin");
    stage_begin("storage.sequential");
    uint64_t tw = now_ns();
    FILE *f = ok ? fopen(path, "wb") : NULL;
    ok = ok && f;
    for (u64 off = 0; ok && off < IO_TOTAL; off += IO_CHUNK) {
        for (size_t i = 0; i < IO_CHUNK; i += 8)
            *(u64 *)(buf + i) = off + i;
        ok = fwrite(buf, 1, IO_CHUNK, f) == IO_CHUNK;
    }
    if (f) {
        ok = fflush(f) == 0 && fsync(fileno(f)) == 0 && ok;
        fclose(f);
    }
    double write_ms = ms_since(tw);
    uint64_t tr = now_ns();
    f = ok ? fopen(path, "rb") : NULL;
    bool same = f != NULL;
    for (u64 off = 0; same && off < IO_TOTAL; off += IO_CHUNK) {
        same = fread(buf, 1, IO_CHUNK, f) == IO_CHUNK;
        for (size_t i = 0; same && i < IO_CHUNK; i += 8)
            same = *(u64 *)(buf + i) == off + i;
    }
    if (f)
        fclose(f);
    double read_ms = ms_since(tr);
    remove(path);
    free(buf);
    stage_end("storage.sequential", ok && same ? 0 : -1);
    jk_uint(&v, "bytes", IO_TOTAL);
    jk_num(&v, "write_ms", write_ms);
    jk_num(&v, "read_ms", read_ms);
    jk_num(&v, "write_mb_s", write_ms > 0 ? (IO_TOTAL >> 20) / (write_ms / 1000) : 0);
    jk_num(&v, "read_mb_s", read_ms > 0 ? (IO_TOTAL >> 20) / (read_ms / 1000) : 0);
    jk_bool(&v, "write_ok", ok);
    jk_bool(&v, "read_back_ok", same);
    jb_end(&v);
    result(PROBE_ID("storage.sequential"), ok && same ? V_MEASURED : V_FAIL, &v, ms_since(t0),
           NULL, ok && same ? NULL : "write or read-back failed");

    // 2,000 small files: created, then removed.
    t0 = now_ns();
    jb_init(&v);
    jb_obj(&v);
    stage_begin("storage.small_files");
    probe_path(path, sizeof(path), "cache/probe-files");
    mkdir(path, 0777);
    int made = 0;
    uint64_t tc = now_ns();
    for (int i = 0; i < SMALL_FILES; i++) {
        snprintf(name, sizeof(name), "cache/probe-files/f%04d.txt", i);
        f = fopen(probe_path(path, sizeof(path), name), "w");
        if (!f)
            break;
        fprintf(f, "%d\n", i);
        fclose(f);
        made++;
    }
    double create_ms = ms_since(tc);
    uint64_t td = now_ns();
    int removed = 0;
    for (int i = 0; i < made; i++) {
        snprintf(name, sizeof(name), "cache/probe-files/f%04d.txt", i);
        if (remove(probe_path(path, sizeof(path), name)) == 0)
            removed++;
    }
    rmdir(probe_path(path, sizeof(path), "cache/probe-files"));
    double delete_ms = ms_since(td);
    stage_end("storage.small_files", made == SMALL_FILES ? 0 : -1);
    jk_int(&v, "created", made);
    jk_int(&v, "removed", removed);
    jk_num(&v, "create_ms", create_ms);
    jk_num(&v, "delete_ms", delete_ms);
    jb_end(&v);
    result(PROBE_ID("storage.small_files"), made == SMALL_FILES ? V_MEASURED : V_FAIL, &v,
           ms_since(t0), NULL, made == SMALL_FILES ? NULL : "could not create every file");
}

// ---- network -----------------------------------------------------------------

#define TTR_HOST "www.toontownrewritten.com"

void probe_network(void)
{
    uint64_t t0 = now_ns();
    jbuf v;

    say("network (DNS and a TCP connect to %s:443; nothing is sent)...\n", TTR_HOST);
    jb_init(&v);
    jb_obj(&v);
    Result rc = nifmInitialize(NifmServiceType_User);
    jk_rc(&v, "nifmInitialize_rc", rc);
    if (R_SUCCEEDED(rc)) {
        NifmInternetConnectionType type = 0;
        u32 strength = 0;
        NifmInternetConnectionStatus status = 0;
        Result src = nifmGetInternetConnectionStatus(&type, &strength, &status);
        jk_rc(&v, "status_rc", src);
        jk_int(&v, "connection_type", type);
        jk_int(&v, "connection_status", status);
        nifmExit();
    }

    stage_begin("network.dns");
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    uint64_t td = now_ns();
    int gai = getaddrinfo(TTR_HOST, "443", &hints, &res);
    double dns_ms = ms_since(td);
    stage_end("network.dns", gai);
    jk_int(&v, "getaddrinfo", gai);
    jk_num(&v, "dns_ms", dns_ms);
    int addrs = 0;
    for (struct addrinfo *a = res; a; a = a->ai_next)
        addrs++;
    jk_int(&v, "addresses", addrs);
    jb_end(&v);
    result(PROBE_ID("network.dns"), gai == 0 && addrs ? V_PASS : V_FAIL, &v, ms_since(t0),
           "name resolution works from the homebrew process", gai ? "getaddrinfo failed" : NULL);

    t0 = now_ns();
    jb_init(&v);
    jb_obj(&v);
    if (gai != 0 || !res) {
        jb_end(&v);
        result(PROBE_ID("network.tcp443"), V_NOT_RUN, &v, 0, "a TCP connect to port 443 succeeds",
               "DNS failed");
        return;
    }
    stage_begin("network.tcp443");
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    int err = -1;
    double connect_ms = 0;
    if (fd >= 0) {
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
        uint64_t tc = now_ns();
        int c = connect(fd, res->ai_addr, res->ai_addrlen);
        if (c == 0) {
            err = 0;
        } else if (errno == EINPROGRESS) {
            struct pollfd pfd = { .fd = fd, .events = POLLOUT };
            if (poll(&pfd, 1, 5000) == 1) {
                socklen_t len = sizeof(err);
                getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
            } else {
                err = ETIMEDOUT;
            }
        } else {
            err = errno;
        }
        connect_ms = ms_since(tc);
        // Connect only: nothing is sent (CLAUDE.md rule 5).
        close(fd);
    }
    stage_end("network.tcp443", err);
    freeaddrinfo(res);
    jk_int(&v, "socket_fd_ok", fd >= 0);
    jk_int(&v, "connect_errno", err);
    jk_num(&v, "connect_ms", connect_ms);
    jb_end(&v);
    result(PROBE_ID("network.tcp443"), err == 0 ? V_PASS : V_FAIL, &v, ms_since(t0),
           "a TCP connect to port 443 succeeds", err ? "connect failed" : NULL);
}
