// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the frame-time counter (frametime.c).
//
// Every frame's time (from one present to the next) goes into a histogram of
// 0.1 ms buckets: one for the whole run, one for frames while the update
// screen is up (the Phase 6 criterion: 95th percentile under 20 ms during a
// 200 MB download), and one per 5-second window, which is logged as one line.
#pragma once

#include <stddef.h>
#include <stdint.h>

#define FT_BUCKETS 1000   // 0.1 ms each: 0..100 ms; longer frames go in the last

typedef struct {
    uint32_t b[FT_BUCKETS];
    uint64_t count, max_ns;
} ft_hist;

typedef struct {
    uint64_t last_ns, window_ns;
    ft_hist all, update, window, draw;
    uint64_t redraws, window_redraws;
    uint64_t second_ns, second_sum, second_frames;
    char text[32];
} frametime;

void ft_init(frametime *ft, uint64_t now);
// A frame was presented at now; on_update: the update screen was up.
void ft_frame(frametime *ft, uint64_t now, int on_update);
// A redraw (render and upload) took ns.
void ft_draw(frametime *ft, uint64_t ns);
// Every 5 s: one line for the log (returns 1). screen names the screen.
int ft_window(frametime *ft, uint64_t now, const char *screen, char *line, size_t cap);
// The whole run, and the update screen's frames: two lines.
void ft_summary(const frametime *ft, char *line, size_t cap, int update_only);
// The overlay's text: the last second's average ("16.7 ms").
const char *ft_text(const frametime *ft);
double ft_percentile(const ft_hist *h, double p);
