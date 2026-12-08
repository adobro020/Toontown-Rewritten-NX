// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the drawn login screen (ADR 0031): filled shapes
// with smooth edges, solid or in a vertical gradient, and the screen's
// still parts. Coordinates are the 1920x1080 design's, scaled to the
// canvas: art_begin() takes the scale.
#pragma once

#include <stdint.h>
#include "tk.h"

// A shape is one or more closed outlines, then a fill. Outlines added with
// hole set cut holes in the others (they wind the other way).
void art_begin(tk_canvas *c, int scale_num, int scale_den);
void art_move(int x, int y);
void art_line(int x, int y);
void art_quad(int cx, int cy, int x, int y);
void art_rrect(int x, int y, int w, int h, int r, int hole);
void art_ellipse(int cx, int cy, int rx, int ry, int hole);
// A polygon of n points (xy: x0, y0, x1, y1, ...).
void art_poly(const int *xy, int n);
// A line through n points, width w, with round joins and ends.
void art_stroke(const int *xy, int n, int w);
// Fills what was added since the last fill: top colour at design y0,
// bottom at y1 (equal colours: solid), alpha 0..255 over everything.
void art_fill(uint32_t top, uint32_t bottom, int y0, int y1, unsigned alpha);
void art_solid(uint32_t color);

// A gear's outline: teeth around a ring, with a hole.
void art_gear(int cx, int cy, int r, int teeth, int hole_r);

// The screen's still parts, for a canvas of this size: drawn once, kept,
// copied under every frame. NULL if there is no memory for it.
const tk_canvas *art_scene(int w, int h);
void art_release(void);

// Design-space boxes the screens lay their content into.
#define ART_BOARD_X 236
#define ART_BOARD_Y 196
#define ART_BOARD_W 576
#define ART_BOARD_H 588
#define ART_TV_X 1100
#define ART_TV_Y 214
#define ART_TV_W 440
#define ART_TV_H 334
