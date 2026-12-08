// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the inside of the guest's libX11.so.6 (Phase 8,
// ADR 0017). One display, one screen whose size is the console's, windows
// that all fill it, and events made from the host's input service.
#pragma once

#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xlibint.h>
#include <X11/Xutil.h>
#include <pthread.h>
#include <stdint.h>

#define X11_HIDDEN __attribute__((visibility("hidden")))
#define EXPORT __attribute__((visibility("default")))

#define ROOT_WINDOW 0x100UL
#define DEFAULT_COLORMAP 0x101UL
#define VISUAL_ID 0x21UL     // glx.c's GLX_VISUAL_ID
#define FIRST_ID 0x200000UL

// The one lock over the shim's state (recursive: a program's event
// predicate may call Xlib).
X11_HIDDEN extern pthread_mutex_t nx2x_lock;
#define LOCK() pthread_mutex_lock(&nx2x_lock)
#define UNLOCK() pthread_mutex_unlock(&nx2x_lock)

// x11.c
X11_HIDDEN XID nx2x_new_id(void);
X11_HIDDEN Time nx2x_time(void);
X11_HIDDEN void nx2x_log_once(const char *what);
X11_HIDDEN void nx2x_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
// The screen's size now (the host's), and its serial.
X11_HIDDEN void nx2x_screen_size(int *w, int *h);

// keyboard.c
X11_HIDDEN void nx2x_keyboard_init(void);
// The key for a keysym, and whether Shift must be held for it (0 if none:
// a key is made for it among the spare ones).
X11_HIDDEN KeyCode nx2x_keycode_for(KeySym sym, int *shift);
// Modifier bits a key press or release changes (ShiftMask, ControlMask...).
X11_HIDDEN unsigned nx2x_modifier_of(KeyCode code);

// randr.c (in libXrandr.so.2, through the hook libX11 exports)
typedef void (*nx2x_mode_hook)(Display *dpy, int width, int height);
