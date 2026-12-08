// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the host log and its redaction filter. See log.h.
#include "log.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#ifdef __SWITCH__
#include <switch.h>
typedef Mutex log_mutex;
#define LOG_LOCK(m) mutexLock(m)
#define LOG_UNLOCK(m) mutexUnlock(m)
#define LOG_MUTEX_INIT(m) mutexInit(m)
#else
#include <pthread.h>
typedef pthread_mutex_t log_mutex;
#define LOG_LOCK(m) pthread_mutex_lock(m)
#define LOG_UNLOCK(m) pthread_mutex_unlock(m)
#define LOG_MUTEX_INIT(m) pthread_mutex_init(m, NULL)
#endif

// ---- the filter ------------------------------------------------------------

// Key names whose value is a secret, compared without case, at a word
// boundary ('_', '-', '.' and quotes count as boundaries, so
// "master_password" and "TTR_" "PLAYCOOKIE" match). to_eol: the value is the
// rest of the line (an HTTP Authorization header has a space in it).
// "successful login": the engine's own line on logging in carries a token
// the game server issued ("Successful login: <token>", on its stdout and in
// its log file: docs/recon/engine-91bff107.md §5, Phase 9). Its stdout
// reaches this log when the player keeps the game's log.
static const struct {
    const char *name;
    bool to_eol;
} keys[] = {
    { "password", false },   { "passwd", false },     { "passphrase", false },
    { "secret", false },     { "token", false },      { "apptoken", false },
    { "authtoken", false },  { "queuetoken", false }, { "cookie", false },
    { "playcookie", false }, { "authorization", true },
    { "successful login", true },
};
#define KEY_MAX 20          // longer than every name above
#define SEP_SPACE_MAX 4     // spaces allowed on each side of '=' or ':'

// Bytes of a piece held back so that a secret or a key that starts in it is
// seen whole with the next piece. Must cover the longest registered secret
// and the longest key with its quotes, spaces and separator.
#define CARRY LOG_SECRET_MAX
_Static_assert(CARRY >= KEY_MAX + 2 * SEP_SPACE_MAX + 3, "carry too small for a key");
_Static_assert(LOG_LINE_MAX > CARRY, "a piece must make progress");

static char secrets[LOG_SECRETS][LOG_SECRET_MAX + 1];
static size_t secret_len[LOG_SECRETS];
static int secret_count;

static bool is_word(char c)
{
    return isalnum((unsigned char)c) != 0;
}

static void wipe(void *p, size_t n)
{
    volatile unsigned char *v = p;

    while (n--)
        *v++ = 0;
}

// Length of the longest registered secret that starts at b[i], or 0.
static size_t match_secret(const char *b, size_t i, size_t len)
{
    size_t best = 0;

    for (int s = 0; s < secret_count; s++) {
        size_t n = secret_len[s];

        if (n > best && n <= len - i && memcmp(b + i, secrets[s], n) == 0)
            best = n;
    }
    return best;
}

// Whether a key starts at b[i]. On a match, *value is where its value
// starts, *quote its closing quote (0 unquoted, '\n' to the end of the line).
static bool match_key(const char *b, size_t i, size_t len, char before, size_t *value,
                      char *quote)
{
    if (is_word(before))
        return false;
    for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
        size_t n = strlen(keys[k].name), j = i, sp;

        if (n > len - i)
            continue;
        size_t c = 0;
        while (c < n && tolower((unsigned char)b[i + c]) == keys[k].name[c])
            c++;
        if (c < n)
            continue;
        j = i + n;
        // "key": a quote that closes the key's own opening quote.
        if (j < len && (b[j] == '"' || b[j] == '\'') && before == b[j])
            j++;
        for (sp = 0; j < len && sp < SEP_SPACE_MAX && (b[j] == ' ' || b[j] == '\t'); sp++)
            j++;
        if (j >= len || (b[j] != '=' && b[j] != ':'))
            continue;
        j++;
        for (sp = 0; j < len && sp < SEP_SPACE_MAX && (b[j] == ' ' || b[j] == '\t'); sp++)
            j++;
        *quote = 0;
        if (keys[k].to_eol) {
            *quote = '\n';
        } else if (j < len && (b[j] == '"' || b[j] == '\'')) {
            *quote = b[j];
            j++;
        }
        *value = j;
        return true;
    }
    return false;
}

static bool ends_unquoted(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == ',' || c == ';' || c == '&' || c == '"' ||
           c == '\'' || c == '}' || c == ')' || c == ']' || c == '<' || c == '>';
}

// Index of the byte that ends a value starting at b[j] (the closing quote or
// the terminator, which are not part of the value), or len if the value runs
// past the end of the buffer. Keeps the backslash state in r.
static size_t value_end(log_redactor *r, const char *b, size_t j, size_t len, char quote)
{
    for (; j < len; j++) {
        char c = b[j];

        if (quote == '\n')
            continue;
        if (quote) {
            if (r->escaped) {
                r->escaped = false;
                continue;
            }
            if (c == '\\') {
                r->escaped = true;
                continue;
            }
            if (c == quote)
                return j;
        } else if (ends_unquoted(c)) {
            return j;
        }
    }
    return len;
}

static void emit(log_redactor *r, const char *p, size_t n)
{
    if (n)
        r->out(r->ctx, p, n);
}

static void emit_redacted(log_redactor *r)
{
    emit(r, LOG_REDACTED, sizeof(LOG_REDACTED) - 1);
}

// Filters r->buf. final: the line ends after it. Otherwise the tail is kept
// back (CARRY) and the next piece is appended to it.
static void process(log_redactor *r, bool final)
{
    char *b = r->buf;
    size_t len = r->len, i = 0;

    if (r->in_value) {
        size_t j = value_end(r, b, 0, len, r->quote);

        if (j == len) {
            // The whole piece is still the secret: nothing of it goes out.
            r->len = 0;
            if (final) {
                r->in_value = false;
                r->escaped = false;
                r->prev = 0;
            }
            return;
        }
        r->in_value = false;
        r->escaped = false;
        i = j;
    }

    size_t limit = final ? len : len - CARRY;
    size_t run = i;   // start of the bytes that go out as they are

    while (i < limit) {
        char before = i ? b[i - 1] : r->prev;
        size_t n = match_secret(b, i, len), value;
        char quote;

        if (n) {
            emit(r, b + run, i - run);
            emit_redacted(r);
            i += n;
            run = i;
            continue;
        }
        if (match_key(b, i, len, before, &value, &quote)) {
            emit(r, b + run, value - run);
            r->escaped = false;
            size_t j = value_end(r, b, value, len, quote);
            if (j == len && !final) {
                // The value goes on in the next piece: drop it until it ends.
                emit_redacted(r);
                r->in_value = true;
                r->quote = quote;
                r->prev = 0;
                r->len = 0;
                return;
            }
            r->escaped = false;
            if (j > value)
                emit_redacted(r);
            i = j;
            run = i;
            continue;
        }
        i++;
    }
    emit(r, b + run, i - run);
    if (final) {
        r->len = 0;
        r->prev = 0;
        return;
    }
    if (i)
        r->prev = b[i - 1];
    memmove(b, b + i, len - i);
    r->len = len - i;
}

void log_redactor_init(log_redactor *r, log_out_fn out, void *ctx)
{
    memset(r, 0, sizeof(*r));
    r->out = out;
    r->ctx = ctx;
}

void log_redactor_feed(log_redactor *r, const char *data, size_t len)
{
    for (size_t k = 0; k < len; k++) {
        if (data[k] == '\n') {
            process(r, true);
            r->in_value = false;
            r->escaped = false;
            emit(r, "\n", 1);
            continue;
        }
        r->buf[r->len++] = data[k];
        if (r->len == LOG_LINE_MAX)
            process(r, false);
    }
}

void log_redactor_finish(log_redactor *r)
{
    process(r, true);
    r->in_value = false;
    r->escaped = false;
}

// ---- the log and its sinks -------------------------------------------------

static log_mutex lock;
static bool started;
static log_clock_fn clock_fn;
static log_redactor filter;
static bool at_line_start = true;

static FILE *file_sink;
static int tcp_sink = -1;
static char *mem_buf;
static size_t mem_cap, mem_len;

// The tap's ring (log.h): whole lines only, filled from the filter's output.
static char tap[LOG_TAP_LINES][LOG_TAP_WIDTH];
static char tap_cur[LOG_TAP_WIDTH];
static size_t tap_len;
static uint64_t tap_next = 1;   // the number the next whole line gets

static void tap_out(const char *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        if (data[i] == '\n') {
            memcpy(tap[tap_next % LOG_TAP_LINES], tap_cur, tap_len);
            tap[tap_next % LOG_TAP_LINES][tap_len] = 0;
            tap_next++;
            tap_len = 0;
        } else if (tap_len < LOG_TAP_WIDTH - 1) {
            tap_cur[tap_len++] = data[i];
        }
    }
}

int log_tap_read(uint64_t *seq, char *out, size_t cap)
{
    int got = 0;

    if (!started || !cap)
        return 0;
    LOG_LOCK(&lock);
    if (*seq == 0) {
        *seq = tap_next;
    } else {
        if (tap_next > LOG_TAP_LINES && *seq < tap_next - LOG_TAP_LINES)
            *seq = tap_next - LOG_TAP_LINES;
        if (*seq < tap_next) {
            snprintf(out, cap, "%s", tap[*seq % LOG_TAP_LINES]);
            (*seq)++;
            got = 1;
        }
    }
    LOG_UNLOCK(&lock);
    return got;
}

static void sink_out(void *ctx, const char *data, size_t len)
{
    (void)ctx;
    tap_out(data, len);
    if (file_sink) {
        fwrite(data, 1, len, file_sink);
        // Flushed after every line: a fault keeps nothing in our buffers (C1).
        if (memchr(data, '\n', len))
            fflush(file_sink);
    }
    if (tcp_sink >= 0) {
        int flags = 0;
#ifdef MSG_NOSIGNAL
        flags = MSG_NOSIGNAL;
#endif
        size_t done = 0;
        while (done < len) {
            ssize_t n = send(tcp_sink, data + done, len - done, flags);
            if (n <= 0) {
                close(tcp_sink);
                tcp_sink = -1;
                break;
            }
            done += (size_t)n;
        }
    }
    if (mem_buf && mem_cap) {
        size_t room = mem_cap - 1 - mem_len;
        size_t n = len < room ? len : room;

        memcpy(mem_buf + mem_len, data, n);
        mem_len += n;
        mem_buf[mem_len] = 0;
    }
}

void log_init(log_clock_fn clock)
{
    if (!started) {
        LOG_MUTEX_INIT(&lock);
        started = true;
    }
    LOG_LOCK(&lock);
    clock_fn = clock;
    log_redactor_init(&filter, sink_out, NULL);
    at_line_start = true;
    LOG_UNLOCK(&lock);
}

static void sync_file(void)
{
    if (file_sink) {
        fflush(file_sink);
        fsync(fileno(file_sink));
    }
}

void log_close(log_sink_kind kinds)
{
    LOG_LOCK(&lock);
    if ((kinds & LOG_SINK_FILE) && file_sink) {
        sync_file();
        fclose(file_sink);
        file_sink = NULL;
    }
    if ((kinds & LOG_SINK_TCP) && tcp_sink >= 0) {
        close(tcp_sink);
        tcp_sink = -1;
    }
    if (kinds & LOG_SINK_MEMORY) {
        mem_buf = NULL;
        mem_cap = mem_len = 0;
    }
    LOG_UNLOCK(&lock);
}

void log_forget_secrets(void)
{
    LOG_LOCK(&lock);
    wipe(secrets, sizeof(secrets));
    wipe(secret_len, sizeof(secret_len));
    secret_count = 0;
    LOG_UNLOCK(&lock);
}

void log_shutdown(void)
{
    if (!started)
        return;
    LOG_LOCK(&lock);
    log_redactor_finish(&filter);
    LOG_UNLOCK(&lock);
    log_close(LOG_SINK_FILE | LOG_SINK_TCP | LOG_SINK_MEMORY);
    log_forget_secrets();
    // The filter's buffer may hold the start of a secret's line.
    LOG_LOCK(&lock);
    wipe(&filter, sizeof(filter));
    wipe(tap, sizeof(tap));
    wipe(tap_cur, sizeof(tap_cur));
    tap_len = 0;
    log_redactor_init(&filter, sink_out, NULL);
    LOG_UNLOCK(&lock);
}

int log_open_file(const char *path)
{
    FILE *f = fopen(path, "ab");

    if (!f)
        return -1;
    LOG_LOCK(&lock);
    if (file_sink)
        fclose(file_sink);
    file_sink = f;
    LOG_UNLOCK(&lock);
    return 0;
}

int log_open_tcp(const char *ipv4, uint16_t port)
{
    struct sockaddr_in sa;
    int fd;

    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    if (inet_pton(AF_INET, ipv4, &sa.sin_addr) != 1)
        return -1;
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        close(fd);
        return -1;
    }
    LOG_LOCK(&lock);
    if (tcp_sink >= 0)
        close(tcp_sink);
    tcp_sink = fd;
    LOG_UNLOCK(&lock);
    return 0;
}

void log_open_memory(char *buf, size_t cap)
{
    LOG_LOCK(&lock);
    mem_buf = buf;
    mem_cap = cap;
    mem_len = 0;
    if (buf && cap)
        buf[0] = 0;
    LOG_UNLOCK(&lock);
}

int log_add_secret(const char *value)
{
    size_t n = value ? strlen(value) : 0;
    int rc = -1;

    if (!n || n > LOG_SECRET_MAX || strpbrk(value, "\r\n"))
        return -1;
    LOG_LOCK(&lock);
    for (int s = 0; s < secret_count; s++) {
        if (secret_len[s] == n && memcmp(secrets[s], value, n) == 0) {
            rc = 0;
            goto out;
        }
    }
    if (secret_count < LOG_SECRETS) {
        memcpy(secrets[secret_count], value, n);
        secrets[secret_count][n] = 0;
        secret_len[secret_count] = n;
        secret_count++;
        rc = 0;
    }
out:
    LOG_UNLOCK(&lock);
    return rc;
}

// Feeds text, putting the time in front of each line that starts here.
static void write_locked(const char *data, size_t len)
{
    while (len) {
        if (at_line_start && clock_fn) {
            uint64_t ms = clock_fn() / 1000000u;
            char stamp[32];
            int n = snprintf(stamp, sizeof(stamp), "[%5llu.%03llu] ",
                             (unsigned long long)(ms / 1000), (unsigned long long)(ms % 1000));
            if (n > 0)
                log_redactor_feed(&filter, stamp, (size_t)n);
        }
        const char *nl = memchr(data, '\n', len);
        size_t n = nl ? (size_t)(nl - data) + 1 : len;

        log_redactor_feed(&filter, data, n);
        at_line_start = nl != NULL;
        data += n;
        len -= n;
    }
}

void log_write(const char *data, size_t len)
{
    if (!started)
        return;
    LOG_LOCK(&lock);
    write_locked(data, len);
    LOG_UNLOCK(&lock);
}

void log_vprintf(const char *fmt, va_list ap)
{
    char small[512];
    va_list again;
    int n;

    va_copy(again, ap);
    n = vsnprintf(small, sizeof(small), fmt, ap);
    if (n < 0) {
        va_end(again);
        return;
    }
    if ((size_t)n < sizeof(small)) {
        log_write(small, (size_t)n);
    } else {
        // Never truncate: a cut line could leave half a secret that the
        // filter no longer recognises.
        char *big = malloc((size_t)n + 1);
        if (big) {
            vsnprintf(big, (size_t)n + 1, fmt, again);
            log_write(big, (size_t)n);
            wipe(big, (size_t)n);
            free(big);
        } else {
            static const char lost[] = "log: line dropped (out of memory)\n";
            log_write(lost, sizeof(lost) - 1);
        }
    }
    wipe(small, sizeof(small));
    va_end(again);
}

void log_printf(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    log_vprintf(fmt, ap);
    va_end(ap);
}

void log_flush(void)
{
    if (!started)
        return;
    // The filter keeps an unfinished line: passing it on now could split a
    // secret into two halves that neither match. Only whole lines go out.
    LOG_LOCK(&lock);
    sync_file();
    LOG_UNLOCK(&lock);
}

void stage_begin(const char *name)
{
    log_printf("STAGE %s begin\n", name);
    log_flush();
}

void stage_end(const char *name, long rc)
{
    log_printf("STAGE %s end rc=%ld\n", name, rc);
    log_flush();
}
