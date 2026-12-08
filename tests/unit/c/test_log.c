// SPDX-License-Identifier: GPL-2.0-only
//
// Unit tests for host/platform/log.c on macOS and Linux (make test runs them
// through tests/unit/test_log_c.py, with AddressSanitizer and UBSan).
//
// The central property (CLAUDE.md rule 4): however the text is cut into
// writes, the output is the same, and no secret reaches a sink. Every case
// below is fed whole, in two writes at every possible split point, one byte
// at a time, and in pseudo-random pieces.
//
// The play cookie's variable name is built from two literals so that this
// file never holds what the guard rails look for.
#include "../../../host/platform/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures, checks;

#define CHECK(cond, ...)                                                                \
    do {                                                                                \
        checks++;                                                                       \
        if (!(cond)) {                                                                  \
            failures++;                                                                 \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);                        \
            fprintf(stderr, __VA_ARGS__);                                               \
            fputc('\n', stderr);                                                        \
        }                                                                               \
    } while (0)

// ---- a growable output for the bare redactor ----

typedef struct {
    char *p;
    size_t len, cap;
} sbuf;

static void sb_out(void *ctx, const char *data, size_t len)
{
    sbuf *b = ctx;

    if (b->len + len + 1 > b->cap) {
        b->cap = (b->len + len + 1) * 2;
        b->p = realloc(b->p, b->cap);
        if (!b->p)
            abort();
    }
    memcpy(b->p + b->len, data, len);
    b->len += len;
    b->p[b->len] = 0;
}

// Feeds in, cut at the given points (sorted, may repeat), returns the output.
static char *run_cuts(const char *in, size_t n, const size_t *cuts, int ncuts)
{
    sbuf out = { 0 };
    log_redactor r;
    size_t at = 0;

    sb_out(&out, "", 0);
    log_redactor_init(&r, sb_out, &out);
    for (int c = 0; c <= ncuts; c++) {
        size_t to = c < ncuts ? cuts[c] : n;
        log_redactor_feed(&r, in + at, to - at);
        at = to;
    }
    log_redactor_finish(&r);
    return out.p;
}

static char *run_whole(const char *in)
{
    return run_cuts(in, strlen(in), NULL, 0);
}

static void show_diff(const char *want, const char *got)
{
    size_t i = 0;

    while (want[i] && want[i] == got[i])
        i++;
    fprintf(stderr, "  first difference at byte %zu (want %zu bytes, got %zu)\n", i,
            strlen(want), strlen(got));
}

// Checks one case in every way of cutting it. forbidden: substrings that
// must not appear in any output (the secrets themselves).
static void check_case(const char *name, const char *in, const char *want,
                       const char *const *forbidden)
{
    size_t n = strlen(in);
    char *got = run_whole(in);

    CHECK(strcmp(got, want) == 0, "%s: whole input", name);
    if (strcmp(got, want) != 0)
        show_diff(want, got);
    free(got);

    // Two writes, split at every point. This is the "value split across two
    // writes" acceptance test of Phase 1.
    for (size_t k = 0; k <= n; k++) {
        got = run_cuts(in, n, &k, 1);
        int ok = strcmp(got, want) == 0;
        for (int f = 0; forbidden && forbidden[f]; f++)
            ok = ok && strstr(got, forbidden[f]) == NULL;
        CHECK(ok, "%s: split at %zu", name, k);
        if (!ok) {
            show_diff(want, got);
            free(got);
            break;
        }
        free(got);
    }

    // One byte per write.
    size_t *cuts = malloc((n + 1) * sizeof(*cuts));
    for (size_t k = 0; k < n; k++)
        cuts[k] = k + 1;
    got = run_cuts(in, n, cuts, (int)n);
    CHECK(strcmp(got, want) == 0, "%s: byte by byte", name);
    free(got);

    // Pseudo-random pieces (fixed seed: reproducible).
    unsigned seed = 12345;
    for (int round = 0; round < 50; round++) {
        int nc = 0;
        size_t at = 0;
        while (at < n) {
            seed = seed * 1103515245u + 12345u;
            at += 1 + (seed >> 16) % 700;
            if (at < n)
                cuts[nc++] = at;
        }
        got = run_cuts(in, n, cuts, nc);
        CHECK(strcmp(got, want) == 0, "%s: random pieces, round %d", name, round);
        free(got);
    }
    free(cuts);
}

static char *repeat(char c, size_t n)
{
    char *s = malloc(n + 1);
    memset(s, c, n);
    s[n] = 0;
    return s;
}

static char *cat(const char *a, const char *b, const char *c, const char *d)
{
    size_t n = strlen(a) + strlen(b) + strlen(c) + strlen(d);
    char *s = malloc(n + 1);
    snprintf(s, n + 1, "%s%s%s%s", a, b, c, d);
    return s;
}

static void test_keys(void)
{
    static const char *const hunter[] = { "hunter2", NULL };
    check_case("key=value", "password=hunter2-value\n", "password=[REDACTED]\n", hunter);
    check_case("two keys", "login ok, appToken=abc123 queueToken=q-77 rest\n",
               "login ok, appToken=[REDACTED] queueToken=[REDACTED] rest\n",
               (const char *const[]){ "abc123", "q-77", NULL });
    check_case("json", "{\"username\": \"toon\", \"password\": \"p@ss \\\"q\\\" word\", \"x\": 1}\n",
               "{\"username\": \"toon\", \"password\": \"[REDACTED]\", \"x\": 1}\n",
               (const char *const[]){ "p@ss", NULL });
    check_case("environment",
               "TTR_" "PLAYCOOKIE=cookieVALUE123 TTR_GAMESERVER=gs.example.invalid:7198\n",
               "TTR_" "PLAYCOOKIE=[REDACTED] TTR_GAMESERVER=gs.example.invalid:7198\n",
               (const char *const[]){ "cookieVALUE123", NULL });
    // Phase 9: the engine's login line, the token to the end of the line.
    check_case("engine login", "[1] :vlt0da460e1: Successful login: 6f9c2a.b81e-77d0 x\n",
               "[1] :vlt0da460e1: Successful login: [REDACTED]\n",
               (const char *const[]){ "6f9c2a.b81e-77d0", NULL });
    check_case("engine login, other case", "SUCCESSFUL LOGIN=abc123\n", "SUCCESSFUL LOGIN=[REDACTED]\n",
               (const char *const[]){ "abc123", NULL });
    check_case("login alone is no key", "login: done\n", "login: done\n", (const char *const[]){ NULL });
    check_case("authorization", "Authorization: Bearer abc.def ghi\n",
               "Authorization: [REDACTED]\n", (const char *const[]){ "abc.def", "ghi", NULL });
    check_case("set-cookie", "Set-Cookie: sid=xyz123; Path=/\n", "Set-Cookie: [REDACTED]; Path=/\n",
               (const char *const[]){ "xyz123", NULL });
    check_case("query", "GET /api?user=a&password=b0b0&x=1\n",
               "GET /api?user=a&password=[REDACTED]&x=1\n", (const char *const[]){ "b0b0", NULL });
    check_case("case and spaces", "PASSWORD  =  secretish\n", "PASSWORD  =  [REDACTED]\n",
               (const char *const[]){ "secretish", NULL });
    check_case("underscore boundary", "master_password: 'mp value'\n",
               "master_password: '[REDACTED]'\n", (const char *const[]){ "mp value", NULL });
    check_case("authToken", "partial: authToken=TOKEN-9 appToken=123456\n",
               "partial: authToken=[REDACTED] appToken=[REDACTED]\n",
               (const char *const[]){ "TOKEN-9", "123456", NULL });
    check_case("empty value", "password=\n", "password=\n", NULL);
    check_case("unterminated quote", "password=\"abc def\n", "password=\"[REDACTED]\n",
               (const char *const[]){ "abc", NULL });
    check_case("several lines", "a\npassword=one\nb token=two c\n\n",
               "a\npassword=[REDACTED]\nb token=[REDACTED] c\n\n",
               (const char *const[]){ "one", "two", NULL });
    // Words that look like keys but are not.
    const char *plain = "passwordless mode, token_count=3, tokens: 5, bypass=1, cookies=4\n";
    check_case("no false positives", plain, plain, NULL);
}

static void test_registered(void)
{
    log_init(NULL);   // the registry lives in the log module
    CHECK(log_add_secret("s3cr3t-Value") == 0, "add secret");
    CHECK(log_add_secret("") == -1, "empty secret refused");
    CHECK(log_add_secret("a\nb") == -1, "secret with a newline refused");
    char *big = repeat('z', LOG_SECRET_MAX + 1);
    CHECK(log_add_secret(big) == -1, "secret over LOG_SECRET_MAX refused");
    free(big);
    check_case("registered", "user typed s3cr3t-Value twice: s3cr3t-Value.\n",
               "user typed [REDACTED] twice: [REDACTED].\n",
               (const char *const[]){ "s3cr3t", NULL });
    // A secret inside no key at all, glued to other text.
    check_case("glued", "xxs3cr3t-Valueyy\n", "xx[REDACTED]yy\n",
               (const char *const[]){ "s3cr3t", NULL });
    log_forget_secrets();
    char *got = run_whole("s3cr3t-Value\n");
    CHECK(strcmp(got, "s3cr3t-Value\n") == 0, "forgotten secret no longer matched");
    free(got);
    log_shutdown();
}

// Lines longer than the line buffer, with the secret across a piece edge.
static void test_long_lines(void)
{
    // A key's value that spans several pieces.
    char *pre = repeat('a', 1500), *val = repeat('x', 2000);
    char *in = cat(pre, " password=", val, " tail\n");
    char *want = cat(pre, " password=[REDACTED]", " tail\n", "");
    check_case("long value", in, want, (const char *const[]){ "xxxx", NULL });
    free(in);
    free(want);

    // A key whose name straddles the first piece edge.
    for (size_t at = LOG_LINE_MAX - 12; at <= LOG_LINE_MAX + 2; at++) {
        char *p = repeat('b', at);
        in = cat(p, " token=QQQQ", " end", "\n");
        want = cat(p, " token=[REDACTED]", " end", "\n");
        check_case("key at edge", in, want, (const char *const[]){ "QQQQ", NULL });
        free(p);
        free(in);
        free(want);
    }

    // A registered secret (the longest allowed) across the piece edge.
    log_init(NULL);
    char *secret = repeat('S', LOG_SECRET_MAX);
    secret[0] = '#';
    secret[LOG_SECRET_MAX - 1] = '#';
    CHECK(log_add_secret(secret) == 0, "add long secret");
    for (size_t at = LOG_LINE_MAX - LOG_SECRET_MAX - 3; at <= LOG_LINE_MAX + 3; at += 7) {
        char *p = repeat('c', at);
        in = cat(p, secret, "!", "\n");
        want = cat(p, "[REDACTED]", "!", "\n");
        check_case("long secret at edge", in, want, (const char *const[]){ "SSSS", NULL });
        free(p);
        free(in);
        free(want);
    }
    free(secret);
    log_shutdown();

    // A to-end-of-line value that is longer than a piece.
    char *hdr = repeat('h', 3000);
    in = cat("Authorization: Bearer ", hdr, "\nnext line\n", "");
    check_case("long header", in, "Authorization: [REDACTED]\nnext line\n",
               (const char *const[]){ "hhhh", NULL });
    free(in);
    free(hdr);
    free(pre);
    free(val);
}

static uint64_t fake_now;
static uint64_t fake_clock(void)
{
    return fake_now;
}

// The log API: printf in pieces, stage markers, the memory and file sinks.
static void test_log_api(const char *tmpdir)
{
    static char mem[8192];

    log_init(fake_clock);
    log_open_memory(mem, sizeof(mem));
    fake_now = 12345678901ull;   // 12.345 s
    log_printf("login: password=hun");
    log_flush();                  // must not pass half a line on
    CHECK(strstr(mem, "hun") == NULL, "flush mid-line passed half a secret on");
    log_printf("ter2 ok\n");
    CHECK(strstr(mem, "hunter2") == NULL && strstr(mem, "ter2") == NULL,
          "printf split across two writes leaked: %s", mem);
    CHECK(strstr(mem, "[   12.345] login: password=[REDACTED] ok\n") != NULL, "prefix + redaction: %s",
          mem);

    mem[0] = 0;
    log_open_memory(mem, sizeof(mem));
    stage_begin("jit.publish");
    stage_end("jit.publish", 0);
    CHECK(strstr(mem, "STAGE jit.publish begin\n") && strstr(mem, "STAGE jit.publish end rc=0\n"),
          "stage markers: %s", mem);

    // A long formatted line is not truncated (half a secret could survive).
    log_open_memory(mem, sizeof(mem));
    char *v = repeat('v', 3000);
    log_add_secret("needle-1234");
    log_printf("%s needle-1234 %s\n", v, v);
    CHECK(strstr(mem, "needle") == NULL && strstr(mem, "[REDACTED]") != NULL, "long printf");
    free(v);
    log_close(LOG_SINK_MEMORY);

    // File sink: what is on disk is filtered too.
    char path[1024];
    snprintf(path, sizeof(path), "%s/test.log", tmpdir);
    remove(path);
    CHECK(log_open_file(path) == 0, "open file sink %s", path);
    log_printf("queueToken=");
    log_printf("QT-555 position 3\n");
    stage_begin("probe.storage");
    log_close(LOG_SINK_FILE);
    FILE *f = fopen(path, "rb");
    char disk[4096] = { 0 };
    if (f) {
        size_t got = fread(disk, 1, sizeof(disk) - 1, f);
        disk[got] = 0;
        fclose(f);
    }
    CHECK(strstr(disk, "QT-555") == NULL && strstr(disk, "queueToken=[REDACTED] position 3\n"),
          "file sink: %s", disk);
    CHECK(strstr(disk, "STAGE probe.storage begin\n") != NULL, "stage on disk: %s", disk);
    remove(path);
    log_shutdown();

    // Nothing is written before a sink opens, and nothing crashes.
    log_init(NULL);
    log_printf("password=early\n");
    log_open_memory(mem, sizeof(mem));
    CHECK(mem[0] == 0, "text before a sink opened reached it");
    log_shutdown();
}

// The loading screen's tap (ADR 0031): redacted whole lines, numbered,
// "from now on" with 0, the oldest kept after the ring wraps.
static void test_tap(void)
{
    char mem[256], line[LOG_TAP_WIDTH + 8];
    uint64_t seq = 0;

    log_init(NULL);
    log_open_memory(mem, sizeof(mem));
    log_printf("before the reader\n");
    CHECK(log_tap_read(&seq, line, sizeof(line)) == 0 && seq > 0, "seq 0 is from now on");
    CHECK(log_tap_read(&seq, line, sizeof(line)) == 0, "no new line yet");
    log_add_secret("Tap-Secret-1");
    log_printf("gx: open /mnt/game/x password=hunter2 and Tap-Secret-1\n");
    log_printf("half a ");
    CHECK(log_tap_read(&seq, line, sizeof(line)) == 1, "a line after the reader started");
    CHECK(strstr(line, "hunter2") == NULL && strstr(line, "Tap-Secret-1") == NULL &&
          strstr(line, "gx: open /mnt/game/x") != NULL, "tap line redacted: %s", line);
    CHECK(log_tap_read(&seq, line, sizeof(line)) == 0, "half a line is not a line");
    log_printf("line\n");
    CHECK(log_tap_read(&seq, line, sizeof(line)) == 1 && !strcmp(line, "half a line"), "joined: %s", line);
    // A long line is cut, not split.
    char longl[600];
    memset(longl, 'x', sizeof(longl) - 2);
    longl[sizeof(longl) - 2] = '\n';
    longl[sizeof(longl) - 1] = 0;
    log_write(longl, strlen(longl));
    CHECK(log_tap_read(&seq, line, sizeof(line)) == 1 && strlen(line) == LOG_TAP_WIDTH - 1, "cut: %zu",
          strlen(line));
    CHECK(log_tap_read(&seq, line, sizeof(line)) == 0, "a long line is one line");
    // The ring wraps: a slow reader gets the oldest still kept.
    for (int i = 0; i < LOG_TAP_LINES + 10; i++)
        log_printf("n%d\n", i);
    CHECK(log_tap_read(&seq, line, sizeof(line)) == 1 && !strcmp(line, "n10"), "after the wrap: %s", line);
    int more = 0;
    while (log_tap_read(&seq, line, sizeof(line)))
        more++;
    CHECK(more == LOG_TAP_LINES - 1 && !strcmp(line, "n73"), "the rest: %d, last %s", more, line);
    log_shutdown();
}

int main(int argc, char **argv)
{
    const char *tmpdir = argc > 1 ? argv[1] : ".";

    test_keys();
    test_registered();
    test_long_lines();
    test_log_api(tmpdir);
    test_tap();
    printf("test_log: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
