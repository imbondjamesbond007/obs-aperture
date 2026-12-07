/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Aperture (f-stop) to lens-blur parameters. Pure functions. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

int ap_fstop_count(void);
/* f-number for a slider index; index is clamped to the valid range. */
float ap_fstop(int index);
/* Blur disc radius in full-resolution pixels: 0.03 * (2.0 / N) * frame_h. */
float ap_blur_radius_px(float fstop, uint32_t frame_h);
/* Working-resolution divisor for the blur pass (4, 8 or 16): the smallest that keeps the radius <= 12 px. */
int ap_blur_downscale(float radius_full_px);
/* Number of spiral taps for a radius at working resolution (32..128). */
int ap_tap_count(float radius_work_px);
/* Temporal mask smoothing strength (0..1) from the Stability slider (percent).
 * High Quality (matte != 0) returns 0: its model is recurrent, and smoothing on top leaves ghost hair. */
float ap_refine_stability(int stability_pct, int matte);

/* Film look (room only). Slider values 0..100; 50 = the stock as designed, 0 = that part off, 100 = twice. */
#define AP_FILM_STOCKS 12   /* built-in stocks, 0 = "Cinema room" (v1's look H) */
#define AP_FILM_STOCK_LUT 12 /* "Your own LUT file": neutral grade + the LUT, the rest as Cinema room */
struct ap_film_settings {
	int glow, warmth /* the Colour slider */, fade, grain, vignette;
	int stock; /* 0..AP_FILM_STOCK_LUT; anything else = 0 */
	int wrap;  /* light wrap 0..100 %, 0 = off */
	bool rolloff, on;
	int subject; /* Film on you 0..100 %, 0 = the person untouched */
};
/* Everything a fade blends: floats only (ap_film_anim treats it as an array). */
struct ap_film_look {
	float wb[3], shadow[3], hi[3], tint[3], black[3];
	float sat, contrast, white, vignette, grain, bloom, halation;
	float rolloff; /* 0..1 weight of the highlight roll-off */
	float wrap;    /* light-wrap strength, 0 = off */
	float lut;     /* LUT strength (own-LUT entry only), 0 = no LUT */
	float mix;     /* 0 = Film look off, 1 = on */
	float subject; /* Film on you: 0..1 of the stock's colour, fade, grain and vignette on the person */
};
struct ap_film_uniforms {
	struct ap_film_look look;
	float grain_cell_px, bloom_thr, hal_thr;
	float sigma_px[4]; /* bloom small, halation, bloom mid, bloom wide: full-res pixels at frame_w */
	int glow_ds[4];    /* level each blur runs at (4, 8, 16 or 32), from ap_glow_downscale */
	float wrap_sigma_px;
	int wrap_ds;
};
void ap_film_params(const struct ap_film_settings *s, uint32_t frame_w, struct ap_film_uniforms *out);
/* Settings key word of a stock ("cinema" .. "vivid", "lut"), NULL out of range. */
const char *ap_film_stock_key(int stock);

/* Fades between looks. ap_film_anim_set with animate starts a smoothstep fade of dur_s seconds from what is on
 * screen at now_ns; without animate it only moves the target (a running fade continues to it, else it snaps).
 * The first set always snaps; dur_s <= 0 snaps. Zero-initialise the struct before the first set. */
struct ap_film_anim {
	struct ap_film_look from, to;
	uint64_t t0_ns;
	float dur_s;
	bool started;
};
void ap_film_anim_set(struct ap_film_anim *a, const struct ap_film_look *target, bool animate, float dur_s,
		      uint64_t now_ns);
void ap_film_anim_get(const struct ap_film_anim *a, uint64_t now_ns, struct ap_film_look *out);
bool ap_film_anim_running(const struct ap_film_anim *a, uint64_t now_ns);
/* Sharp background with Film look fully off (and no mask view) changes nothing: skip the filter, no detection. */
bool ap_film_skip_filter(int mode, bool show_mask, float mix);
/* Level (4, 8, 16 or 32) for a glow blur of sigma_full_px: the smallest keeping <= 4.5 texels, else 32. */
int ap_glow_downscale(float sigma_full_px);

/* Settings mode values. */
enum { AP_MODE_BLUR = 0, AP_MODE_REMOVE = 1, AP_MODE_SHARP = 2 };
/* Whether the depth model should run: Depth-aware blur on, in Blur or Remove (as v0.1); never in Sharp background. */
bool ap_want_depth(int mode, bool depth);
/* A worker swap that keeps the person engine (only depth on/off changed) keeps showing the last cut-out until the
 * new worker delivers one, instead of flashing the unfiltered picture. */
bool ap_swap_keeps_mask(int old_kind, int new_kind);
