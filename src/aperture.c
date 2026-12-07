/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aperture.h"
#include <math.h>
#include <stddef.h>

static const float k_fstops[] = {1.2f, 1.4f, 1.8f, 2.0f, 2.8f, 4.0f, 5.6f, 8.0f, 11.0f, 16.0f};
#define FSTOP_COUNT ((int)(sizeof(k_fstops) / sizeof(k_fstops[0])))

/* Blur radius as a fraction of frame height at f/2. */
#define APERTURE_K 0.03f

int ap_fstop_count(void)
{
	return FSTOP_COUNT;
}

float ap_fstop(int index)
{
	if (index < 0)
		index = 0;
	if (index >= FSTOP_COUNT)
		index = FSTOP_COUNT - 1;
	return k_fstops[index];
}

float ap_blur_radius_px(float fstop, uint32_t frame_h)
{
	if (fstop <= 0.0f)
		fstop = k_fstops[0];
	return APERTURE_K * (2.0f / fstop) * (float)frame_h;
}

/* Largest blur radius, in working pixels, that the spiral taps still cover densely. */
#define MAX_WORK_RADIUS 12.0f

int ap_blur_downscale(float radius_full_px)
{
	for (int d = 4; d < 16; d *= 2)
		if (radius_full_px / (float)d <= MAX_WORK_RADIUS)
			return d;
	return 16;
}

int ap_tap_count(float radius_work_px)
{
	/* about one tap per 3 square pixels of the disc */
	long taps = lroundf(3.14159265f * radius_work_px * radius_work_px / 3.0f);
	if (taps < 32)
		taps = 32;
	if (taps > 128)
		taps = 128;
	return (int)taps;
}

float ap_refine_stability(int stability_pct, int matte)
{
	if (matte)
		return 0.0f;
	if (stability_pct < 0)
		stability_pct = 0;
	if (stability_pct > 100)
		stability_pct = 100;
	return (float)stability_pct / 100.0f;
}

/* ---------------------------------------------------------------- film look (mirrors tests/ref_film.py) */

#define FILM_REF_W 1456.0f
#define MAX_GLOW_TEXELS 4.5f

static const float k_film_sigma[4] = {6.0f, 14.0f, 20.0f, 60.0f};

static float film_t(int pct)
{
	if (pct < 0)
		pct = 0;
	if (pct > 100)
		pct = 100;
	return (float)pct / 50.0f;
}

static float film_lerp(float neutral, float look_h, float t)
{
	return neutral + (look_h - neutral) * t;
}

int ap_glow_downscale(float sigma_full_px)
{
	for (int d = 4; d < 32; d *= 2)
		if (sigma_full_px / (float)d <= MAX_GLOW_TEXELS)
			return d;
	return 32;
}

/* A stock at 50 % on every slider. Field order = ref_film._stock (test_c_stock_table_matches_reference). */
struct film_stock {
	const char *key;
	float wb[3], shadow[3], hi[3], sat, contrast, tint[3], black[3], white, vignette, grain, bloom, halation;
};

static const struct film_stock k_film_stocks[AP_FILM_STOCKS] = {
	/* stocks:begin */
	{"cinema", {1.08f, 1.0f, 0.82f}, {0.02f, 0.006f, -0.01f}, {0.0f, 0.0f, 0.0f}, 0.9f, 1.0f, {1.0f, 1.0f, 1.0f}, {0.03f, 0.02f, 0.01f}, 0.98f, 0.22f, 0.012f, 0.7f, 1.8f},
	{"night", {0.97f, 1.0f, 1.05f}, {-0.03f, 0.02f, 0.06f}, {0.09f, 0.03f, -0.05f}, 0.85f, 1.05f, {1.0f, 1.0f, 1.0f}, {0.015f, 0.03f, 0.05f}, 0.98f, 0.22f, 0.012f, 0.7f, 2.8f},
	{"tealorange", {1.07f, 1.0f, 0.88f}, {-0.05f, 0.035f, 0.075f}, {0.08f, 0.02f, -0.07f}, 1.15f, 1.12f, {1.0f, 1.0f, 1.0f}, {0.0f, 0.025f, 0.035f}, 0.98f, 0.22f, 0.012f, 0.7f, 1.8f},
	{"noir", {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.0f, 1.25f, {1.0f, 1.0f, 1.0f}, {0.02f, 0.02f, 0.02f}, 0.98f, 0.22f, 0.0216f, 0.56f, 0.0f},
	{"golden", {1.15f, 1.0f, 0.70f}, {0.03f, 0.01f, -0.02f}, {0.07f, 0.03f, -0.05f}, 1.0f, 0.92f, {1.0f, 1.0f, 1.0f}, {0.06f, 0.035f, 0.01f}, 0.98f, 0.22f, 0.012f, 1.05f, 2.6f},
	{"bleach", {1.0f, 1.0f, 0.98f}, {0.0f, 0.005f, 0.01f}, {0.0f, 0.0f, 0.0f}, 0.4f, 1.35f, {1.0f, 1.0f, 1.0f}, {0.01f, 0.01f, 0.012f}, 0.98f, 0.22f, 0.018f, 0.7f, 1.8f},
	{"faded70s", {1.06f, 1.02f, 0.84f}, {0.0f, 0.02f, -0.01f}, {0.05f, 0.03f, -0.04f}, 0.8f, 0.85f, {1.0f, 1.0f, 1.0f}, {0.09f, 0.08f, 0.05f}, 0.92f, 0.22f, 0.024f, 0.7f, 1.8f},
	{"neon", {0.98f, 0.95f, 1.08f}, {-0.03f, 0.03f, 0.08f}, {0.08f, -0.03f, 0.06f}, 1.25f, 1.1f, {1.0f, 1.0f, 1.0f}, {0.01f, 0.0f, 0.03f}, 0.98f, 0.22f, 0.012f, 0.7f, 1.0f},
	{"moonlight", {0.82f, 0.93f, 1.20f}, {-0.02f, 0.01f, 0.06f}, {-0.03f, 0.0f, 0.05f}, 0.5f, 1.05f, {1.0f, 1.0f, 1.0f}, {0.01f, 0.02f, 0.045f}, 0.98f, 0.22f, 0.012f, 0.56f, 0.6f},
	{"dreamy", {1.03f, 1.0f, 0.98f}, {-0.01f, 0.03f, 0.03f}, {0.05f, 0.0f, 0.03f}, 0.85f, 0.8f, {1.0f, 1.0f, 1.0f}, {0.07f, 0.07f, 0.08f}, 0.98f, 0.22f, 0.012f, 1.26f, 1.8f},
	{"sepia", {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.0f, 1.08f, {1.08f, 0.95f, 0.75f}, {0.03f, 0.02f, 0.01f}, 0.98f, 0.22f, 0.0192f, 0.7f, 0.8f},
	{"vivid", {1.02f, 1.0f, 0.97f}, {0.0f, 0.0f, 0.015f}, {0.0f, 0.0f, 0.0f}, 1.3f, 1.18f, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f}, 0.98f, 0.22f, 0.012f, 0.7f, 1.8f},
	/* stocks:end */
};

#define WRAP_SIGMA_PX 22.0f /* at FILM_REF_W */
#define WRAP_STRENGTH 1.6f  /* at 50 % */

static float clampf(float v, float lo, float hi)
{
	return v < lo ? lo : (v > hi ? hi : v);
}

const char *ap_film_stock_key(int stock)
{
	if (stock == AP_FILM_STOCK_LUT)
		return "lut";
	return stock >= 0 && stock < AP_FILM_STOCKS ? k_film_stocks[stock].key : NULL;
}

void ap_film_params(const struct ap_film_settings *s, uint32_t frame_w, struct ap_film_uniforms *u)
{
	const bool lut = s->stock == AP_FILM_STOCK_LUT;
	const struct film_stock *st = &k_film_stocks[s->stock >= 0 && s->stock < AP_FILM_STOCKS ? s->stock : 0];
	const float colour = film_t(s->warmth), fade = film_t(s->fade), glow = film_t(s->glow);
	/* the own-LUT entry: neutral colour grade (the LUT is the colour), the rest as Cinema room */
	const float tc = lut ? 0.0f : colour;
	struct ap_film_look *l = &u->look;
	for (int i = 0; i < 3; i++) {
		l->wb[i] = fmaxf(0.0f, film_lerp(1.0f, st->wb[i], tc));
		l->shadow[i] = film_lerp(0.0f, st->shadow[i], tc);
		l->hi[i] = film_lerp(0.0f, st->hi[i], tc);
		l->tint[i] = fmaxf(0.0f, film_lerp(1.0f, st->tint[i], tc));
		l->black[i] = film_lerp(0.0f, st->black[i], fade);
	}
	l->sat = clampf(film_lerp(1.0f, st->sat, tc), 0.0f, 2.0f);
	l->contrast = clampf(film_lerp(1.0f, st->contrast, tc), 0.5f, 2.0f);
	l->white = film_lerp(1.0f, st->white, fade);
	l->vignette = film_lerp(0.0f, st->vignette, film_t(s->vignette));
	l->grain = film_lerp(0.0f, st->grain, film_t(s->grain));
	l->bloom = film_lerp(0.0f, st->bloom, glow);
	l->halation = film_lerp(0.0f, st->halation, glow);
	l->rolloff = s->rolloff ? 1.0f : 0.0f;
	l->wrap = WRAP_STRENGTH * film_t(s->wrap);
	l->lut = lut ? colour : 0.0f;
	l->mix = s->on ? 1.0f : 0.0f;
	l->subject = clampf((float)s->subject / 100.0f, 0.0f, 1.0f);
	u->bloom_thr = 0.55f;
	u->hal_thr = 0.65f;
	const float scale = (float)frame_w / FILM_REF_W;
	for (int i = 0; i < 4; i++) {
		u->sigma_px[i] = k_film_sigma[i] * scale;
		u->glow_ds[i] = ap_glow_downscale(u->sigma_px[i]);
	}
	u->grain_cell_px = 0.7f * scale;
	u->wrap_sigma_px = WRAP_SIGMA_PX * scale;
	u->wrap_ds = ap_glow_downscale(u->wrap_sigma_px);
}

/* ---------------------------------------------------------------- fades */

#define LOOK_N (sizeof(struct ap_film_look) / sizeof(float))
_Static_assert(sizeof(struct ap_film_look) == LOOK_N * sizeof(float), "ap_film_look must hold floats only");

static float anim_progress(const struct ap_film_anim *a, uint64_t now_ns)
{
	if (a->dur_s <= 0.0f || now_ns <= a->t0_ns)
		return a->dur_s <= 0.0f ? 1.0f : 0.0f;
	const double t = (double)(now_ns - a->t0_ns) / 1e9 / (double)a->dur_s;
	return t >= 1.0 ? 1.0f : (float)t;
}

void ap_film_anim_get(const struct ap_film_anim *a, uint64_t now_ns, struct ap_film_look *out)
{
	const float p = anim_progress(a, now_ns);
	if (!a->started || p >= 1.0f) {
		*out = a->to;
		return;
	}
	const float k = p * p * (3.0f - 2.0f * p);
	const float *f = (const float *)&a->from, *t = (const float *)&a->to;
	float *o = (float *)out;
	for (size_t i = 0; i < LOOK_N; i++)
		o[i] = f[i] + (t[i] - f[i]) * k;
}

bool ap_film_anim_running(const struct ap_film_anim *a, uint64_t now_ns)
{
	return a->started && anim_progress(a, now_ns) < 1.0f;
}

void ap_film_anim_set(struct ap_film_anim *a, const struct ap_film_look *target, bool animate, float dur_s,
		      uint64_t now_ns)
{
	if (!a->started) {
		a->from = a->to = *target;
		a->t0_ns = now_ns;
		a->dur_s = 0.0f;
		a->started = true;
		return;
	}
	if (animate && dur_s > 0.0f) {
		ap_film_anim_get(a, now_ns, &a->from); /* start from what is on screen */
		a->t0_ns = now_ns;
		a->dur_s = dur_s;
	} else if (animate || !ap_film_anim_running(a, now_ns)) {
		a->from = *target; /* nothing fading: snap */
		a->dur_s = 0.0f;
	}
	a->to = *target;
}

bool ap_film_skip_filter(int mode, bool show_mask, float mix)
{
	return mode == AP_MODE_SHARP && !show_mask && mix <= 0.0f;
}

bool ap_want_depth(int mode, bool depth)
{
	return depth && mode != AP_MODE_SHARP;
}

bool ap_swap_keeps_mask(int old_kind, int new_kind)
{
	return old_kind == new_kind;
}
