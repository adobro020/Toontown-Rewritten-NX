// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the login UI's state, shared by ui.c (protocol,
// input, lifecycle) and ui_screens.c (layout and drawing).
#pragma once

#include "tk.h"
#include "ui.h"

typedef enum {
    SCR_LAST_SESSION,
    SCR_HOME,
    SCR_PROMPT,
    SCR_CHOICE,
    SCR_CONFIRM,
    SCR_BUSY,
    SCR_QUEUE,
    SCR_UPDATE,
    SCR_SETTINGS,
    SCR_INFO,
    SCR_LICENCES,
    SCR_LINK,
    SCR_ERROR,
    SCR_FATAL,
    SCR_HANDOFF,
    SCR_COUNT
} ui_screen;

// Widget ids (tk.h); rows of lists add their index to a base.
enum {
    ID_NONE = 0,
    ID_BACK, ID_QUIT, ID_ACCEPT, ID_LOGIN, ID_ADD, ID_SETTINGS, ID_TYPE, ID_CANCEL, ID_YES, ID_NO, ID_OK,
    ID_STORE, ID_CHANGE_PW, ID_REMOVE, ID_SAVED, ID_GAMELOG, ID_STORAGE, ID_LICENCES, ID_ABOUT,
    ID_SCROLL, ID_HINT_BACK, ID_MORE_UP, ID_MORE_DOWN, ID_REPORT,
    ID_USER, ID_USER_NEXT, ID_PASS, ID_REMEMBER,
    ID_ACCOUNT = 100,   // + account number
    ID_OPTION = 200,    // + option index
};

#define UI_ACCOUNTS 32
#define UI_OPTIONS 32
#define UI_STATUS 32
#define UI_TEXT 4096
#define UI_FILES 64
#define LIST_ROWS 6   // rows a list shows at once (more: "More" buttons)
#define UI_LOG 48     // lines the loading screen keeps
#define UI_STEPS 4

// The password field (ADR 0031): empty, a saved account's (drawn as dots;
// the password itself never leaves the guest), or typed here.
enum { PASS_NONE, PASS_SAVED, PASS_TYPED };
// One login from the home screen is a few launcher commands in a row.
enum { STEP_STORE_ON, STEP_STORE_OFF, STEP_ADD, STEP_CHANGE, STEP_REMOVE, STEP_PLAY_SAVED, STEP_PLAY_TYPED };

typedef struct {
    char text[512];
    char severity[8];
} ui_status;

typedef enum { INFO_SAVED, INFO_STORAGE } ui_info;

struct ui {
    ui_host host;
    char data_dir[512], version[128], url[256];
    int w, h, dark;
    tk_style style;
    tk_ui tk;
    ui_screen screen;
    ui_screen back_to;          // link / info / licences: where Back goes
    int dirty;
    int list_first[SCR_COUNT];  // first row of a screen's list
    int scroll[SCR_COUNT];      // scroll views' offsets
    int scroll_max[SCR_COUNT];

    // ui.json
    int game_log;
    char last_user[64];         // the account last played (prefilled next time)

    // the previous session, when it did not end cleanly (ADR 0019)
    int last_pending;           // the "last session" screen is still to be seen
    char last_text[512], last_result[300];

    // the protocol
    int hello, protocol, test_redirect, ready, gone;
    char adapter[32];
    struct {
        int number;
        char name[64];
    } accounts[UI_ACCOUNTS];
    int naccounts, have_settings, stored_accounts, store_writable;
    char command[32];           // the command running, "" if none
    ui_screen origin;           // the screen it was started from
    int origin_focus;           // and the widget focused there
    int pending_focus;          // restored at the next ready (-1: none)
    ui_screen activity;         // busy, queue or update: shown between prompts
    uint64_t last_msg_ns;

    // the prompt on show
    long prompt_id;
    char kind[16], purpose[32], label[256], context[UI_TEXT], perror[256];
    long min, max, max_length;
    struct {
        long value;
        char label[96];
    } options[UI_OPTIONS];
    int noptions;
    char typed_user[64];        // the username just typed (not a secret)

    // status lines
    ui_status status[UI_STATUS];
    int nstatus, cmd_first_status;   // cmd_first_status: index where the command began
    long status_total;
    char note[512];             // the last command's outcome, on home

    // queue and update
    long queue_pos, queue_eta;
    char stage[16], file[128];
    long long done, total;
    int plan_files;
    struct {
        char name[96];
        int unpack;             // the decompress stage's entry (else the download's)
        long long done, total;
        int finished;
    } files[UI_FILES];
    int nfiles;
    long long bytes_samples[16];
    uint64_t sample_ns[16];
    int nsamples;
    double speed;               // bytes per second, 0: unknown
    long long free_space;

    // results
    char error_text[UI_TEXT];
    char fatal_text[UI_TEXT];
    char link_url[512];
    ui_info info;

    // storage use
    int storage_state;          // 0 not asked, 1 counting, 2 done
    long long storage[4];

    // the handoff
    long handoff_id;
    int handoff_state;          // 0 none, 1 on show, 2 drawn, 3 released, 4 answered
    int quit;

    // the frame-time counter
    int show_frame;
    char frame_text[64];

    // the spinner
    int spinner_on, spinner_phase;

    // the login form on the home screen (ADR 0031)
    char f_user[64];
    int f_account;              // the saved account the form shows, 0: none
    int pass_state;             // PASS_*
    char f_pass[260];           // rule 4: a typed password, never drawn or logged; wiped once used
    int remember, form_touched, go_pending;
    int steps[UI_STEPS], nsteps, step, step_waiting;

    // the game's news (ADR 0031)
    int have_news;
    char news_title[256], news_meta[256], news_body[UI_TEXT];

    // the loading screen, after the handoff (ADR 0031)
    char log[UI_LOG][160];
    int nlog;
    uint64_t log_seq, count_ns, render_ns;
    unsigned long long count_blocks;
    int game_ended;          // the game stopped behind the loading screen
};

// ui_screens.c
void ui_layout(ui *u, tk_canvas *c);   // c NULL: lay out only
const char *ui_screen_title(const ui *u);
int ui_back_action(const ui *u);
void ui_format_bytes(long long n, char *out, size_t cap);
extern const char *const ui_licences_text;
