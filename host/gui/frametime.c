// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the frame-time counter (frametime.h).
#include <stdio.h>
#include <string.h>
#include "frametime.h"

#define WINDOW_NS 5000000000ULL

static void add(ft_hist *h, uint64_t ns)
{
    uint64_t k = ns / 100000ULL;

    h->b[k >= FT_BUCKETS ? FT_BUCKETS - 1 : k]++;
    h->count++;
    if (ns > h->max_ns)
        h->max_ns = ns;
}

void ft_init(frametime *ft, uint64_t now)
{
    memset(ft, 0, sizeof(*ft));
    ft->last_ns = ft->window_ns = ft->second_ns = now;
}

void ft_frame(frametime *ft, uint64_t now, int on_update)
{
    uint64_t d = now - ft->last_ns;

    ft->last_ns = now;
    // A gap of seconds is the process being stopped (HOME, sleep: Budgets 7),
    // not a slow frame.
    if (d > 1000000000ULL)
        return;
    add(&ft->all, d);
    add(&ft->window, d);
    if (on_update)
        add(&ft->update, d);
    ft->second_sum += d;
    ft->second_frames++;
    if (now - ft->second_ns >= 1000000000ULL) {
        snprintf(ft->text, sizeof(ft->text), "%.1f ms",
                 (double)ft->second_sum / (double)(ft->second_frames ? ft->second_frames : 1) / 1e6);
        ft->second_ns = now;
        ft->second_sum = ft->second_frames = 0;
    }
}

void ft_draw(frametime *ft, uint64_t ns)
{
    add(&ft->draw, ns);
    ft->redraws++;
    ft->window_redraws++;
}

double ft_percentile(const ft_hist *h, double p)
{
    uint64_t want, seen = 0;

    if (!h->count)
        return 0;
    want = (uint64_t)((double)h->count * p + 0.999999);
    if (want < 1)
        want = 1;
    for (int i = 0; i < FT_BUCKETS; i++) {
        seen += h->b[i];
        if (seen >= want)
            return (i + 1) * 0.1;   // the bucket's upper edge, in ms
    }
    return h->max_ns / 1e6;
}

int ft_window(frametime *ft, uint64_t now, const char *screen, char *line, size_t cap)
{
    if (now - ft->window_ns < WINDOW_NS)
        return 0;
    snprintf(line, cap,
             "ui: frames %llu (%s): frame ms p50 %.1f p95 %.1f max %.1f; redraws %llu, draw ms p95 %.1f\n",
             (unsigned long long)ft->window.count, screen, ft_percentile(&ft->window, 0.5),
             ft_percentile(&ft->window, 0.95), ft->window.max_ns / 1e6, (unsigned long long)ft->window_redraws,
             ft_percentile(&ft->draw, 0.95));
    memset(&ft->window, 0, sizeof(ft->window));
    ft->window_redraws = 0;
    ft->window_ns = now;
    return 1;
}

void ft_summary(const frametime *ft, char *line, size_t cap, int update_only)
{
    const ft_hist *h = update_only ? &ft->update : &ft->all;

    snprintf(line, cap, "ui: frame times %s: %llu frames, p50 %.1f ms, p95 %.1f ms, max %.1f ms%s\n",
             update_only ? "on the update screen" : "over the run", (unsigned long long)h->count,
             ft_percentile(h, 0.5), ft_percentile(h, 0.95), h->max_ns / 1e6,
             update_only ? "" : "");
}

const char *ft_text(const frametime *ft) { return ft->text; }
