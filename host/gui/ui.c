// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the login UI: protocol, input and lifecycle (ui.h).
// Screens are chosen by the protocol's structured fields (type, kind,
// purpose, outcome), never by the wording of a status line (docs/ui.md).
//
// Rule 4: the answer to a secret prompt exists here only between the system
// keyboard's return and send(): it is never drawn, never logged (the log
// says "answer id=N (secret)"), joins the log's redaction filter first, and
// every buffer that held it is wiped before ui_input() returns. The one
// exception is the home screen's password field (ADR 0031): a password typed
// there is held in u->f_pass from the keyboard's return until the login
// that uses it answers the launcher's password prompt (or fails, or the UI
// ends), joins the redaction filter at once, is drawn only as dots, and is
// wiped as soon as it has been sent.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gq.h"
#include "json.h"
#include "log.h"
#include "ui_art.h"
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

// ---- ui.json (sdmc:/switch/Toontown-Rewritten-NX/data/ui.json; rule 6) ----------------------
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
    u->game_log = json_bool(json_root(d), "game_log", 1);
    snprintf(u->last_user, sizeof(u->last_user), "%s", json_str(json_root(d), "last_user", ""));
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
    {
        char line[256];
        json_writer w;

        jw_init(&w, line, sizeof(line));
        jw_raw(&w, "{\"game_log\":");
        jw_raw(&w, u->game_log ? "true" : "false");
        jw_raw(&w, ",\"last_user\":");
        jw_string(&w, u->last_user);
        jw_raw(&w, "}\n");
        fputs(w.overflow ? "{}\n" : line, f);
    }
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
        u->note[0] = 0;
        u->ready = 0;
        u->last_msg_ns = now(u);
        // From the home screen the work shows on its television (ADR
        // 0031); from settings, on the busy screen.
        u->activity = u->origin == SCR_HOME ? SCR_HOME : SCR_BUSY;
        set_screen(u, u->activity);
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
    // master password of ADR 0026) goes back to the home screen; the busy
    // screen would wait for a result that never comes.
    set_screen(u, !u->command[0] && !u->ready ? SCR_HOME : u->activity);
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

// ---- the login form (ADR 0031) ---------------------------------------------------
static void add_status(ui *u, const char *text, const char *severity);

static int account_index(const ui *u, const char *name)
{
    for (int i = 0; i < u->naccounts; i++)
        if (name[0] && !strcmp(u->accounts[i].name, name))
            return i;
    return -1;
}

static int account_number(const ui *u, const char *name)
{
    int i = account_index(u, name);

    return i < 0 ? 0 : u->accounts[i].number;
}

static void wipe_pass(ui *u)
{
    gq_wipe(u->f_pass, sizeof(u->f_pass));
    if (u->pass_state == PASS_TYPED)
        u->pass_state = PASS_NONE;
}

// The form shows saved account i (its password as dots), or nothing (-1).
static void form_show(ui *u, int i)
{
    wipe_pass(u);
    if (i < 0 || i >= u->naccounts) {
        u->f_user[0] = 0;
        u->f_account = 0;
        u->pass_state = PASS_NONE;
    } else {
        snprintf(u->f_user, sizeof(u->f_user), "%s", u->accounts[i].name);
        u->f_account = u->accounts[i].number;
        u->pass_state = PASS_SAVED;
    }
    u->remember = 1;
    u->dirty = 1;
}

// At start: the account played last time, else the first saved one.
static void form_prefill(ui *u)
{
    int i = account_index(u, u->last_user);

    form_show(u, i >= 0 ? i : u->naccounts ? 0 : -1);
    u->tk.focus = u->f_user[0] ? ID_LOGIN : ID_USER;
}

static int form_keyboard(ui *u, ui_kbd_mode mode, const char *header, const char *guide, char *out, size_t cap)
{
    ui_kbd_request req;
    int rc;

    memset(&req, 0, sizeof(req));
    req.mode = mode;
    req.purpose = mode == UI_KBD_PASSWORD ? "password" : "username";
    req.header = header;
    req.guide = guide;
    req.max_length = (int)cap - 1 < 256 ? (int)cap - 1 : 256;
    log_printf("ui: keyboard for the form's %s\n", req.purpose);
    out[0] = 0;
    rc = u->host.keyboard(u->host.ctx, &req, out, cap);
    u->dirty = 1;
    tk_ui_reset(&u->tk);
    if (rc != 1) {
        gq_wipe(out, cap);
        log_printf("ui: keyboard %s\n", rc == 0 ? "cancelled" : "unavailable");
        return 0;
    }
    for (char *p = out; *p; p++)
        if (*p == '\n' || *p == '\r')
            *p = ' ';
    return 1;
}

static void edit_user(ui *u)
{
    char text[64];

    if (!form_keyboard(u, UI_KBD_USERNAME, "Username", "Your game account's username", text, sizeof(text)) ||
        !text[0])
        return;
    u->form_touched = 1;
    u->tk.focus = ID_PASS;
    if (!strcmp(text, u->f_user))
        return;
    snprintf(u->f_user, sizeof(u->f_user), "%s", text);
    int i = account_index(u, text);
    if (i >= 0) {
        form_show(u, i);
    } else {
        u->f_account = 0;
        if (u->pass_state == PASS_SAVED)
            u->pass_state = PASS_NONE;
    }
}

static void edit_pass(ui *u)
{
    char text[260];

    if (!form_keyboard(u, UI_KBD_PASSWORD, "Password", "Your game account's password", text, sizeof(text)) ||
        !text[0]) {
        gq_wipe(text, sizeof(text));
        return;
    }
    log_add_secret(text);   // before anything else could print it
    gq_wipe(u->f_pass, sizeof(u->f_pass));
    memcpy(u->f_pass, text, sizeof(text) < sizeof(u->f_pass) ? sizeof(text) : sizeof(u->f_pass));
    u->f_pass[sizeof(u->f_pass) - 1] = 0;
    gq_wipe(text, sizeof(text));
    u->pass_state = PASS_TYPED;
    u->form_touched = 1;
    u->tk.focus = ID_LOGIN;
    log_printf("ui: the form holds a typed password\n");
}

static void next_account(ui *u)
{
    int i = u->f_account ? account_index(u, u->f_user) : -1;

    u->form_touched = 1;
    i = i + 1 < u->naccounts ? i + 1 : -1;
    form_show(u, i);
}

// A text the form holds, as the answer to the prompt on show.
static void answer_text(ui *u, const char *text, int secret)
{
    char quoted[600];
    json_writer w;

    jw_init(&w, quoted, sizeof(quoted));
    jw_string(&w, text);
    if (!w.overflow) {
        if (secret)
            log_printf("ui: -> answer id=%ld (secret, from the form)\n", u->prompt_id);
        else
            log_printf("ui: -> answer id=%ld (text from the form, %zu bytes)\n", u->prompt_id, strlen(text));
        answer_value(u, quoted, secret);
    }
    gq_wipe(quoted, sizeof(quoted));
}

static void end_login(ui *u)
{
    u->nsteps = u->step = u->step_waiting = 0;
    u->go_pending = 0;
    wipe_pass(u);
}

static void run_step(ui *u)
{
    char extra[64];

    u->step_waiting = 0;
    if (u->step >= u->nsteps) {
        end_login(u);
        return;
    }
    switch (u->steps[u->step]) {
    case STEP_STORE_ON:
        send_command(u, "set_setting", "\"name\":\"use-stored-accounts\",\"value\":true");
        break;
    case STEP_STORE_OFF:
        send_command(u, "set_setting", "\"name\":\"use-stored-accounts\",\"value\":false");
        break;
    case STEP_ADD:
        send_command(u, "add_account", NULL);
        break;
    case STEP_CHANGE:
        send_command(u, "change_password", NULL);
        break;
    case STEP_REMOVE:
        send_command(u, "remove_account", NULL);
        break;
    case STEP_PLAY_SAVED: {
        int n = account_number(u, u->f_user);
        if (!n) {
            add_status(u, "That account is not saved. Type its password.", "error");
            end_login(u);
            u->pass_state = PASS_NONE;
            return;
        }
        snprintf(u->last_user, sizeof(u->last_user), "%s", u->f_user);
        settings_save(u);
        snprintf(extra, sizeof(extra), "\"account\":%d", n);
        send_command(u, "play", extra);
        break;
    }
    case STEP_PLAY_TYPED:
        u->last_user[0] = 0;
        settings_save(u);
        send_command(u, "play", NULL);
        break;
    }
}

static void push_step(ui *u, int step)
{
    if (u->nsteps < UI_STEPS)
        u->steps[u->nsteps++] = step;
}

// GO: the form's username and password, through the launcher's own
// commands. Remember Me on: the account is saved (added, or its password
// changed) and played as a saved account; off: it is removed if it was
// saved, and played with the password typed, which is then forgotten.
static void go(ui *u)
{
    int saved;

    if (u->command[0] || u->nsteps)
        return;
    if (!u->f_user[0]) {
        edit_user(u);
        if (!u->f_user[0])
            return;
    }
    if (u->pass_state == PASS_NONE) {
        edit_pass(u);
        if (u->pass_state == PASS_NONE)
            return;
    }
    if (!u->ready) {
        if (!u->go_pending)
            add_status(u, "The launcher is still starting; the login follows.", "info");
        u->go_pending = 1;
        u->dirty = 1;
        return;
    }
    u->go_pending = 0;
    saved = account_number(u, u->f_user);
    u->nsteps = u->step = 0;
    if (u->pass_state == PASS_SAVED && saved) {
        if (!u->stored_accounts)
            push_step(u, STEP_STORE_ON);
        push_step(u, STEP_PLAY_SAVED);
    } else if (u->pass_state == PASS_SAVED) {
        u->pass_state = PASS_NONE;
        add_status(u, "That account is not saved any more. Type its password.", "error");
        u->dirty = 1;
        return;
    } else if (u->remember) {
        if (!u->stored_accounts)
            push_step(u, STEP_STORE_ON);
        push_step(u, saved ? STEP_CHANGE : STEP_ADD);
        push_step(u, STEP_PLAY_SAVED);
    } else {
        if (saved)
            push_step(u, STEP_REMOVE);
        if (u->stored_accounts)
            push_step(u, STEP_STORE_OFF);
        push_step(u, STEP_PLAY_TYPED);
    }
    log_printf("ui: login from the form: %d step(s), %s\n", u->nsteps,
               u->pass_state == PASS_SAVED ? "saved account" : u->remember ? "to be saved" : "not saved");
    run_step(u);
}

// The launcher asks what the form already holds: answered from it.
static int auto_answer(ui *u)
{
    const char *p = u->purpose;

    if (!u->nsteps || u->origin != SCR_HOME || !u->command[0] || u->perror[0])
        return 0;
    if (!strcmp(p, "username") && u->f_user[0]) {
        answer_text(u, u->f_user, 0);
        return 1;
    }
    if ((!strcmp(p, "password") || !strcmp(p, "new_password")) && u->pass_state == PASS_TYPED && u->f_pass[0]) {
        answer_text(u, u->f_pass, 1);
        gq_wipe(u->f_pass, sizeof(u->f_pass));
        // Saved from now on (Remember Me), or gone.
        u->pass_state = u->remember ? PASS_SAVED : PASS_NONE;
        return 1;
    }
    if (!strcmp(p, "account")) {
        int n = account_number(u, u->f_user);
        if (n >= u->min && n <= u->max && n > 0) {
            answer_number(u, n);
            return 1;
        }
    }
    return 0;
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
    if (auto_answer(u))
        return;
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
    if (u->activity != SCR_HOME) {
        u->activity = SCR_UPDATE;
        if (u->screen == SCR_BUSY || u->screen == SCR_QUEUE)
            set_screen(u, SCR_UPDATE);
    }
}

static void on_result(ui *u, const json_value *m)
{
    const char *outcome = json_str(m, "outcome", "failed");
    const char *cmd = json_str(m, "command", u->command);
    ui_screen origin = u->origin;
    int focus = u->origin_focus;

    log_printf("ui: <- result %s %s\n", cmd, outcome);
    if (origin == SCR_HOME) {
        // The home screen's login (ADR 0031): the next step at "ready", or
        // the outcome on the television.
        reset_activity(u);
        set_screen(u, SCR_HOME);
        if (!strcmp(outcome, "ok") && u->nsteps && u->step + 1 < u->nsteps) {
            u->step++;
            u->step_waiting = 1;
        } else if (!strcmp(outcome, "ok")) {
            end_login(u);
        } else {
            add_status(u, !strcmp(outcome, "cancelled") ? "Cancelled." : "The login did not go through.",
                       !strcmp(outcome, "cancelled") ? "warn" : "error");
            end_login(u);
            // The password is the likeliest fix: type it (again).
            if (u->f_user[0])
                u->tk.focus = u->pending_focus = ID_PASS;
        }
        u->dirty = 1;
        return;
    }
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
        u->dirty = 1;
        if (u->step_waiting)
            run_step(u);
        else if (u->go_pending)
            go(u);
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
        if (!u->form_touched)
            form_prefill(u);
        else
            u->f_account = account_number(u, u->f_user);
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
            u->queue_pos = -1;
            if (u->activity != SCR_HOME) {
                u->activity = SCR_BUSY;
                if (u->screen == SCR_QUEUE)
                    set_screen(u, SCR_BUSY);
            }
        } else {
            u->queue_pos = json_int(m, "position", -1);
            u->queue_eta = json_int(m, "eta", -1);
            if (u->activity != SCR_HOME) {
                u->activity = SCR_QUEUE;
                if (u->screen == SCR_BUSY || u->screen == SCR_UPDATE)
                    set_screen(u, SCR_QUEUE);
            }
        }
        u->dirty = 1;
    } else if (!strcmp(type, "link")) {
        snprintf(u->link_url, sizeof(u->link_url), "%s", json_str(m, "url", ""));
        log_printf("ui: <- link\n");
        u->back_to = u->screen;
        set_screen(u, SCR_LINK);
    } else if (!strcmp(type, "news")) {
        const char *title = json_str(m, "title", ""), *date = json_str(m, "date", ""),
                   *author = json_str(m, "author", "");
        if (strcmp(title, u->news_title))
            u->scroll[SCR_HOME] = 0;
        snprintf(u->news_title, sizeof(u->news_title), "%s", title);
        snprintf(u->news_meta, sizeof(u->news_meta), "%s%s%s", date, date[0] && author[0] ? " \xc2\xb7 " : "",
                 author);
        snprintf(u->news_body, sizeof(u->news_body), "%s", json_str(m, "body", ""));
        u->have_news = title[0] != 0;
        log_printf("ui: <- news (%.8s)\n", json_str(m, "source", "?"));
        u->dirty = 1;
    } else if (!strcmp(type, "handoff")) {
        u->handoff_id = json_int(m, "id", -1);
        u->handoff_state = 1;
        end_login(u);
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
            set_screen(u, SCR_HOME);
        }
        break;
    case SCR_FATAL:
        if (id == ID_QUIT)
            u->quit = 1;
        break;
    case SCR_HOME:
        if (id == ID_QUIT) {
            if (u->ready && !u->command[0])
                send_command(u, "quit", NULL);
            u->quit = 1;
        } else if (u->command[0] || u->nsteps) {
            break;   // a login is under way: the form waits
        } else if (id == ID_LOGIN) {
            go(u);
        } else if (id == ID_USER) {
            edit_user(u);
        } else if (id == ID_USER_NEXT) {
            next_account(u);
        } else if (id == ID_PASS) {
            edit_pass(u);
        } else if (id == ID_REMEMBER) {
            u->remember = !u->remember;
            u->form_touched = 1;
            if (!u->remember && u->pass_state == PASS_SAVED) {
                u->pass_state = PASS_NONE;   // not kept: it has to be typed
                u->tk.focus = ID_PASS;
            }
            u->dirty = 1;
        } else if (id == ID_SETTINGS) {
            u->note[0] = 0;
            set_screen(u, SCR_SETTINGS);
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

    if (u->handoff_state) {
        // The loading screen takes no input, until the game has stopped.
        if (u->game_ended && (in->kind == TK_IN_A || in->kind == TK_IN_B || in->kind == TK_IN_PLUS ||
                              in->kind == TK_IN_TOUCH_UP)) {
            log_printf("ui: closed after the game stopped\n");
            u->quit = 1;
        }
        return;
    }
    if (in->kind == TK_IN_MINUS) {
        u->show_frame = !u->show_frame;
        u->dirty = 1;
        return;
    }
    if (in->kind == TK_IN_PLUS) {
        if (u->screen == SCR_HOME || u->screen == SCR_FATAL)
            act(u, ID_QUIT);
        return;
    }
    ui_layout(u, NULL);
    int focus = u->tk.focus, pressed = u->tk.pressed;
    if (u->screen == SCR_HOME && in->kind == TK_IN_RIGHT && (focus == ID_PASS || focus == ID_REMEMBER)) {
        // Right of the password and of Remember Me is GO, not the saved
        // accounts' arrow, which the nearest-centre rule would pick.
        const tk_widget *go_w = tk_find(&u->tk, ID_LOGIN);
        if (go_w && !(go_w->flags & TKF_DISABLED)) {
            u->tk.focus = ID_LOGIN;
            u->dirty = 1;
            return;
        }
    }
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
static int busy_screen(const ui *u)
{
    ui_screen s = u->screen;

    return s == SCR_BUSY || s == SCR_QUEUE || s == SCR_UPDATE ||
           (s == SCR_HOME && (u->command[0] || !u->ready) && !u->gone);
}

// ---- the loading screen (ADR 0031) ------------------------------------------------
#define RENDER_EVERY_NS 66000000ULL   // at most 15 frames a second while the game loads
#define COUNT_EVERY_NS 500000000ULL

static void loading_line(ui *u, const char *text)
{
    if (!text[0])
        return;
    if (u->nlog == UI_LOG) {
        memmove(u->log[0], u->log[1], sizeof(u->log[0]) * (UI_LOG - 1));
        u->nlog--;
    }
    snprintf(u->log[u->nlog++], sizeof(u->log[0]), "%s", text);
    u->dirty = 1;
}

static void group_digits(unsigned long long n, char *out, size_t cap)
{
    char raw[32];
    int len = snprintf(raw, sizeof(raw), "%llu", n), o = 0;

    for (int i = 0; i < len && o + 2 < (int)cap; i++) {
        if (i && (len - i) % 3 == 0)
            out[o++] = ',';
        out[o++] = raw[i];
    }
    out[o] = 0;
}

static void loading_poll(ui *u, uint64_t t)
{
    char line[512];

    for (int got = 0; u->host.log_line && got < 64; got++) {
        if (!u->host.log_line(u->host.ctx, &u->log_seq, line, sizeof(line)))
            break;
        // Without the log's clock: the screen is narrow.
        char *p = line;
        if (*p == '[') {
            char *e = strchr(p, ']');
            if (e)
                p = e + 1 + (e[1] == ' ');
        }
        size_t n = strlen(p);
        while (n && (p[n - 1] == '\n' || p[n - 1] == '\r'))
            p[--n] = 0;
        loading_line(u, p);
    }
    if (u->host.loading_counts && t - u->count_ns >= COUNT_EVERY_NS) {
        unsigned long long blocks = 0, bytes = 0;
        char num[32], text[128];

        u->count_ns = t;
        u->host.loading_counts(u->host.ctx, &blocks, &bytes);
        if (blocks != u->count_blocks) {
            u->count_blocks = blocks;
            group_digits(blocks, num, sizeof(num));
            snprintf(text, sizeof(text), "Box64: %s blocks of code translated (%.1f MB)", num,
                     (double)bytes / 1e6);
            loading_line(u, text);
        }
    }
}

static void answer_handoff(ui *u)
{
    char line[128];

    snprintf(line, sizeof(line), "{\"type\":\"answer\",\"id\":%ld,\"value\":true}", u->handoff_id);
    log_printf("ui: -> answer id=%ld (go ahead): the game starts; the loading screen stays up\n", u->handoff_id);
    send_line(u, line, 0);
    u->handoff_state = 4;
    loading_line(u, "Starting the game...");
}

int ui_tick(ui *u)
{
    uint64_t t = now(u);
    int flags = 0;

    if (u->quit)
        return UI_QUIT;
    if (u->handoff_state == 2)
        answer_handoff(u);
    if (u->handoff_state == 4) {
        // The game starts behind the loading screen; the screen goes when
        // the game asks for it.
        loading_poll(u, t);
        if (u->quit)
            return UI_QUIT;
        if (!u->game_ended && (!u->host.display_wanted || u->host.display_wanted(u->host.ctx))) {
            log_printf("ui: the game wants the screen: %d line(s) were shown\n", u->nlog);
            return UI_RELEASE;
        }
        int phase = (int)((t / SPIN_STEP_NS) % 8);
        if (!u->game_ended && phase != u->spinner_phase) {
            u->spinner_phase = phase;
            u->spinner_on = 1;
            u->dirty = 1;
        }
        return u->dirty && t - u->render_ns >= RENDER_EVERY_NS ? UI_REDRAW : 0;
    }
    if (u->handoff_state >= 3)
        return 0;
    if (busy_screen(u) && t - u->last_msg_ns >= SILENCE_NS) {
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
    u->render_ns = now(u);
    tk_seen_reset();
    ui_layout(u, c);
    u->dirty = 0;
    if (u->handoff_state == 1)
        u->handoff_state = 2;   // on screen: the next tick asks for the release
}

void ui_game_ended(ui *u)
{
    if (u->handoff_state != 4 || u->game_ended)
        return;
    loading_poll(u, now(u) + COUNT_EVERY_NS);   // its last lines first
    u->game_ended = 1;
    u->spinner_on = 0;
    log_printf("ui: the game ended behind the loading screen\n");
    loading_line(u, "error: the game stopped before it showed a window.");
    loading_line(u, "Press A or touch the screen to close.");
    u->dirty = 1;
}

void ui_released(ui *u)
{
    if (u->handoff_state != 4)
        return;
    u->handoff_state = 5;
    art_release();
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
    u->remember = 1;
    set_screen(u, u->last_pending ? SCR_LAST_SESSION : SCR_HOME);
    log_printf("ui: %dx%d, %s theme\n", u->w, u->h, u->dark ? "dark" : "light");
    return u;
}

void ui_destroy(ui *u)
{
    if (!u)
        return;
    gq_wipe(u, sizeof(*u));
    free(u);
    art_release();
}

// ---- tests ----------------------------------------------------------------------
const char *ui_screen_name(const ui *u)
{
    switch (u->screen) {
    case SCR_LAST_SESSION: return "last-session";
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
int ui_spinner_shown(const ui *u) { return u->spinner_on && busy_screen(u); }
int ui_handoff_answered(const ui *u) { return u->handoff_state >= 4; }
