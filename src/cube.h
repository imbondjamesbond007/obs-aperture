/* SPDX-License-Identifier: GPL-3.0-or-later */
/* .cube 3D LUT files (Adobe/Resolve format). Pure C, no OBS. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AP_CUBE_MIN_SIZE 2
#define AP_CUBE_MAX_SIZE 128

struct ap_cube {
	uint32_t size;          /* grid points per axis */
	float dmin[3], dmax[3]; /* input domain (default 0..1) */
	float *rgba;            /* size^3 RGBA texels, red fastest then green then blue; alpha 1 (malloc) */
	char title[64];
};

/* Parses text (len bytes, need not be NUL-terminated). On failure returns false, writes a short reason to err and
 * leaves out->rgba NULL. Numbers are read without the C locale (a decimal comma is an error). */
bool ap_cube_parse(const char *text, size_t len, struct ap_cube *out, char *err, size_t errsz);
void ap_cube_free(struct ap_cube *c);

/* Loader -> graphics thread hand-over (the caller locks). A put with no table (rgba NULL: the load failed or no
 * file) asks the graphics thread to drop the current LUT; the newest put wins. */
enum ap_lut_take { AP_LUT_NONE, AP_LUT_NEW, AP_LUT_CLEAR };
struct ap_lut_slot {
	struct ap_cube cube;
	bool clear;
};
/* Takes ownership of *cube (its rgba is set to NULL). */
void ap_lut_slot_put(struct ap_lut_slot *s, struct ap_cube *cube);
/* AP_LUT_NEW: *out owns the table (free with ap_cube_free). AP_LUT_CLEAR: drop the current LUT. */
enum ap_lut_take ap_lut_slot_take(struct ap_lut_slot *s, struct ap_cube *out);
void ap_lut_slot_free(struct ap_lut_slot *s);
