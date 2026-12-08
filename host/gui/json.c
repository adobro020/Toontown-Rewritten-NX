// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - a small JSON reader and writer (see json.h).
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gq.h"
#include "json.h"

#define MAX_DEPTH 16

struct json_doc {
    json_value root;
    size_t size;      // bytes of this block
    char *heap, *end; // bump allocator inside the block
};

typedef struct {
    const char *p, *end;
    json_doc *doc;
    int depth;
} parser;

static void *bump(json_doc *d, size_t n)
{
    char *p;

    n = (n + 7) & ~(size_t)7;
    if ((size_t)(d->end - d->heap) < n)
        return NULL;
    p = d->heap;
    d->heap += n;
    return p;
}

static void skip_ws(parser *ps)
{
    while (ps->p < ps->end && (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\n' || *ps->p == '\r'))
        ps->p++;
}

static int hex4(const char *p, unsigned *out)
{
    unsigned v = 0;

    for (int i = 0; i < 4; i++) {
        char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9')
            v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f')
            v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            v |= (unsigned)(c - 'A' + 10);
        else
            return -1;
    }
    *out = v;
    return 0;
}

static size_t put_utf8(char *o, unsigned cp)
{
    if (cp < 0x80) {
        o[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        o[0] = (char)(0xC0 | (cp >> 6));
        o[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        o[0] = (char)(0xE0 | (cp >> 12));
        o[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        o[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    o[0] = (char)(0xF0 | (cp >> 18));
    o[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    o[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    o[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

// The string at ps->p (after the opening quote) into the block.
static const char *parse_string(parser *ps, size_t *outlen)
{
    const char *s = ps->p;
    size_t raw = 0;
    char *out, *o;

    while (s + raw < ps->end && s[raw] != '"') {
        if (s[raw] == '\\')
            raw++;
        raw++;
    }
    if (s + raw >= ps->end)
        return NULL;
    // Escapes never make a string longer than its source.
    out = bump(ps->doc, raw + 1);
    if (!out)
        return NULL;
    o = out;
    while (ps->p < ps->end && *ps->p != '"') {
        unsigned char c = (unsigned char)*ps->p++;
        if (c < 0x20)
            return NULL;
        if (c != '\\') {
            *o++ = (char)c;
            continue;
        }
        if (ps->p >= ps->end)
            return NULL;
        c = (unsigned char)*ps->p++;
        switch (c) {
        case '"': *o++ = '"'; break;
        case '\\': *o++ = '\\'; break;
        case '/': *o++ = '/'; break;
        case 'b': *o++ = '\b'; break;
        case 'f': *o++ = '\f'; break;
        case 'n': *o++ = '\n'; break;
        case 'r': *o++ = '\r'; break;
        case 't': *o++ = '\t'; break;
        case 'u': {
            unsigned cp, lo;
            if (ps->end - ps->p < 4 || hex4(ps->p, &cp))
                return NULL;
            ps->p += 4;
            if (cp >= 0xD800 && cp < 0xDC00) {
                if (ps->end - ps->p < 6 || ps->p[0] != '\\' || ps->p[1] != 'u' || hex4(ps->p + 2, &lo) ||
                    lo < 0xDC00 || lo > 0xDFFF)
                    return NULL;
                ps->p += 6;
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
            } else if (cp >= 0xDC00 && cp < 0xE000) {
                return NULL;
            }
            o += put_utf8(o, cp);
            break;
        }
        default:
            return NULL;
        }
    }
    if (ps->p >= ps->end)
        return NULL;
    ps->p++;   // closing quote
    *o = 0;
    *outlen = (size_t)(o - out);
    return out;
}

static int parse_value(parser *ps, json_value *v);

// Members are parsed into a temporary chain, then copied into one array.
typedef struct member {
    json_value v;
    const char *key;
    struct member *next;
} member;

static int parse_container(parser *ps, json_value *v, int object)
{
    member *first = NULL, *last = NULL;
    size_t n = 0;

    if (++ps->depth > MAX_DEPTH)
        return -1;
    skip_ws(ps);
    if (ps->p < ps->end && *ps->p == (object ? '}' : ']')) {
        ps->p++;
        goto done;
    }
    for (;;) {
        member *m = bump(ps->doc, sizeof(*m));
        if (!m)
            return -1;
        memset(m, 0, sizeof(*m));
        skip_ws(ps);
        if (object) {
            size_t klen;
            if (ps->p >= ps->end || *ps->p != '"')
                return -1;
            ps->p++;
            if (!(m->key = parse_string(ps, &klen)))
                return -1;
            skip_ws(ps);
            if (ps->p >= ps->end || *ps->p != ':')
                return -1;
            ps->p++;
        }
        if (parse_value(ps, &m->v))
            return -1;
        if (last)
            last->next = m;
        else
            first = m;
        last = m;
        n++;
        skip_ws(ps);
        if (ps->p >= ps->end)
            return -1;
        if (*ps->p == ',') {
            ps->p++;
            continue;
        }
        if (*ps->p == (object ? '}' : ']')) {
            ps->p++;
            break;
        }
        return -1;
    }
done:
    v->type = object ? JSON_OBJECT : JSON_ARRAY;
    v->length = n;
    if (n) {
        size_t i = 0;
        v->items = bump(ps->doc, n * sizeof(json_value));
        if (!v->items)
            return -1;
        if (object && !(v->keys = bump(ps->doc, n * sizeof(char *))))
            return -1;
        for (member *m = first; m; m = m->next, i++) {
            v->items[i] = m->v;
            if (object)
                v->keys[i] = m->key;
        }
    }
    ps->depth--;
    return 0;
}

static int parse_value(parser *ps, json_value *v)
{
    skip_ws(ps);
    if (ps->p >= ps->end)
        return -1;
    switch (*ps->p) {
    case '{':
        ps->p++;
        return parse_container(ps, v, 1);
    case '[':
        ps->p++;
        return parse_container(ps, v, 0);
    case '"':
        ps->p++;
        v->type = JSON_STRING;
        v->string = parse_string(ps, &v->length);
        return v->string ? 0 : -1;
    case 't':
        if (ps->end - ps->p >= 4 && !memcmp(ps->p, "true", 4)) {
            ps->p += 4;
            v->type = JSON_BOOL;
            v->number = 1;
            return 0;
        }
        return -1;
    case 'f':
        if (ps->end - ps->p >= 5 && !memcmp(ps->p, "false", 5)) {
            ps->p += 5;
            v->type = JSON_BOOL;
            v->number = 0;
            return 0;
        }
        return -1;
    case 'n':
        if (ps->end - ps->p >= 4 && !memcmp(ps->p, "null", 4)) {
            ps->p += 4;
            v->type = JSON_NULL;
            return 0;
        }
        return -1;
    default: {
        char tmp[64];
        size_t k = 0;
        char *endp;
        while (ps->p + k < ps->end && k < sizeof(tmp) - 1 &&
               strchr("+-0123456789.eE", ps->p[k]))
            k++;
        if (!k)
            return -1;
        memcpy(tmp, ps->p, k);
        tmp[k] = 0;
        v->number = strtod(tmp, &endp);
        if (*endp)
            return -1;
        ps->p += k;
        v->type = JSON_NUMBER;
        return 0;
    }
    }
}

json_doc *json_parse(const char *text, size_t len)
{
    // Every node and string fits in this: at worst a member (its chain
    // link, its slot in the array and its key) per two bytes of source,
    // and a string's copy is never longer than its source plus padding.
    size_t size = sizeof(json_doc) + len * ((sizeof(member) + sizeof(json_value) + sizeof(char *)) / 2 + 8) + 256;
    json_doc *d = malloc(size);
    parser ps;

    if (!d)
        return NULL;
    memset(d, 0, sizeof(*d));
    d->size = size;
    d->heap = (char *)(d + 1);
    d->end = (char *)d + size;
    ps.p = text;
    ps.end = text + len;
    ps.doc = d;
    ps.depth = 0;
    if (parse_value(&ps, &d->root)) {
        json_free(d);
        return NULL;
    }
    skip_ws(&ps);
    if (ps.p != ps.end) {
        json_free(d);
        return NULL;
    }
    return d;
}

const json_value *json_root(const json_doc *doc) { return doc ? &doc->root : NULL; }

void json_free(json_doc *doc)
{
    if (!doc)
        return;
    // Only what was used holds anything.
    gq_wipe(doc, (size_t)(doc->heap - (char *)doc));
    free(doc);
}

const json_value *json_get(const json_value *obj, const char *key)
{
    if (!obj || obj->type != JSON_OBJECT)
        return NULL;
    for (size_t i = 0; i < obj->length; i++)
        if (!strcmp(obj->keys[i], key))
            return &obj->items[i];
    return NULL;
}

const char *json_str(const json_value *obj, const char *key, const char *def)
{
    const json_value *v = json_get(obj, key);

    return v && v->type == JSON_STRING ? v->string : def;
}

long json_int(const json_value *obj, const char *key, long def)
{
    const json_value *v = json_get(obj, key);

    if (!v || v->type != JSON_NUMBER || v->number != v->number)
        return def;
    if (v->number > 9.0e18 || v->number < -9.0e18)
        return def;
    return (long)v->number;
}

int json_bool(const json_value *obj, const char *key, int def)
{
    const json_value *v = json_get(obj, key);

    if (!v)
        return def;
    if (v->type == JSON_BOOL || v->type == JSON_NUMBER)
        return v->number != 0;
    return def;
}

void jw_init(json_writer *w, char *buf, size_t cap)
{
    w->buf = buf;
    w->cap = cap;
    w->len = 0;
    w->overflow = cap == 0;
    if (cap)
        buf[0] = 0;
}

static int put(json_writer *w, const char *s, size_t n)
{
    if (w->overflow || w->len + n + 1 > w->cap) {
        w->overflow = 1;
        return -1;
    }
    memcpy(w->buf + w->len, s, n);
    w->len += n;
    w->buf[w->len] = 0;
    return 0;
}

int jw_raw(json_writer *w, const char *text) { return put(w, text, strlen(text)); }

int jw_string(json_writer *w, const char *s)
{
    if (put(w, "\"", 1))
        return -1;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        char esc[8];
        switch (c) {
        case '"': put(w, "\\\"", 2); break;
        case '\\': put(w, "\\\\", 2); break;
        case '\n': put(w, "\\n", 2); break;
        case '\r': put(w, "\\r", 2); break;
        case '\t': put(w, "\\t", 2); break;
        default:
            if (c < 0x20) {
                snprintf(esc, sizeof(esc), "\\u%04x", c);
                put(w, esc, 6);
                gq_wipe(esc, sizeof(esc));
            } else {
                put(w, (const char *)&c, 1);
            }
        }
    }
    return put(w, "\"", 1);
}

int jw_long(json_writer *w, long v)
{
    char tmp[32];

    snprintf(tmp, sizeof(tmp), "%ld", v);
    return put(w, tmp, strlen(tmp));
}
