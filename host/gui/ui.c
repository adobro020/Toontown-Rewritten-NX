// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - the login UI: protocol, input and lifecycle (ui.h).
// Screens are chosen by the protocol's structured fields (type, kind,
// purpose, outcome), never by the wording of a status line (docs/ui.md).
//
// Rule 4: the answer to a secret prompt exists here only between the system
// keyboard's return and send(): it is never drawn, never logged (the log
// says "answer id=N (secret)"), joins the log's redaction filter first, and
// every buffer that held it is wiped before ui_input() returns.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gq.h"
#include "json.h"
#include "log.h"
#include "ui_internal.h"

#define SILENCE_NS 300000000ULL     // spinner after 300 ms without a message
#define SPIN_STEP_NS 125000000ULL
#define FREE_EVERY_NS 2000000000ULL

static uint64_t now(ui *u) { return u->host.now_ns(u->host.ctx); }

static void set_screen(ui *u, ui_screen s)
{
    if (u->screen != s) {
        u->screen = s;
        tk_ui_reset(&u->tk);
        u->scroll[s] = 0;
        log_printf("ui: screen %s\n", ui_screen_name(u));
    }
    u->dirty = 1;
}

// ---- ui.json (sdmc:/switch/ttr-nx2/data/ui.json; rule 6) ----------------------
static void settings_path(ui *u, char *out, size_t cap, const char *suffix)
{
    snprintf(out, cap, "%s/ui.json%s", u->data_dir, suffix);
}

static void settings_load(ui *u)
{
    char path[600], buf[1024];
    FILE *f;
    size_t n;
    json_doc *d;

    /* The game log is on unless the player turned it off: the owner's
       decision of 2026-12-02 (ADR 0019); its lines are redacted. The
       runtime reads the same default (session_parse_game_log). */
    u->game_log = 1;
    settings_path(u, path, sizeof(path), "");
    f = fopen(path, "rb");
    if (!f)
        return;
    n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    d = json_parse(buf, n);
    if (!d) {
        log_printf("ui: %s unreadable; defaults used\n", path);
        return;
    }
    u->notice_ok = json_int(json_root(d), "notice", 0) >= UI_NOTICE_VERSION;
    u->game_log = json_bool(json_root(d), "game_log", 1);
    json_free(d);
}

static void settings_save(ui *u)
{
    char path[600], tmp[600];
    FILE *f;

    settings_path(u, path, sizeof(path), "");
    settings_path(u, tmp, sizeof(tmp), ".new");
    f = fopen(tmp, "wb");
    if (!f) {
        log_printf("ui: cannot write %s\n", tmp);
        return;
    }
    fprintf(f, "{\"notice\":%d,\"game_log\":%s}\n", u->notice_ok ? UI_NOTICE_VERSION : 0,
            u->game_log ? "true" : "false");
    fclose(f);
    remove(path);
    if (rename(tmp, path))
        log_printf("ui: cannot replace %s\n", path);
}

// ---- sending --------------------------------------------------------------------
static void send_line(ui *u, char *line, int secret)
{
    u->host.send(u->host.ctx, line, strlen(line), secret);
    if (secret)
        gq_wipe(line, strlen(line));
}

static void send_command(ui *u, const char *name, const char *extra)
{
    char line[512];

    if (!u->ready || u->command[0]) {
        log_printf("ui: command %s refused (%s)\n", name, u->ready ? "one is running" : "not ready");
        return;
    }
    snprintf(line, sizeof(line), "{\"type\":\"command\",\"command\":\"%s\"%s%s}", name, extra ? "," : "",
             extra ? extra : "");
    log_printf("ui: -> command %s\n", name);
    if (strcmp(name, "quit")) {
        snprintf(u->command, sizeof(u->command), "%s", name);
        u->origin = u->screen == SCR_SETTINGS ? SCR_SETTINGS : SCR_HOME;
        u->origin_focus = u->tk.focus;
        u->cmd_first_status = u->nstatus;
        u->activity = SCR_BUSY;
        u->note[0] = 0;
        u->ready = 0;
        u->last_msg_ns = now(u);
        set_screen(u, SCR_BUSY);
    }
    send_line(u, line, 0);
}

static void clear_prompt(ui *u)
{
    u->prompt_id = -1;
    u->kind[0] = u->purpose[0] = u->label[0] = u->context[0] = u->perror[0] = 0;
    u->noptions = 0;
}

static void back_to_activity(ui *u)
{
    clear_prompt(u);
    u->last_msg_ns = now(u);
    // A question while the launcher starts (no command yet: the one-time
    // master password of ADR 0026) goes back to the starting screen, which
    // "ready" turns into home; the busy screen would wait for a result that
    // never comes.
    set_screen(u, !u->command[0] && !u->ready ? SCR_STARTING : u->activity);
}

static void answer_value(ui *u, const char *json_value, int secret)
{
    char line[1400];
    json_writer w;

    jw_init(&w, line, sizeof(line));
    jw_raw(&w, "{\"type\":\"answer\",\"id\":");
    jw_long(&w, u->prompt_id);
    jw_raw(&w, ",\"value\":");
    jw_raw(&w, json_value);
    jw_raw(&w, "}");
    if (w.overflow) {
        gq_wipe(line, sizeof(line));
        log_printf("ui: answer id=%ld too long; not sent\n", u->prompt_id);
        return;
    }
    send_line(u, line, secret);
    gq_wipe(line, sizeof(line));
    back_to_activity(u);
}

static void answer_cancel(ui *u)
{
    char line[128];

    snprintf(line, sizeof(line), "{\"type\":\"answer\",\"id\":%ld,\"cancel\":true}", u->prompt_id);
    log_printf("ui: -> answer id=%ld cancel\n", u->prompt_id);
    send_line(u, line, 0);
    back_to_activity(u);
}

static void answer_number(ui *u, long v)
{
    char val[32];

    snprintf(val, sizeof(val), "%ld", v);
    log_printf("ui: -> answer id=%ld (choice %ld)\n", u->prompt_id, v);
    answer_value(u, val, 0);
}

static void answer_bool(ui *u, int v)
{
    log_printf("ui: -> answer id=%ld (%s)\n", u->prompt_id, v ? "yes" : "no");
    answer_value(u, v ? "true" : "false", 0);
}

// The system keyboard for a text or secret prompt.
static void type_answer(ui *u)
{
    char text[1024], quoted[1100], header[160];
    ui_kbd_request req;
    json_writer w;
    int secret = !strcmp(u->kind, "secret"), rc;
    long id = u->prompt_id;

    memset(&req, 0, sizeof(req));
    req.mode = secret ? UI_KBD_PASSWORD : !strcmp(u->purpose, "username") ? UI_KBD_USERNAME : UI_KBD_TEXT;
    req.purpose = u->purpose;
    snprintf(header, sizeof(header), "%s", ui_screen_title(u));
    req.header = header;
    req.guide = u->label;
    req.max_length = u->max_length > 0 && u->max_length < (long)sizeof(text) - 1 ? (int)u->max_length : 256;
    log_printf("ui: keyboard for prompt id=%ld (%s mode)\n", id,
               req.mode == UI_KBD_PASSWORD ? "password" : req.mode == UI_KBD_USERNAME ? "username" : "text");
    text[0] = 0;
    rc = u->host.keyboard(u->host.ctx, &req, text, sizeof(text));
    u->dirty = 1;
    tk_ui_reset(&u->tk);
    if (rc != 1) {
        gq_wipe(text, sizeof(text));
        // Cancelled: back to this prompt's screen, nothing sent.
        log_printf("ui: keyboard %s; prompt id=%ld still open\n", rc == 0 ? "cancelled" : "unavailable", id);
        return;
    }
    for (char *p = text; *p; p++)
        if (*p == '\n' || *p == '\r')
            *p = ' ';
    if (secret)
        log_add_secret(text);   // before anything else could print it
    else if (!strcmp(u->purpose, "username"))
        snprintf(u->typed_user, sizeof(u->typed_user), "%s", text);
    jw_init(&w, quoted, sizeof(quoted));
    jw_string(&w, text);
    if (secret)
        log_printf("ui: -> answer id=%ld (secret)\n", id);
    else
        log_printf("ui: -> answer id=%ld (text, %zu bytes)\n", id, strlen(text));
    gq_wipe(text, sizeof(text));
    if (!w.overflow)
        answer_value(u, quoted, secret);
    gq_wipe(quoted, sizeof(quoted));
}

// ---- receiving ------------------------------------------------------------------
static void add_status(ui *u, const char *text, const char *severity)
{
    // Upstream's lines may hold several lines of their own: one entry each.
    const char *p = text;

    do {
        const char *nl = strchr(p, '\n');
        int len = nl ? (int)(nl - p) : (int)strlen(p);
        if (len > 0) {
            if (u->nstatus == UI_STATUS) {
                memmove(&u->status[0], &u->status[1], sizeof(u->status[0]) * (UI_STATUS - 1));
                u->nstatus--;
                if (u->cmd_first_status > 0)
                    u->cmd_first_status--;
            }
            ui_status *s = &u->status[u->nstatus++];
            snprintf(s->text, sizeof(s->text), "%.*s", len, p);
            snprintf(s->severity, sizeof(s->severity), "%s", severity);
            u->status_total++;
        }
        p = nl ? nl + 1 : NULL;
    } while (p);
}

static void reset_activity(ui *u)
{
    u->command[0] = 0;
    u->queue_pos = u->queue_eta = -1;
    u->stage[0] = u->file[0] = 0;
    u->done = u->total = 0;
    u->plan_files = 0;
    u->nfiles = 0;
    u->nsamples = 0;
    u->speed = 0;
    u->activity = SCR_BUSY;
    clear_prompt(u);
}

static void on_prompt(ui *u, const json_value *m)
{
    const json_value *opts = json_get(m, "options");

    clear_prompt(u);
    u->prompt_id = json_int(m, "id", -1);
    snprintf(u->kind, sizeof(u->kind), "%s", json_str(m, "kind", "text"));
    snprintf(u->purpose, sizeof(u->purpose), "%s", json_str(m, "purpose", "unknown"));
    snprintf(u->label, sizeof(u->label), "%s", json_str(m, "label", ""));
    // The launcher's lines since the last prompt: a list (the adapter), or
    // one text.
    const json_value *ctx = json_get(m, "context");
    u->context[0] = 0;
    if (ctx && ctx->type == JSON_STRING) {
        snprintf(u->context, sizeof(u->context), "%s", ctx->string);
    } else if (ctx && ctx->type == JSON_ARRAY) {
        size_t len = 0;
        for (size_t i = 0; i < ctx->length; i++)
            if (ctx->items[i].type == JSON_STRING && len < sizeof(u->context))
                len += (size_t)snprintf(u->context + len, sizeof(u->context) - len, "%s%s", len ? "\n" : "",
                                        ctx->items[i].string);
    }
    snprintf(u->perror, sizeof(u->perror), "%s", json_str(m, "error", ""));
    u->min = json_int(m, "min", 0);
    u->max = json_int(m, "max", 0);
    u->max_length = json_int(m, "max_length", 256);
    if (opts && opts->type == JSON_ARRAY)
        for (size_t i = 0; i < opts->length && u->noptions < UI_OPTIONS; i++) {
            const json_value *o = &opts->items[i];
            u->options[u->noptions].value = json_int(o, "value", 0);
            snprintf(u->options[u->noptions].label, sizeof(u->options[0].label), "%s", json_str(o, "label", ""));
            u->noptions++;
        }
    // Upstream's own "0 to cancel" is the Cancel button, not a row.
    if (!strcmp(u->kind, "choice") && !u->noptions && u->min == 0 && u->max >= 1)
        u->min = 1;
    log_printf("ui: <- prompt id=%ld kind=%s purpose=%s%s\n", u->prompt_id, u->kind, u->purpose,
               u->perror[0] ? " (asked again)" : "");
    if (!strcmp(u->kind, "choice"))
        set_screen(u, SCR_CHOICE);
    else if (!strcmp(u->kind, "confirm"))
        set_screen(u, SCR_CONFIRM);
    else
        set_screen(u, SCR_PROMPT);
    tk_ui_reset(&u->tk);
}

// Copies at most cap - 1 bytes (a file name longer than the table's slot is
// shown cut).
static void copy_cut(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);

    if (n >= cap)
        n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
}

static int file_slot(ui *u, int unpack, const char *name)
{
    for (int i = 0; i < u->nfiles; i++)
        if (u->files[i].unpack == unpack && !strcmp(u->files[i].name, name))
            return i;
    if (u->nfiles == UI_FILES)
        return UI_FILES - 1;
    copy_cut(u->files[u->nfiles].name, sizeof(u->files[0].name), name);
    u->files[u->nfiles].unpack = unpack;
    u->files[u->nfiles].done = u->files[u->nfiles].total = 0;
    u->files[u->nfiles].finished = 0;
    return u->nfiles++;
}

// Upstream's patcher runs up to four workers, each downloading a file and
// then decompressing it, so the two stages' events interleave (Phase 6
// console run): one table for the whole update, per stage and file. Only
// downloads have a known end: upstream's decompress bar counts the bytes it
// writes against the compressed size.
static void on_progress(ui *u, const json_value *m)
{
    int unpack = !strcmp(json_str(m, "stage", "download"), "decompress");
    uint64_t t = now(u);
    int i;

    snprintf(u->stage, sizeof(u->stage), "%s", unpack ? "decompress" : "download");
    snprintf(u->file, sizeof(u->file), "%s", json_str(m, "file", ""));
    u->done = json_int(m, "done", 0);
    u->total = json_int(m, "total", 0);
    i = file_slot(u, unpack, u->file);
    u->files[i].done = u->done;
    u->files[i].total = u->total;
    u->files[i].finished = !unpack && u->total > 0 && u->done >= u->total;
    if (!unpack) {
        // Speed: the downloads' bytes over the last seconds; a long gap
        // (HOME, sleep) starts the measurement again.
        long long bytes = 0;
        for (int k = 0; k < u->nfiles; k++)
            if (!u->files[k].unpack)
                bytes += u->files[k].done;
        if (u->nsamples && t - u->sample_ns[u->nsamples - 1] > 2000000000ULL) {
            u->nsamples = 0;
            u->speed = 0;
        }
        if (u->nsamples == 16) {
            memmove(u->bytes_samples, u->bytes_samples + 1, sizeof(u->bytes_samples[0]) * 15);
            memmove(u->sample_ns, u->sample_ns + 1, sizeof(u->sample_ns[0]) * 15);
            u->nsamples--;
        }
        u->bytes_samples[u->nsamples] = bytes;
        u->sample_ns[u->nsamples++] = t;
        while (u->nsamples > 2 && t - u->sample_ns[0] > 4000000000ULL) {
            memmove(u->bytes_samples, u->bytes_samples + 1,
                    sizeof(u->bytes_samples[0]) * (size_t)(u->nsamples - 1));
            memmove(u->sample_ns, u->sample_ns + 1, sizeof(u->sample_ns[0]) * (size_t)(u->nsamples - 1));
            u->nsamples--;
        }
        if (u->nsamples >= 2 && t - u->sample_ns[0] >= 500000000ULL)
            u->speed = (double)(bytes - u->bytes_samples[0]) * 1e9 / (double)(t - u->sample_ns[0]);
    }
    if (u->activity != SCR_UPDATE)
        u->free_space = u->host.free_space(u->host.ctx);
    u->activity = SCR_UPDATE;
    if (u->screen == SCR_BUSY || u->screen == SCR_QUEUE)
        set_screen(u, SCR_UPDATE);
}

static void on_result(ui *u, const json_value *m)
{
    const char *outcome = json_str(m, "outcome", "failed");
    const char *cmd = json_str(m, "command", u->command);
    ui_screen origin = u->origin;
    int focus = u->origin_focus;

    log_printf("ui: <- result %s %s\n", cmd, outcome);
    if (!strcmp(outcome, "ok")) {
        if (u->nstatus > u->cmd_first_status)
            snprintf(u->note, sizeof(u->note), "%s", u->status[u->nstatus - 1].text);
        else
            snprintf(u->note, sizeof(u->note), "Done.");
        reset_activity(u);
        set_screen(u, origin);
        // Back on the row that started it (enabled again at ready).
        u->tk.focus = u->pending_focus = focus;
    } else if (!strcmp(outcome, "cancelled")) {
        snprintf(u->note, sizeof(u->note), "Cancelled. Nothing was changed.");
        reset_activity(u);
        set_screen(u, origin);
        u->tk.focus = u->pending_focus = focus;
    } else {
        // Upstream's own lines, as they came, since the command started.
        size_t len = 0;
        u->error_text[0] = 0;
        int first = u->cmd_first_status;
        if (u->nstatus - first > 12)
            first = u->nstatus - 12;
        for (int i = first; i < u->nstatus; i++)
            len += (size_t)snprintf(u->error_text + len, len < sizeof(u->error_text) ? sizeof(u->error_text) - len : 0,
                                    "%s\n", u->status[i].text);
        if (!u->error_text[0])
            snprintf(u->error_text, sizeof(u->error_text), "The launcher did not say why.");
        reset_activity(u);
        u->back_to = origin;
        set_screen(u, SCR_ERROR);
    }
}

void ui_guest_line(ui *u, const char *line, size_t len)
{
    json_doc *d = json_parse(line, len);
    const json_value *m = json_root(d);
    const char *type = json_str(m, "type", NULL);

    u->last_msg_ns = now(u);
    if (u->spinner_on) {
        u->spinner_on = 0;
        u->dirty = 1;
    }
    if (!d || !type) {
        log_printf("ui: a guest line that is not a protocol message (%zu bytes) ignored\n", len);
        json_free(d);
        return;
    }
    if (u->handoff_state >= 3) {
        // The UI is gone; the engine's test report is all that may come.
        log_printf("ui: after the handoff: %s message\n", type);
        json_free(d);
        return;
    }
    if (!strcmp(type, "hello")) {
        u->hello = 1;
        u->protocol = (int)json_int(m, "protocol", 0);
        u->test_redirect = json_bool(m, "test_redirect", 0);
        snprintf(u->adapter, sizeof(u->adapter), "%s", json_str(m, "adapter", "?"));
        log_printf("ui: <- hello protocol %d, adapter %s, %s build, test redirect %s\n", u->protocol, u->adapter,
                   json_str(m, "build", "?"), u->test_redirect ? "on" : "off");
        if (u->protocol != 1) {
            snprintf(u->fatal_text, sizeof(u->fatal_text),
                     "This launcher speaks protocol %d; this app understands protocol 1.", u->protocol);
            u->gone = 1;
            set_screen(u, SCR_FATAL);
        }
        u->dirty = 1;
    } else if (!strcmp(type, "ready")) {
        u->ready = 1;
        if (u->pending_focus >= 0 && u->screen == u->origin)
            u->tk.focus = u->pending_focus;
        u->pending_focus = -1;
        if (u->screen == SCR_STARTING)
            set_screen(u, SCR_HOME);
        u->dirty = 1;
    } else if (!strcmp(type, "accounts")) {
        const json_value *a = json_get(m, "accounts");
        u->naccounts = 0;
        if (a && a->type == JSON_ARRAY)
            for (size_t i = 0; i < a->length && u->naccounts < UI_ACCOUNTS; i++) {
                u->accounts[u->naccounts].number = (int)json_int(&a->items[i], "number", (long)i + 1);
                snprintf(u->accounts[u->naccounts].name, sizeof(u->accounts[0].name), "%s",
                         json_str(&a->items[i], "username", "?"));
                u->naccounts++;
            }
        u->dirty = 1;
    } else if (!strcmp(type, "settings")) {
        const json_value *w = json_get(m, "writable");
        u->have_settings = 1;
        u->stored_accounts = json_bool(m, "stored_accounts", 0);
        u->store_writable = 0;
        if (w && w->type == JSON_ARRAY)
            for (size_t i = 0; i < w->length; i++)
                if (w->items[i].type == JSON_STRING && !strcmp(w->items[i].string, "use-stored-accounts"))
                    u->store_writable = 1;
        u->dirty = 1;
    } else if (!strcmp(type, "prompt")) {
        on_prompt(u, m);
    } else if (!strcmp(type, "status")) {
        add_status(u, json_str(m, "text", ""), json_str(m, "severity", "info"));
        u->dirty = 1;
    } else if (!strcmp(type, "progress")) {
        on_progress(u, m);
        u->dirty = 1;
    } else if (!strcmp(type, "plan")) {
        u->plan_files = (int)json_int(m, "files", 0);
        log_printf("ui: <- plan %d file(s) to download\n", u->plan_files);
        u->dirty = 1;
    } else if (!strcmp(type, "queue")) {
        if (json_bool(m, "done", 0)) {
            u->activity = SCR_BUSY;
            if (u->screen == SCR_QUEUE)
                set_screen(u, SCR_BUSY);
        } else {
            u->queue_pos = json_int(m, "position", -1);
            u->queue_eta = json_int(m, "eta", -1);
            u->activity = SCR_QUEUE;
            if (u->screen == SCR_BUSY || u->screen == SCR_UPDATE)
                set_screen(u, SCR_QUEUE);
        }
        u->dirty = 1;
    } else if (!strcmp(type, "link")) {
        snprintf(u->link_url, sizeof(u->link_url), "%s", json_str(m, "url", ""));
        log_printf("ui: <- link\n");
        u->back_to = u->screen;
        set_screen(u, SCR_LINK);
    } else if (!strcmp(type, "handoff")) {
        u->handoff_id = json_int(m, "id", -1);
        u->handoff_state = 1;
        log_printf("ui: <- handoff id=%ld: starting the game\n", u->handoff_id);
        set_screen(u, SCR_HANDOFF);
    } else if (!strcmp(type, "result")) {
        on_result(u, m);
    } else if (!strcmp(type, "fatal")) {
        snprintf(u->fatal_text, sizeof(u->fatal_text), "%s", json_str(m, "text", ""));
        log_printf("ui: <- fatal\n");
        u->gone = 1;
        reset_activity(u);
        set_screen(u, SCR_FATAL);
    } else if (!strcmp(type, "stage")) {
        // For the host's last-session record (runtime/ext/session.c); the
        // screens follow status and progress.
        log_printf("ui: <- stage %.16s\n", json_str(json_root(d), "stage", "?"));
    } else if (!strcmp(type, "engine")) {
        log_printf("ui: <- engine report (tests)\n");
    } else {
        log_printf("ui: <- unknown message type %.32s ignored\n", type);
    }
    json_free(d);
}

void ui_guest_gone(ui *u, const char *why)
{
    if (u->handoff_state >= 4 || u->gone)
        return;
    u->gone = 1;
    log_printf("ui: the launcher is gone (%s)\n", why);
    snprintf(u->fatal_text, sizeof(u->fatal_text), "The launcher has stopped (%s).", why);
    reset_activity(u);
    set_screen(u, SCR_FATAL);
}

// ---- input --------------------------------------------------------------------
static void open_info(ui *u, ui_info which)
{
    u->info = which;
    u->back_to = u->screen;
    set_screen(u, SCR_INFO);
}

static void act(ui *u, int id)
{
    if (id == ID_HINT_BACK)
        id = ui_back_action(u);
    if (id <= 0)
        return;
    switch (u->screen) {
    case SCR_NOTICE:
        if (id == ID_ACCEPT) {
            u->notice_ok = 1;
            settings_save(u);
            log_printf("ui: notice accepted\n");
            set_screen(u, u->last_pending ? SCR_LAST_SESSION : u->ready ? SCR_HOME : SCR_STARTING);
        } else if (id == ID_QUIT) {
            u->quit = 1;
        }
        break;
    case SCR_LAST_SESSION:
        if (id == ID_REPORT && !u->last_result[0]) {
            char where[256] = "";
            int r = u->host.save_report ? u->host.save_report(u->host.ctx, where, sizeof(where)) : -1;

            if (r == 0)
                snprintf(u->last_result, sizeof(u->last_result), "Report saved: %s", where);
            else
                snprintf(u->last_result, sizeof(u->last_result), "The report could not be saved.");
            log_printf("ui: last session: report %s\n", r == 0 ? "saved" : "not saved");
            u->dirty = 1;
        } else if (id == ID_OK) {
            u->last_pending = 0;
            log_printf("ui: last session: seen\n");
            set_screen(u, u->ready ? SCR_HOME : SCR_STARTING);
        }
        break;
    case SCR_STARTING:
    case SCR_FATAL:
        if (id == ID_QUIT)
            u->quit = 1;
        break;
    case SCR_HOME:
        if (id >= ID_ACCOUNT && id < ID_ACCOUNT + 1000) {
            char extra[32];
            snprintf(extra, sizeof(extra), "\"account\":%d", id - ID_ACCOUNT);
            send_command(u, "play", extra);
        } else if (id == ID_LOGIN) {
            send_command(u, "play", NULL);
        } else if (id == ID_ADD) {
            send_command(u, "add_account", NULL);
        } else if (id == ID_SETTINGS) {
            u->note[0] = 0;
            set_screen(u, SCR_SETTINGS);
        } else if (id == ID_QUIT) {
            if (u->ready)
                send_command(u, "quit", NULL);
            u->quit = 1;
        } else if (id == ID_MORE_UP || id == ID_MORE_DOWN) {
            u->list_first[SCR_HOME] += id == ID_MORE_UP ? -LIST_ROWS : LIST_ROWS;
            u->dirty = 1;
        }
        break;
    case SCR_PROMPT:
        if (id == ID_TYPE)
            type_answer(u);
        else if (id == ID_CANCEL)
            answer_cancel(u);
        break;
    case SCR_CHOICE:
        if (id >= ID_OPTION && id < ID_OPTION + UI_OPTIONS + 1000) {
            int k = id - ID_OPTION;
            answer_number(u, u->noptions ? u->options[k].value : u->min + k);
        } else if (id == ID_CANCEL) {
            answer_cancel(u);
        } else if (id == ID_MORE_UP || id == ID_MORE_DOWN) {
            u->list_first[SCR_CHOICE] += id == ID_MORE_UP ? -LIST_ROWS : LIST_ROWS;
            u->dirty = 1;
        }
        break;
    case SCR_CONFIRM:
        if (id == ID_YES)
            answer_bool(u, 1);
        else if (id == ID_NO)
            answer_bool(u, 0);
        else if (id == ID_CANCEL)
            answer_cancel(u);
        break;
    case SCR_SETTINGS:
        if (id == ID_BACK) {
            set_screen(u, SCR_HOME);
        } else if (id == ID_STORE) {
            send_command(u, "set_setting",
                         u->stored_accounts ? "\"name\":\"use-stored-accounts\",\"value\":false"
                                            : "\"name\":\"use-stored-accounts\",\"value\":true");
        } else if (id == ID_CHANGE_PW) {
            send_command(u, "change_password", NULL);
        } else if (id == ID_REMOVE) {
            send_command(u, "remove_account", NULL);
        } else if (id == ID_SAVED) {
            open_info(u, INFO_SAVED);
        } else if (id == ID_GAMELOG) {
            u->game_log = !u->game_log;
            settings_save(u);
            log_printf("ui: game log %s\n", u->game_log ? "on" : "off");
            u->dirty = 1;
        } else if (id == ID_STORAGE) {
            u->storage_state = 1;
            u->host.storage_start(u->host.ctx);
            open_info(u, INFO_STORAGE);
        } else if (id == ID_LICENCES) {
            u->back_to = SCR_SETTINGS;
            set_screen(u, SCR_LICENCES);
        } else if (id == ID_ABOUT) {
            snprintf(u->link_url, sizeof(u->link_url), "%s", u->url);
            u->back_to = SCR_SETTINGS;
            set_screen(u, SCR_LINK);
        }
        break;
    case SCR_INFO:
    case SCR_LICENCES:
    case SCR_LINK:
        if (id == ID_BACK)
            set_screen(u, u->back_to);
        break;
    case SCR_ERROR:
        if (id == ID_OK)
            set_screen(u, u->back_to == SCR_SETTINGS ? SCR_SETTINGS : SCR_HOME);
        break;
    default:
        break;
    }
}

void ui_input(ui *u, const tk_input *in)
{
    int id;

    if (u->handoff_state)
        return;
    if (in->kind == TK_IN_MINUS) {
        u->show_frame = !u->show_frame;
        u->dirty = 1;
        return;
    }
    if (in->kind == TK_IN_PLUS) {
        if (u->screen == SCR_HOME || u->screen == SCR_FATAL || u->screen == SCR_STARTING)
            act(u, ID_QUIT);
        return;
    }
    ui_layout(u, NULL);
    int focus = u->tk.focus, pressed = u->tk.pressed;
    id = tk_input_apply(&u->tk, in);
    if (u->tk.scroll_delta) {
        int s = u->scroll[u->screen] + u->tk.scroll_delta;
        u->tk.scroll_delta = 0;
        u->scroll[u->screen] = s < 0 ? 0 : s > u->scroll_max[u->screen] ? u->scroll_max[u->screen] : s;
        u->dirty = 1;
    }
    if (u->tk.focus != focus || u->tk.pressed != pressed)
        u->dirty = 1;
    if (id >= 0) {
        u->dirty = 1;
        act(u, id);
    }
}

// ---- frames ---------------------------------------------------------------------
static int busy_screen(ui_screen s)
{
    return s == SCR_STARTING || s == SCR_BUSY || s == SCR_QUEUE || s == SCR_UPDATE;
}

int ui_tick(ui *u)
{
    uint64_t t = now(u);
    int flags = 0;

    if (u->quit)
        return UI_QUIT;
    if (u->handoff_state == 2)
        return UI_RELEASE;
    if (u->handoff_state >= 3)
        return 0;
    if (busy_screen(u->screen) && t - u->last_msg_ns >= SILENCE_NS) {
        int phase = (int)((t / SPIN_STEP_NS) % 8);
        if (!u->spinner_on || phase != u->spinner_phase) {
            u->spinner_on = 1;
            u->spinner_phase = phase;
            u->dirty = 1;
        }
    }
    if (u->screen == SCR_UPDATE && t - u->last_msg_ns >= FREE_EVERY_NS) {
        // Silent update screen: keep the free space current.
        long long f = u->host.free_space(u->host.ctx);
        if (f != u->free_space) {
            u->free_space = f;
            u->dirty = 1;
        }
    }
    if (u->storage_state == 1 && u->host.storage_poll(u->host.ctx, u->storage)) {
        u->storage_state = 2;
        u->dirty = 1;
    }
    if (u->dirty)
        flags |= UI_REDRAW;
    return flags;
}

void ui_render(ui *u, tk_canvas *c)
{
    tk_seen_reset();
    ui_layout(u, c);
    u->dirty = 0;
    if (u->handoff_state == 1)
        u->handoff_state = 2;   // on screen: the next tick asks for the release
}

void ui_released(ui *u)
{
    char line[128];

    if (u->handoff_state != 2)
        return;
    u->handoff_state = 3;
    snprintf(line, sizeof(line), "{\"type\":\"answer\",\"id\":%ld,\"value\":true}", u->handoff_id);
    log_printf("ui: -> answer id=%ld (go ahead): the game starts\n", u->handoff_id);
    send_line(u, line, 0);
    u->handoff_state = 4;
}

// ---- lifecycle ------------------------------------------------------------------
static void set_style(ui *u)
{
    u->style.theme = u->dark ? &tk_dark : &tk_light;
    // 1080p is the design size; 720p scales everything by 2/3.
    u->style.scale_num = u->h;
    u->style.scale_den = 1080;
}

void ui_resize(ui *u, int width, int height)
{
    if (width == u->w && height == u->h)
        return;
    log_printf("ui: framebuffer %dx%d -> %dx%d (state kept)\n", u->w, u->h, width, height);
    u->w = width;
    u->h = height;
    set_style(u);
    u->dirty = 1;
}

void ui_resumed(ui *u, uint64_t gap_ns)
{
    log_printf("ui: resumed after %llu ms\n", (unsigned long long)(gap_ns / 1000000ULL));
    u->last_msg_ns = now(u);
    u->nsamples = 0;   // a pause is not slowness: measure again
    u->speed = 0;
    u->dirty = 1;
}

void ui_set_dark(ui *u, int dark)
{
    u->dark = dark != 0;
    set_style(u);
    u->dirty = 1;
}

void ui_set_frame_text(ui *u, const char *text)
{
    if (strcmp(u->frame_text, text)) {
        snprintf(u->frame_text, sizeof(u->frame_text), "%s", text);
        if (u->show_frame)
            u->dirty = 1;
    }
}

ui *ui_create(const ui_host *host, const ui_config *cfg)
{
    ui *u = calloc(1, sizeof(*u));

    if (!u)
        return NULL;
    if (tk_text_init()) {
        free(u);
        return NULL;
    }
    u->host = *host;
    snprintf(u->data_dir, sizeof(u->data_dir), "%s", cfg->data_dir ? cfg->data_dir : ".");
    snprintf(u->version, sizeof(u->version), "%s", cfg->version ? cfg->version : "?");
    snprintf(u->url, sizeof(u->url), "%s", cfg->project_url ? cfg->project_url : "");
    u->w = cfg->width;
    u->h = cfg->height;
    u->dark = cfg->dark != 0;
    set_style(u);
    tk_ui_reset(&u->tk);
    u->handoff_id = -1;
    u->pending_focus = -1;
    u->free_space = -1;
    reset_activity(u);
    settings_load(u);
    u->last_msg_ns = now(u);
    u->screen = SCR_COUNT;
    if (cfg->last_session && cfg->last_session[0]) {
        snprintf(u->last_text, sizeof(u->last_text), "%s", cfg->last_session);
        u->last_pending = 1;
    }
    set_screen(u, !u->notice_ok ? SCR_NOTICE : u->last_pending ? SCR_LAST_SESSION : SCR_STARTING);
    log_printf("ui: %dx%d, %s theme, notice %s\n", u->w, u->h, u->dark ? "dark" : "light",
               u->notice_ok ? "accepted earlier" : "to be shown");
    return u;
}

void ui_destroy(ui *u)
{
    if (!u)
        return;
    gq_wipe(u, sizeof(*u));
    free(u);
}

// ---- tests ----------------------------------------------------------------------
const char *ui_screen_name(const ui *u)
{
    switch (u->screen) {
    case SCR_NOTICE: return "notice";
    case SCR_LAST_SESSION: return "last-session";
    case SCR_STARTING: return "starting";
    case SCR_HOME: return "home";
    case SCR_PROMPT:
        if (!strcmp(u->purpose, "master_password") || !strcmp(u->purpose, "new_master_password"))
            return "master-password";
        if (!strcmp(u->purpose, "token"))
            return "token";
        return "prompt";
    case SCR_CHOICE: return "choice";
    case SCR_CONFIRM: return "confirm";
    case SCR_BUSY: return "busy";
    case SCR_QUEUE: return "queue";
    case SCR_UPDATE: return "update";
    case SCR_SETTINGS: return "settings";
    case SCR_INFO: return u->info == INFO_SAVED ? "saved-info" : "storage";
    case SCR_LICENCES: return "licences";
    case SCR_LINK: return u->back_to == SCR_SETTINGS && !strcmp(u->link_url, u->url) ? "about" : "link";
    case SCR_ERROR: return "error";
    case SCR_FATAL: return "fatal";
    case SCR_HANDOFF: return "handoff";
    default: return "?";
    }
}

const tk_ui *ui_widgets(const ui *u) { return &u->tk; }
int ui_spinner_shown(const ui *u) { return u->spinner_on && busy_screen(u->screen); }
int ui_handoff_answered(const ui *u) { return u->handoff_state >= 4; }
