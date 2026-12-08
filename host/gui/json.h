// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - a small JSON reader and writer for protocol lines
// (docs/protocol.md: one object per line, at most 16 KB).
//
// The reader builds a tree in one block of memory per line (json_free frees
// it). Only what the guest sends is read here; the guest never sends a
// secret, but the block is still wiped when freed.
#pragma once

#include <stddef.h>

typedef enum { JSON_NULL, JSON_BOOL, JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT } json_type;

typedef struct json_value {
    json_type type;
    double number;          // JSON_NUMBER; JSON_BOOL: 0 or 1
    const char *string;     // JSON_STRING (UTF-8, NUL-terminated)
    size_t length;          // JSON_STRING: bytes; ARRAY/OBJECT: members
    struct json_value *items;   // ARRAY/OBJECT members
    const char **keys;      // OBJECT: the members' names
} json_value;

typedef struct json_doc json_doc;

// Parses text (len bytes). Returns NULL for anything that is not one JSON
// value followed only by white space.
json_doc *json_parse(const char *text, size_t len);
const json_value *json_root(const json_doc *doc);
void json_free(json_doc *doc);

const json_value *json_get(const json_value *obj, const char *key);
// Convenience readers: the default when absent or of another type.
const char *json_str(const json_value *obj, const char *key, const char *def);
long json_int(const json_value *obj, const char *key, long def);
int json_bool(const json_value *obj, const char *key, int def);

// Writer: appends to a buffer, never past cap - 1, always NUL-terminated.
// Returns 0, or -1 once something did not fit (the buffer is then unusable).
typedef struct {
    char *buf;
    size_t cap, len;
    int overflow;
} json_writer;

void jw_init(json_writer *w, char *buf, size_t cap);
int jw_raw(json_writer *w, const char *text);
// A JSON string: quotes and escapes.
int jw_string(json_writer *w, const char *s);
int jw_long(json_writer *w, long v);
