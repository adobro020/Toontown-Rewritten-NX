// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) probe - results and report files. See report.h.
#include "report.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <switch.h>

#include "log.h"

// ---- paths -----------------------------------------------------------------

const char *probe_path(char *out, size_t cap, const char *rel)
{
    // Rule 6, by construction: nothing but a plain relative name under our
    // root is ever turned into a path. A bad name is a bug in this program;
    // stop before any file is touched.
    bool bad = !rel || !*rel || rel[0] == '/' || strstr(rel, "..") || strchr(rel, ':') ||
               strchr(rel, '\\');
    int n = bad ? -1 : snprintf(out, cap, "%s/%s", PROBE_ROOT, rel);

    if (n < 0 || (size_t)n >= cap) {
        log_printf("probe: refusing path '%s'\n", rel ? rel : "(null)");
        log_flush();
        diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_BadInput));
    }
    return out;
}

int probe_dirs(void)
{
    // mkdir of an existing directory fails with EEXIST: fine.
    static const char *const dirs[] = { "sdmc:/switch", PROBE_ROOT, PROBE_ROOT "/logs",
                                        PROBE_ROOT "/cache", PROBE_ROOT "/data" };
    int rc = 0;

    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++)
        if (mkdir(dirs[i], 0777) != 0 && errno != EEXIST)
            rc = -1;
    return rc;
}

// ---- JSON ------------------------------------------------------------------

void jb_init(jbuf *b)
{
    memset(b, 0, sizeof(*b));
}

void jb_free(jbuf *b)
{
    free(b->p);
    jb_init(b);
}

static void put(jbuf *b, const char *s, size_t n)
{
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        while (cap < b->len + n + 1)
            cap *= 2;
        char *p = realloc(b->p, cap);
        if (!p)
            return;   // a short report beats a crash; the log has the rest
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = 0;
}

void jb_raw(jbuf *b, const char *s)
{
    put(b, s, strlen(s));
}

static void comma(jbuf *b)
{
    if (b->need_comma)
        put(b, ",", 1);
    b->need_comma = true;
}

void jb_obj(jbuf *b)
{
    comma(b);
    put(b, "{", 1);
    b->need_comma = false;
}

void jb_end(jbuf *b)
{
    put(b, "}", 1);
    b->need_comma = true;
}

void jb_arr(jbuf *b)
{
    comma(b);
    put(b, "[", 1);
    b->need_comma = false;
}

void jb_arr_end(jbuf *b)
{
    put(b, "]", 1);
    b->need_comma = true;
}

static void str_body(jbuf *b, const char *s)
{
    put(b, "\"", 1);
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        char esc[8];

        if (c == '"' || c == '\\') {
            esc[0] = '\\';
            esc[1] = (char)c;
            put(b, esc, 2);
        } else if (c < 0x20 || c == 0x7f) {
            snprintf(esc, sizeof(esc), "\\u%04x", c);
            put(b, esc, 6);
        } else {
            put(b, (const char *)&c, 1);
        }
    }
    put(b, "\"", 1);
}

void jb_key(jbuf *b, const char *k)
{
    comma(b);
    str_body(b, k);
    put(b, ":", 1);
    b->need_comma = false;
}

void jb_str(jbuf *b, const char *s)
{
    comma(b);
    if (s)
        str_body(b, s);
    else
        put(b, "null", 4);
}

void jb_strf(jbuf *b, const char *fmt, ...)
{
    char tmp[512];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    jb_str(b, tmp);
}

void jb_int(jbuf *b, long long v)
{
    char tmp[32];

    comma(b);
    snprintf(tmp, sizeof(tmp), "%lld", v);
    jb_raw(b, tmp);
}

void jb_uint(jbuf *b, unsigned long long v)
{
    char tmp[32];

    comma(b);
    snprintf(tmp, sizeof(tmp), "%llu", v);
    jb_raw(b, tmp);
}

void jb_hex(jbuf *b, unsigned long long v)
{
    jb_strf(b, "0x%llx", v);
}

void jb_num(jbuf *b, double v)
{
    char tmp[64];

    comma(b);
    snprintf(tmp, sizeof(tmp), "%.3f", v);
    jb_raw(b, tmp);
}

void jb_bool(jbuf *b, bool v)
{
    comma(b);
    jb_raw(b, v ? "true" : "false");
}

void jk_str(jbuf *b, const char *k, const char *s) { jb_key(b, k); jb_str(b, s); }
void jk_int(jbuf *b, const char *k, long long v) { jb_key(b, k); jb_int(b, v); }
void jk_uint(jbuf *b, const char *k, unsigned long long v) { jb_key(b, k); jb_uint(b, v); }
void jk_hex(jbuf *b, const char *k, unsigned long long v) { jb_key(b, k); jb_hex(b, v); }
void jk_num(jbuf *b, const char *k, double v) { jb_key(b, k); jb_num(b, v); }
void jk_bool(jbuf *b, const char *k, bool v) { jb_key(b, k); jb_bool(b, v); }
void jk_rc(jbuf *b, const char *k, uint32_t rc) { jb_key(b, k); jb_strf(b, "0x%x", rc); }

// ---- time ------------------------------------------------------------------

uint64_t now_ns(void)
{
    // cntpct_el0 (armGetSystemTick); cntvct_el0 kills the process (C4).
    return armTicksToNs(armGetSystemTick());
}

double ms_since(uint64_t start_ns)
{
    return (double)(now_ns() - start_ns) / 1e6;
}

// ---- results ---------------------------------------------------------------

static FILE *results_file;
static log_redactor results_filter;   // rule 4 holds at this sink too
static int session;
static char mode_name[16] = "unknown";
static char variant_name[16] = "main";
static jbuf session_results;   // the JSON array for probe-report.json
static int n_pass, n_fail, n_measured, n_not_run;

static const char *verdict_name(verdict v)
{
    switch (v) {
    case V_PASS: return "pass";
    case V_FAIL: return "fail";
    case V_MEASURED: return "measured";
    default: return "not_run";
    }
}

static void results_out(void *ctx, const char *data, size_t len)
{
    FILE *f = ctx;

    if (f)
        fwrite(data, 1, len, f);
}

void results_open(const char *mode, const char *variant)
{
    char path[256];
    FILE *f;

    snprintf(mode_name, sizeof(mode_name), "%s", mode);
    snprintf(variant_name, sizeof(variant_name), "%s", variant);
    f = fopen(probe_path(path, sizeof(path), "logs/probe-session.txt"), "r");
    if (f) {
        if (fscanf(f, "%d", &session) != 1)
            session = 0;
        fclose(f);
    }
    session++;
    f = fopen(path, "w");
    if (f) {
        fprintf(f, "%d\n", session);
        fflush(f);
        fsync(fileno(f));
        fclose(f);
    }
    results_file = fopen(probe_path(path, sizeof(path), "logs/probe-results.jsonl"), "a");
    log_redactor_init(&results_filter, results_out, results_file);
    jb_init(&session_results);
    jb_arr(&session_results);
}

int results_session(void)
{
    return session;
}

const char *results_mode(void)
{
    return mode_name;
}

void result(const char *probe, verdict v, jbuf *value, double duration_ms, const char *expected,
            const char *reason_fmt, ...)
{
    char reason[512] = "";
    jbuf line;

    if (reason_fmt) {
        va_list ap;
        va_start(ap, reason_fmt);
        vsnprintf(reason, sizeof(reason), reason_fmt, ap);
        va_end(ap);
    }
    jb_init(&line);
    jb_obj(&line);
    jk_int(&line, "session", session);
    jk_str(&line, "commit", PROBE_COMMIT);
    jk_str(&line, "variant", variant_name);
    jk_str(&line, "mode", mode_name);
    jk_str(&line, "probe", probe);
    jk_str(&line, "verdict", verdict_name(v));
    jk_num(&line, "duration_ms", duration_ms);
    if (expected)
        jk_str(&line, "expected", expected);
    if (reason[0])
        jk_str(&line, "reason", reason);
    jb_key(&line, "value");
    if (value && value->p)
        jb_raw(&line, value->p);
    else
        jb_raw(&line, "{}");
    line.need_comma = true;
    jb_end(&line);

    if (results_file && line.p) {
        log_redactor_feed(&results_filter, line.p, line.len);
        log_redactor_feed(&results_filter, "\n", 1);
        fflush(results_file);
        fsync(fileno(results_file));
    }
    if (line.p) {
        jb_raw(&session_results, session_results.need_comma ? "," : "");
        jb_raw(&session_results, line.p);
        session_results.need_comma = true;
    }
    switch (v) {
    case V_PASS: n_pass++; break;
    case V_FAIL: n_fail++; break;
    case V_MEASURED: n_measured++; break;
    default: n_not_run++; break;
    }
    log_printf("RESULT %s %s %.1f ms%s%s\n", probe, verdict_name(v), duration_ms,
               reason[0] ? " - " : "", reason);
    log_flush();
    jb_free(&line);
    if (value)
        jb_free(value);
}

int results_count(int *pass, int *fail, int *measured, int *not_run)
{
    if (pass) *pass = n_pass;
    if (fail) *fail = n_fail;
    if (measured) *measured = n_measured;
    if (not_run) *not_run = n_not_run;
    return n_pass + n_fail + n_measured + n_not_run;
}

void results_write_report(void)
{
    char path[256];
    FILE *f = fopen(probe_path(path, sizeof(path), "logs/probe-report.json"), "w");
    log_redactor filter;

    if (!f)
        return;
    log_redactor_init(&filter, results_out, f);
    char head[256];
    snprintf(head, sizeof(head),
             "{\"format\":1,\"program\":\"Toontown-Rewritten-NX probe (unofficial)\",\"commit\":\"%s\","
             "\"session\":%d,\"variant\":\"%s\",\"mode\":\"%s\",\"results\":",
             PROBE_COMMIT, session, variant_name, mode_name);
    log_redactor_feed(&filter, head, strlen(head));
    if (session_results.p)
        log_redactor_feed(&filter, session_results.p, session_results.len);
    log_redactor_feed(&filter, "]}\n", 3);
    fflush(f);
    fsync(fileno(f));
    fclose(f);
}

// ---- the destructive probes' marker ------------------------------------------

void marker_set(const char *probe, verdict ended, const char *expected)
{
    char path[256];
    FILE *f = fopen(probe_path(path, sizeof(path), "logs/probe-pending.txt"), "w");

    if (!f)
        return;
    // Three lines: probe, verdict if it does not return, expectation.
    fprintf(f, "%s\n%d\n%s\n", probe, (int)ended, expected);
    fflush(f);
    fsync(fileno(f));
    fclose(f);
}

void marker_clear(void)
{
    char path[256];

    remove(probe_path(path, sizeof(path), "logs/probe-pending.txt"));
}

// The last non-empty line of logs/probe.log, read before this session
// writes to it.
static void last_log_line(char *out, size_t cap)
{
    char path[256], buf[4096];
    FILE *f = fopen(probe_path(path, sizeof(path), "logs/probe.log"), "rb");
    size_t n = 0;

    out[0] = 0;
    if (!f)
        return;
    if (fseek(f, 0, SEEK_END) == 0) {
        long size = ftell(f);
        long from = size > (long)sizeof(buf) - 1 ? size - (long)sizeof(buf) + 1 : 0;
        fseek(f, from, SEEK_SET);
        n = fread(buf, 1, sizeof(buf) - 1, f);
    }
    fclose(f);
    buf[n] = 0;
    while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r'))
        buf[--n] = 0;
    char *start = strrchr(buf, '\n');
    snprintf(out, cap, "%s", start ? start + 1 : buf);
}

bool marker_conclude(void)
{
    char path[256], probe[96] = "", expected[256] = "", last[512];
    int ended = V_NOT_RUN;
    FILE *f = fopen(probe_path(path, sizeof(path), "logs/probe-pending.txt"), "r");

    if (!f)
        return false;
    if (!fgets(probe, sizeof(probe), f) || fscanf(f, "%d\n", &ended) != 1 ||
        !fgets(expected, sizeof(expected), f)) {
        fclose(f);
        marker_clear();
        return false;
    }
    fclose(f);
    probe[strcspn(probe, "\r\n")] = 0;
    expected[strcspn(expected, "\r\n")] = 0;
    last_log_line(last, sizeof(last));

    jbuf v;
    jb_init(&v);
    jb_obj(&v);
    jk_bool(&v, "process_survived", false);
    jk_str(&v, "last_log_line", last);
    char stage[128];
    snprintf(stage, sizeof(stage), "STAGE %s begin", probe);
    jk_bool(&v, "last_line_names_stage", strstr(last, stage) != NULL);
    jb_end(&v);
    result(probe, (verdict)ended, &v, 0, expected,
           "the process ended during the step; concluded at the next start");
    marker_clear();
    return true;
}
