/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The OBS filter: graphics-thread passes around the detection worker. */
#include "aperture-filter.h"
#include "aperture.h"
#include "cube.h"
#include "engine.h"
#include "plat.h"
#include "schedule.h"
#include "worker.h"

#include <graphics/vec2.h>
#include <graphics/vec3.h>
#include <graphics/vec4.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h> /* util/platform.h uses struct stat */
#include <util/platform.h>

#define T(s) obs_module_text(s)
#define LEVELS 5 /* full, 1/2, 1/4, 1/8, 1/16 */
#define MASK_CAP (640u * 360u)
#define DEPTH_CAP (320u * 192u)
#define STATUS_LOG_INTERVAL 5.0f

#ifdef _WIN32
#define USE_GPU true
#else
#define USE_GPU false
#endif

struct ap_settings {
	int mode, quality, aperture, bokeh, softness, offset, stability;
	bool show_mask, depth, film, film_rolloff;
	int film_glow, film_warmth, film_fade, film_grain, film_vignette, film_stock, film_wrap, film_subject;
	float film_fade_time;
};

#define MODE_BLUR AP_MODE_BLUR
#define MODE_REMOVE AP_MODE_REMOVE
#define MODE_SHARP AP_MODE_SHARP
#define GLOW_BLURS 4 /* bloom small, halation, bloom mid, bloom wide */

struct ap_filter {
	obs_source_t *context;
	char data_dir[1024];
	bool runtime_ok;
	char init_error[600];

	plat_mutex_t settings_lock; /* settings written by update() on the UI thread */
	struct ap_settings settings;

	plat_mutex_t worker_lock; /* guards the worker pointer for get_properties() */
	struct ap_worker *worker;

	_Atomic bool new_frame;
	obs_hotkey_pair_id hotkey;

	/* own LUT: read and parsed on a loader thread, uploaded on the graphics thread */
	plat_mutex_t lut_lock;
	char lut_want[1024];        /* path asked for ("" = none) */
	uint32_t lut_want_gen;      /* bumped on every new path */
	bool lut_loading;           /* a loader thread is running */
	bool lut_thread_set;        /* lut_thread holds a thread to join */
	plat_thread_t lut_thread;
	struct ap_lut_slot lut_slot; /* parsed LUT, or "drop the LUT" after a failed load, waiting for the GPU */
	char lut_status[200];

	/* graphics thread only */
	struct ap_settings cur;
	int worker_kind;
	bool worker_depth;
	struct ap_sched sched;
	gs_effect_t *effect;
	gs_eparam_t *p_image, *p_mask, *p_mask_new, *p_mask_prev, *p_blurred, *p_texel, *p_mask_texel, *p_stability,
		*p_radius, *p_taps, *p_highlight, *p_softness, *p_offset, *p_mode, *p_blurred_mid, *p_depth, *p_focus,
		*p_depth_on, *p_matte, *p_gate, *p_bloom_thr, *p_hal_thr, *p_blur_dir, *p_sigma, *p_glow_p, *p_glow_s,
		*p_glow_h, *p_glow_m, *p_glow_w, *p_film_on, *p_film_wb, *p_film_shadow, *p_film_black, *p_film_sat,
		*p_film_white, *p_film_vignette, *p_film_grain, *p_grain_cell, *p_film_seed, *p_film_bloom,
		*p_film_halation, *p_frame_size, *p_film_hi, *p_film_contrast, *p_film_tint, *p_film_rolloff,
		*p_film_lut, *p_lut_min, *p_lut_max, *p_lut_n, *p_film_wrap, *p_film_mix, *p_wrap_tex, *p_film_lut_tex, *p_film_subject;
	gs_texrender_t *tr_src, *tr_level[LEVELS], *tr_det, *tr_ref[2], *tr_blur, *tr_blur_mid, *tr_sharp, *tr_cache;
	gs_texrender_t *tr_glow_p, *tr_glow_8, *tr_glow_16, *tr_glow_32, *tr_glow_x[GLOW_BLURS], *tr_glow[GLOW_BLURS];
	gs_texrender_t *tr_wrap_p, *tr_wrap_8, *tr_wrap_16, *tr_wrap_32, *tr_wrap_x, *tr_wrap;
	uint32_t film_frame;
	struct ap_film_anim anim;
	struct ap_settings anim_prev; /* what the last frame's look came from: fades start on changes */
	bool idle;                    /* the whole filter was skipped (Sharp background, Film look off) */
	gs_texture_t *lut_tex;
	uint32_t lut_n;
	float lut_min[3], lut_max[3];
	gs_stagesurf_t *stage[AP_STAGE_RING];
	uint32_t stage_w, stage_h, detect_n;
	gs_texture_t *mask_tex;
	uint32_t mask_w, mask_h;
	uint8_t *mask_cpu;
	uint64_t mask_seq;
	int ref_cur;
	bool have_refined;
	gs_texture_t *depth_tex;
	uint8_t *depth_cpu;
	uint64_t depth_seq;
	float focus;
	bool have_depth;
	uint32_t src_w, src_h;
	float status_timer;
	char last_status[600];
};

/* ---------------------------------------------------------------- helpers */

static void read_settings(struct ap_settings *s, obs_data_t *data)
{
	s->mode = (int)obs_data_get_int(data, "mode");
	s->quality = (int)obs_data_get_int(data, "quality");
	s->aperture = (int)obs_data_get_int(data, "aperture");
	s->bokeh = (int)obs_data_get_int(data, "bokeh");
	s->softness = (int)obs_data_get_int(data, "softness");
	s->offset = (int)obs_data_get_int(data, "offset");
	s->stability = (int)obs_data_get_int(data, "stability");
	s->show_mask = obs_data_get_bool(data, "show_mask");
	s->depth = obs_data_get_bool(data, "depth");
	s->film = obs_data_get_bool(data, "film");
	s->film_glow = (int)obs_data_get_int(data, "film_glow");
	s->film_warmth = (int)obs_data_get_int(data, "film_warmth");
	s->film_fade = (int)obs_data_get_int(data, "film_fade");
	s->film_grain = (int)obs_data_get_int(data, "film_grain");
	s->film_vignette = (int)obs_data_get_int(data, "film_vignette");
	s->film_stock = (int)obs_data_get_int(data, "film_stock");
	s->film_wrap = (int)obs_data_get_int(data, "film_wrap");
	s->film_subject = (int)obs_data_get_int(data, "film_subject");
	s->film_rolloff = obs_data_get_bool(data, "film_rolloff");
	s->film_fade_time = (float)obs_data_get_double(data, "film_fade_time");
}

/* ---------------------------------------------------------------- own LUT loader */

/* Loader thread: reads and parses the newest asked-for path; repeats if a newer one arrived meanwhile. A 65-point
 * file takes ~10 ms to parse plus the read: too long for the video thread, which is where OBS runs update(). */
static void *lut_loader(void *arg)
{
	struct ap_filter *f = arg;
	for (;;) {
		char path[1024];
		plat_mutex_lock(&f->lut_lock);
		snprintf(path, sizeof(path), "%s", f->lut_want);
		const uint32_t gen = f->lut_want_gen;
		plat_mutex_unlock(&f->lut_lock);

		struct ap_cube cube = {0};
		char status[200], err[128] = "";
		char *text = path[0] ? os_quick_read_utf8_file(path) : NULL;
		const char *name = strrchr(path, '/');
		const char *bs = strrchr(path, '\\');
		name = bs && (!name || bs > name) ? bs : name;
		name = name ? name + 1 : path;
		if (!path[0])
			snprintf(status, sizeof(status), "%s", T("Lut.None"));
		else if (!text)
			snprintf(status, sizeof(status), "%s %s", T("Lut.Unreadable"), name);
		else if (!ap_cube_parse(text, strlen(text), &cube, err, sizeof(err)))
			snprintf(status, sizeof(status), "%s %s: %s", T("Lut.Error"), name, err);
		else
			snprintf(status, sizeof(status), "%s %s (%u\xC2\xB3)", T("Lut.Loaded"),
				 cube.title[0] ? cube.title : name, cube.size);
		bfree(text);

		plat_mutex_lock(&f->lut_lock);
		if (gen == f->lut_want_gen) {
			const bool ok = cube.rgba != NULL;
			ap_lut_slot_put(&f->lut_slot, &cube); /* a failure drops the previous LUT: no colour change */
			snprintf(f->lut_status, sizeof(f->lut_status), "%s", status);
			f->lut_loading = false;
			plat_mutex_unlock(&f->lut_lock);
			if (!ok && path[0])
				blog(LOG_WARNING, "[obs-aperture] %s", status);
			return NULL;
		}
		plat_mutex_unlock(&f->lut_lock); /* a newer path arrived: load that one */
		ap_cube_free(&cube);
	}
}

/* Any thread (update() runs on the video thread). Starts a load when the asked-for path changes. */
static void request_lut(struct ap_filter *f, const char *path)
{
	plat_thread_t old;
	bool join_old = false, start = false;
	plat_mutex_lock(&f->lut_lock);
	if (strcmp(path, f->lut_want) != 0 || (!f->lut_want_gen && path[0])) {
		snprintf(f->lut_want, sizeof(f->lut_want), "%s", path);
		f->lut_want_gen++;
		if (!f->lut_loading) {
			f->lut_loading = start = true;
			join_old = f->lut_thread_set; /* finished: lut_loading was false */
			old = f->lut_thread;
			f->lut_thread_set = false;
		}
	}
	plat_mutex_unlock(&f->lut_lock);
	if (join_old)
		plat_thread_join(old);
	if (!start)
		return;
	plat_thread_t t;
	if (plat_thread_create(&t, lut_loader, f)) {
		plat_mutex_lock(&f->lut_lock);
		f->lut_thread = t;
		f->lut_thread_set = true;
		plat_mutex_unlock(&f->lut_lock);
	} else {
		plat_mutex_lock(&f->lut_lock);
		f->lut_loading = false;
		snprintf(f->lut_status, sizeof(f->lut_status), "%s", T("Lut.Unreadable"));
		plat_mutex_unlock(&f->lut_lock);
	}
}

/* graphics thread */
static void upload_lut(struct ap_filter *f)
{
	struct ap_cube cube;
	if (!plat_mutex_trylock(&f->lut_lock))
		return; /* the loader is handing one over: next frame */
	const enum ap_lut_take take = ap_lut_slot_take(&f->lut_slot, &cube);
	plat_mutex_unlock(&f->lut_lock);
	if (take == AP_LUT_CLEAR) {
		gs_voltexture_destroy(f->lut_tex);
		f->lut_tex = NULL;
		return;
	}
	if (take != AP_LUT_NEW)
		return;
	const uint8_t *data = (const uint8_t *)cube.rgba;
	gs_texture_t *t = gs_voltexture_create(cube.size, cube.size, cube.size, GS_RGBA32F, 1, &data, 0);
	if (t) {
		gs_voltexture_destroy(f->lut_tex);
		f->lut_tex = t;
		f->lut_n = cube.size;
		for (int i = 0; i < 3; i++) {
			f->lut_min[i] = cube.dmin[i];
			f->lut_max[i] = cube.dmax[i];
		}
	} else {
		blog(LOG_WARNING, "[obs-aperture] could not create the %u-point LUT texture", cube.size);
	}
	ap_cube_free(&cube);
}

static bool want_depth(const struct ap_settings *s)
{
	return ap_want_depth(s->mode, s->depth);
}

/* keep_mask: the person engine is unchanged (only depth on/off), so keep showing the last cut-out until the new
 * worker delivers one instead of flashing the unfiltered picture. */
static void reset_mask_state(struct ap_filter *f, bool keep_mask)
{
	f->mask_seq = 0;
	if (!keep_mask)
		f->have_refined = false;
	f->depth_seq = 0;
	f->have_depth = false;
	f->detect_n = 0;
	sched_invalidate(&f->sched);
	sched_drop_readback(&f->sched); /* a staged frame was sized for the previous engine */
}

/* graphics thread */
static void swap_worker(struct ap_filter *f, int kind, bool depth)
{
	struct ap_worker_cfg cfg = {(enum ap_engine_kind)kind, f->data_dir, USE_GPU, depth};
	struct ap_worker *nw = wk_start(&cfg);
	plat_mutex_lock(&f->worker_lock);
	struct ap_worker *old = f->worker;
	const bool keep_mask = ap_swap_keeps_mask(f->worker_kind, kind);
	f->worker = nw;
	f->worker_kind = kind;
	f->worker_depth = depth;
	plat_mutex_unlock(&f->worker_lock);
	wk_stop_async(old); /* never stall the graphics thread on an engine load */
	reset_mask_state(f, keep_mask);
}

static gs_texture_t *run_pass(struct ap_filter *f, gs_texrender_t *tr, uint32_t w, uint32_t h, const char *tech)
{
	gs_texrender_reset(tr);
	if (!gs_texrender_begin(tr, w, h))
		return NULL;
	struct vec4 clear;
	vec4_zero(&clear);
	gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
	gs_ortho(0.0f, (float)w, 0.0f, (float)h, -100.0f, 100.0f);
	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
	while (gs_effect_loop(f->effect, tech))
		gs_draw_sprite(NULL, 0, w, h);
	gs_blend_state_pop();
	gs_texrender_end(tr);
	return gs_texrender_get_texture(tr);
}

static bool capture_target(struct ap_filter *f, obs_source_t *target, obs_source_t *parent, uint32_t w, uint32_t h)
{
	gs_texrender_reset(f->tr_src);
	if (!gs_texrender_begin(f->tr_src, w, h))
		return false;
	struct vec4 clear;
	vec4_zero(&clear);
	gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
	gs_ortho(0.0f, (float)w, 0.0f, (float)h, -100.0f, 100.0f);
	const uint32_t flags = obs_source_get_output_flags(target);
	const bool custom_draw = (flags & OBS_SOURCE_CUSTOM_DRAW) != 0;
	const bool async = (flags & OBS_SOURCE_ASYNC) != 0;
	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
	if (target == parent && !custom_draw && !async)
		obs_source_default_render(target);
	else
		obs_source_video_render(target);
	gs_blend_state_pop();
	gs_texrender_end(f->tr_src);
	return true;
}

static void draw_texture(gs_texture_t *tex, uint32_t w, uint32_t h)
{
	gs_effect_t *def = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	gs_effect_set_texture(gs_effect_get_param_by_name(def, "image"), tex);
	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA); /* output is premultiplied */
	while (gs_effect_loop(def, "Draw"))
		gs_draw_sprite(tex, 0, w, h);
	gs_blend_state_pop();
}

static void set_texel(gs_eparam_t *p, uint32_t w, uint32_t h)
{
	struct vec2 t;
	vec2_set(&t, 1.0f / (float)w, 1.0f / (float)h);
	gs_effect_set_vec2(p, &t);
}

static void detect(struct ap_filter *f, gs_texture_t **lvl, const uint32_t *lw, const uint32_t *lh)
{
	uint32_t dw, dh;
	eng_input_size(wk_active_kind(f->worker), &dw, &dh);
	const int li = sched_pick_level(lw, lh, LEVELS, dw, dh);
	gs_effect_set_texture(f->p_image, lvl[li]);
	set_texel(f->p_texel, lw[li], lh[li]);
	gs_texture_t *det = run_pass(f, f->tr_det, dw, dh, "Downscale");
	if (!det)
		return;

	if (f->stage_w != dw || f->stage_h != dh) {
		sched_drop_readback(&f->sched); /* the pending frame's surface is about to go */
		for (int i = 0; i < AP_STAGE_RING; i++) {
			gs_stagesurface_destroy(f->stage[i]);
			f->stage[i] = gs_stagesurface_create(dw, dh, GS_RGBA);
		}
		f->stage_w = dw;
		f->stage_h = dh;
		f->detect_n = 0;
	}
	const uint32_t ws = sched_stage_slot(&f->sched);
	if (!f->stage[ws])
		return;
	gs_stage_texture(f->stage[ws], det);
	sched_staged(&f->sched, f->detect_n); /* read back at the next render (submit_staged) */
	f->detect_n++;
}

/* Hand the frame staged during the previous render to the detector. A video frame later the GPU copy
 * is done, so mapping does not stall, and the cut-out is only one camera frame behind. */
static void submit_staged(struct ap_filter *f)
{
	uint32_t slot, id;
	if (!sched_take_readback(&f->sched, &slot, &id) || !f->stage[slot])
		return;
	uint8_t *data = NULL;
	uint32_t linesize = 0;
	if (gs_stagesurface_map(f->stage[slot], &data, &linesize)) {
		wk_submit(f->worker, data, f->stage_w, f->stage_h, linesize, id);
		gs_stagesurface_unmap(f->stage[slot]);
	}
}

static void upload_and_refine(struct ap_filter *f, uint32_t mw, uint32_t mh)
{
	if (!f->mask_tex || f->mask_w != mw || f->mask_h != mh) {
		gs_texture_destroy(f->mask_tex);
		f->mask_tex = gs_texture_create(mw, mh, GS_R8, 1, NULL, GS_DYNAMIC);
		f->mask_w = mw;
		f->mask_h = mh;
		f->have_refined = false;
		if (!f->mask_tex)
			return;
	}
	gs_texture_set_image(f->mask_tex, f->mask_cpu, mw, false);
	const int next = f->ref_cur ^ 1;
	gs_effect_set_texture(f->p_mask_new, f->mask_tex);
	gs_effect_set_texture(f->p_mask_prev,
			      f->have_refined ? gs_texrender_get_texture(f->tr_ref[f->ref_cur]) : f->mask_tex);
	gs_effect_set_float(f->p_stability,
			    ap_refine_stability(f->cur.stability, wk_active_kind(f->worker) == AP_ENGINE_HQ));
	if (run_pass(f, f->tr_ref[next], mw, mh, "MaskRefine")) {
		f->ref_cur = next;
		f->have_refined = true;
	}
}

/* Film glow chain: prefilter at 1/4 res (person excluded), then each Gaussian at its own level.
 * out: [0] prefilter, [1..4] bloom small, halation, bloom mid, bloom wide. false if any pass failed. */
static bool run_glow(struct ap_filter *f, gs_texture_t *quarter, uint32_t qw, uint32_t qh, gs_texture_t *person,
		     const struct ap_film_uniforms *fu, gs_texture_t **out)
{
	gs_effect_set_texture(f->p_image, quarter);
	gs_effect_set_texture(f->p_mask, person);
	gs_effect_set_float(f->p_bloom_thr, fu->bloom_thr);
	gs_effect_set_float(f->p_hal_thr, fu->hal_thr);
	gs_texture_t *p4 = run_pass(f, f->tr_glow_p, qw, qh, "GlowPrefilter");
	if (!p4)
		return false;
	out[0] = p4;

	const uint32_t w8 = qw / 2 ? qw / 2 : 1, h8 = qh / 2 ? qh / 2 : 1;
	const uint32_t w16 = w8 / 2 ? w8 / 2 : 1, h16 = h8 / 2 ? h8 / 2 : 1;
	const uint32_t w32 = w16 / 2 ? w16 / 2 : 1, h32 = h16 / 2 ? h16 / 2 : 1;
	gs_effect_set_texture(f->p_image, p4);
	set_texel(f->p_texel, qw, qh);
	gs_texture_t *p8 = run_pass(f, f->tr_glow_8, w8, h8, "Downscale");
	if (!p8)
		return false;
	gs_effect_set_texture(f->p_image, p8);
	set_texel(f->p_texel, w8, h8);
	gs_texture_t *p16 = run_pass(f, f->tr_glow_16, w16, h16, "Downscale");
	if (!p16)
		return false;
	gs_effect_set_texture(f->p_image, p16);
	set_texel(f->p_texel, w16, h16);
	gs_texture_t *p32 = run_pass(f, f->tr_glow_32, w32, h32, "Downscale");
	if (!p32)
		return false;

	for (int i = 0; i < GLOW_BLURS; i++) {
		const int ds = fu->glow_ds[i];
		gs_texture_t *lv = ds == 32 ? p32 : (ds == 16 ? p16 : (ds == 8 ? p8 : p4));
		const uint32_t bw = ds == 32 ? w32 : (ds == 16 ? w16 : (ds == 8 ? w8 : qw));
		const uint32_t bh = ds == 32 ? h32 : (ds == 16 ? h16 : (ds == 8 ? h8 : qh));
		const float sig = fu->sigma_px[i] / (float)ds;
		struct vec2 dir;

		vec2_set(&dir, 1.0f, 0.0f);
		gs_effect_set_texture(f->p_image, lv);
		set_texel(f->p_texel, bw, bh);
		gs_effect_set_vec2(f->p_blur_dir, &dir);
		gs_effect_set_float(f->p_sigma, sig);
		gs_texture_t *x = run_pass(f, f->tr_glow_x[i], bw, bh, "GlowBlur");
		if (!x)
			return false;

		vec2_set(&dir, 0.0f, 1.0f);
		gs_effect_set_texture(f->p_image, x);
		set_texel(f->p_texel, bw, bh);
		gs_effect_set_vec2(f->p_blur_dir, &dir);
		gs_effect_set_float(f->p_sigma, sig);
		gs_texture_t *y = run_pass(f, f->tr_glow[i], bw, bh, "GlowBlur");
		if (!y)
			return false;
		out[1 + i] = y;
	}
	return true;
}

/* Light-wrap texture: room colour (linear) * room weight at 1/4 res, blurred at its own level. NULL if a pass failed. */
static gs_texture_t *run_wrap(struct ap_filter *f, gs_texture_t *quarter, uint32_t qw, uint32_t qh,
			      gs_texture_t *person, const struct ap_film_uniforms *fu)
{
	gs_effect_set_texture(f->p_image, quarter);
	gs_effect_set_texture(f->p_mask, person);
	gs_texture_t *lv = run_pass(f, f->tr_wrap_p, qw, qh, "WrapPrefilter");
	uint32_t bw = qw, bh = qh;
	gs_texrender_t *const down[3] = {f->tr_wrap_8, f->tr_wrap_16, f->tr_wrap_32};
	for (int ds = 4, i = 0; lv && ds < fu->wrap_ds && i < 3; ds *= 2, i++) {
		gs_effect_set_texture(f->p_image, lv);
		set_texel(f->p_texel, bw, bh);
		bw = bw / 2 ? bw / 2 : 1;
		bh = bh / 2 ? bh / 2 : 1;
		lv = run_pass(f, down[i], bw, bh, "Downscale");
	}
	if (!lv)
		return NULL;
	const float sig = fu->wrap_sigma_px / (float)fu->wrap_ds;
	struct vec2 dir;
	vec2_set(&dir, 1.0f, 0.0f);
	gs_effect_set_texture(f->p_image, lv);
	set_texel(f->p_texel, bw, bh);
	gs_effect_set_vec2(f->p_blur_dir, &dir);
	gs_effect_set_float(f->p_sigma, sig);
	gs_texture_t *x = run_pass(f, f->tr_wrap_x, bw, bh, "GlowBlur");
	if (!x)
		return NULL;
	vec2_set(&dir, 0.0f, 1.0f);
	gs_effect_set_texture(f->p_image, x);
	set_texel(f->p_texel, bw, bh);
	gs_effect_set_vec2(f->p_blur_dir, &dir);
	gs_effect_set_float(f->p_sigma, sig);
	return run_pass(f, f->tr_wrap, bw, bh, "GlowBlur");
}

/* The film look this frame: the settings' target, faded by Fade time when Film look, the stock or roll-off change. */
static void film_look(struct ap_filter *f, uint32_t w, uint64_t now_ns, struct ap_film_uniforms *fu)
{
	const struct ap_settings *c = &f->cur;
	const struct ap_film_settings fs = {c->film_glow,  c->film_warmth, c->film_fade,    c->film_grain, c->film_vignette,
					    c->film_stock, c->film_wrap,   c->film_rolloff, c->film, c->film_subject};
	ap_film_params(&fs, w, fu);
	const struct ap_settings *p = &f->anim_prev;
	const bool animate = p->film != c->film || p->film_stock != c->film_stock || p->film_rolloff != c->film_rolloff;
	ap_film_anim_set(&f->anim, &fu->look, animate, c->film_fade_time, now_ns);
	ap_film_anim_get(&f->anim, now_ns, &fu->look);
	f->anim_prev = *c;
	if (!f->lut_tex)
		fu->look.lut = 0.0f; /* no LUT loaded (yet): neutral colour */
}

/* ---------------------------------------------------------------- callbacks */

static const char *ap_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return T("Aperture");
}

static void ap_update(void *data, obs_data_t *settings)
{
	struct ap_filter *f = data;
	struct ap_settings s;
	read_settings(&s, settings);
	plat_mutex_lock(&f->settings_lock);
	f->settings = s;
	plat_mutex_unlock(&f->settings_lock);
	if (s.film_stock == AP_FILM_STOCK_LUT)
		request_lut(f, obs_data_get_string(settings, "film_lut"));
}

/* Hotkey pair "Film look on" / "Film look off" (OBS Settings -> Hotkeys, under the filter's name). */
static bool set_film(struct ap_filter *f, bool on)
{
	plat_mutex_lock(&f->settings_lock);
	const bool cur = f->settings.film;
	plat_mutex_unlock(&f->settings_lock);
	if (cur == on)
		return false;
	obs_data_t *d = obs_data_create();
	obs_data_set_bool(d, "film", on);
	obs_source_update(f->context, d); /* OBS applies it on the video thread; Fade time fades it */
	obs_data_release(d);
	return true;
}

static bool hotkey_film_on(void *data, obs_hotkey_pair_id id, obs_hotkey_t *hotkey, bool pressed)
{
	UNUSED_PARAMETER(id);
	UNUSED_PARAMETER(hotkey);
	return pressed && set_film(data, true);
}

static bool hotkey_film_off(void *data, obs_hotkey_pair_id id, obs_hotkey_t *hotkey, bool pressed)
{
	UNUSED_PARAMETER(id);
	UNUSED_PARAMETER(hotkey);
	return pressed && set_film(data, false);
}

static void ap_destroy(void *data);

static void *ap_create(obs_data_t *settings, obs_source_t *source)
{
	struct ap_filter *f = bzalloc(sizeof(*f));
	char err[512] = "";
	f->context = source;
	plat_mutex_init(&f->settings_lock);
	plat_mutex_init(&f->worker_lock);
	plat_mutex_init(&f->lut_lock);
	atomic_init(&f->new_frame, false);
	sched_init(&f->sched);

	const char *rel = obs_get_module_data_path(obs_current_module());
	char *abs = rel ? os_get_abs_path_ptr(rel) : NULL;
	snprintf(f->data_dir, sizeof(f->data_dir), "%s", abs ? abs : (rel ? rel : "."));
	bfree(abs);

	char runtime_dir[1100];
	snprintf(runtime_dir, sizeof(runtime_dir), "%s/runtime", f->data_dir);
	f->runtime_ok = eng_runtime_load(runtime_dir, err, sizeof(err));
	if (!f->runtime_ok) {
		snprintf(f->init_error, sizeof(f->init_error), "ONNX Runtime: %s", err);
		blog(LOG_ERROR, "[obs-aperture] %s", f->init_error);
	}

	char *effect_path = obs_module_file("effects/aperture.effect");
	char *effect_errors = NULL;
	obs_enter_graphics();
	if (effect_path)
		f->effect = gs_effect_create_from_file(effect_path, &effect_errors);
	if (f->effect) {
		f->p_image = gs_effect_get_param_by_name(f->effect, "image");
		f->p_mask = gs_effect_get_param_by_name(f->effect, "mask");
		f->p_mask_new = gs_effect_get_param_by_name(f->effect, "mask_new");
		f->p_mask_prev = gs_effect_get_param_by_name(f->effect, "mask_prev");
		f->p_blurred = gs_effect_get_param_by_name(f->effect, "blurred");
		f->p_texel = gs_effect_get_param_by_name(f->effect, "texel");
		f->p_mask_texel = gs_effect_get_param_by_name(f->effect, "mask_texel");
		f->p_stability = gs_effect_get_param_by_name(f->effect, "stability");
		f->p_radius = gs_effect_get_param_by_name(f->effect, "radius");
		f->p_taps = gs_effect_get_param_by_name(f->effect, "taps");
		f->p_highlight = gs_effect_get_param_by_name(f->effect, "highlight");
		f->p_softness = gs_effect_get_param_by_name(f->effect, "softness");
		f->p_offset = gs_effect_get_param_by_name(f->effect, "offset");
		f->p_mode = gs_effect_get_param_by_name(f->effect, "mode");
		f->p_blurred_mid = gs_effect_get_param_by_name(f->effect, "blurred_mid");
		f->p_depth = gs_effect_get_param_by_name(f->effect, "depth");
		f->p_focus = gs_effect_get_param_by_name(f->effect, "focus");
		f->p_depth_on = gs_effect_get_param_by_name(f->effect, "depth_on");
		f->p_matte = gs_effect_get_param_by_name(f->effect, "matte");
		f->p_gate = gs_effect_get_param_by_name(f->effect, "gate");
		f->p_bloom_thr = gs_effect_get_param_by_name(f->effect, "bloom_thr");
		f->p_hal_thr = gs_effect_get_param_by_name(f->effect, "hal_thr");
		f->p_blur_dir = gs_effect_get_param_by_name(f->effect, "blur_dir");
		f->p_sigma = gs_effect_get_param_by_name(f->effect, "sigma");
		f->p_glow_p = gs_effect_get_param_by_name(f->effect, "glow_p");
		f->p_glow_s = gs_effect_get_param_by_name(f->effect, "glow_s");
		f->p_glow_h = gs_effect_get_param_by_name(f->effect, "glow_h");
		f->p_glow_m = gs_effect_get_param_by_name(f->effect, "glow_m");
		f->p_glow_w = gs_effect_get_param_by_name(f->effect, "glow_w");
		f->p_film_on = gs_effect_get_param_by_name(f->effect, "film_on");
		f->p_film_wb = gs_effect_get_param_by_name(f->effect, "film_wb");
		f->p_film_shadow = gs_effect_get_param_by_name(f->effect, "film_shadow");
		f->p_film_black = gs_effect_get_param_by_name(f->effect, "film_black");
		f->p_film_sat = gs_effect_get_param_by_name(f->effect, "film_sat");
		f->p_film_white = gs_effect_get_param_by_name(f->effect, "film_white");
		f->p_film_vignette = gs_effect_get_param_by_name(f->effect, "film_vignette");
		f->p_film_grain = gs_effect_get_param_by_name(f->effect, "film_grain");
		f->p_grain_cell = gs_effect_get_param_by_name(f->effect, "grain_cell");
		f->p_film_seed = gs_effect_get_param_by_name(f->effect, "film_seed");
		f->p_film_bloom = gs_effect_get_param_by_name(f->effect, "film_bloom");
		f->p_film_halation = gs_effect_get_param_by_name(f->effect, "film_halation");
		f->p_frame_size = gs_effect_get_param_by_name(f->effect, "frame_size");
		f->p_film_hi = gs_effect_get_param_by_name(f->effect, "film_hi");
		f->p_film_contrast = gs_effect_get_param_by_name(f->effect, "film_contrast");
		f->p_film_tint = gs_effect_get_param_by_name(f->effect, "film_tint");
		f->p_film_rolloff = gs_effect_get_param_by_name(f->effect, "film_rolloff");
		f->p_film_lut = gs_effect_get_param_by_name(f->effect, "film_lut");
		f->p_lut_min = gs_effect_get_param_by_name(f->effect, "lut_min");
		f->p_lut_max = gs_effect_get_param_by_name(f->effect, "lut_max");
		f->p_lut_n = gs_effect_get_param_by_name(f->effect, "lut_n");
		f->p_film_wrap = gs_effect_get_param_by_name(f->effect, "film_wrap");
		f->p_film_mix = gs_effect_get_param_by_name(f->effect, "film_mix");
		f->p_wrap_tex = gs_effect_get_param_by_name(f->effect, "wrap_tex");
		f->p_film_lut_tex = gs_effect_get_param_by_name(f->effect, "film_lut_tex");
		f->p_film_subject = gs_effect_get_param_by_name(f->effect, "film_subject");
	}
	f->tr_src = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	for (int i = 1; i < LEVELS; i++)
		f->tr_level[i] = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	f->tr_det = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	f->tr_ref[0] = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	f->tr_ref[1] = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	f->tr_blur = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	f->tr_blur_mid = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	f->tr_sharp = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	f->tr_cache = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	/* linear-light glow: 16-bit float so the soft falloff does not band in a dark room */
	f->tr_glow_p = gs_texrender_create(GS_RGBA16F, GS_ZS_NONE);
	f->tr_glow_8 = gs_texrender_create(GS_RGBA16F, GS_ZS_NONE);
	f->tr_glow_16 = gs_texrender_create(GS_RGBA16F, GS_ZS_NONE);
	f->tr_glow_32 = gs_texrender_create(GS_RGBA16F, GS_ZS_NONE);
	for (int i = 0; i < GLOW_BLURS; i++) {
		f->tr_glow_x[i] = gs_texrender_create(GS_RGBA16F, GS_ZS_NONE);
		f->tr_glow[i] = gs_texrender_create(GS_RGBA16F, GS_ZS_NONE);
	}
	f->tr_wrap_p = gs_texrender_create(GS_RGBA16F, GS_ZS_NONE);
	f->tr_wrap_8 = gs_texrender_create(GS_RGBA16F, GS_ZS_NONE);
	f->tr_wrap_16 = gs_texrender_create(GS_RGBA16F, GS_ZS_NONE);
	f->tr_wrap_32 = gs_texrender_create(GS_RGBA16F, GS_ZS_NONE);
	f->tr_wrap_x = gs_texrender_create(GS_RGBA16F, GS_ZS_NONE);
	f->tr_wrap = gs_texrender_create(GS_RGBA16F, GS_ZS_NONE);
	obs_leave_graphics();
	if (!f->effect) {
		snprintf(f->init_error, sizeof(f->init_error), "could not load effects/aperture.effect: %s",
			 effect_errors ? effect_errors : "file missing");
		blog(LOG_ERROR, "[obs-aperture] %s", f->init_error);
	}
	bfree(effect_path);
	bfree(effect_errors);

	f->mask_cpu = bmalloc(MASK_CAP);
	f->depth_cpu = bmalloc(DEPTH_CAP);
	ap_update(f, settings);
	f->cur = f->settings;
	f->hotkey = obs_hotkey_pair_register_source(source, "aperture.film_on", T("Hotkey.FilmOn"), "aperture.film_off",
						    T("Hotkey.FilmOff"), hotkey_film_on, hotkey_film_off, f, f);
	if (f->runtime_ok) {
		struct ap_worker_cfg cfg = {(enum ap_engine_kind)f->cur.quality, f->data_dir, USE_GPU, want_depth(&f->cur)};
		f->worker = wk_start(&cfg);
		f->worker_kind = f->cur.quality;
		f->worker_depth = want_depth(&f->cur);
	}
	return f;
}

static void ap_destroy(void *data)
{
	struct ap_filter *f = data;
	obs_hotkey_pair_unregister(f->hotkey);
	plat_mutex_lock(&f->lut_lock);
	const bool join_lut = f->lut_thread_set;
	plat_thread_t lut_thread = f->lut_thread;
	f->lut_thread_set = false;
	plat_mutex_unlock(&f->lut_lock);
	if (join_lut)
		plat_thread_join(lut_thread); /* a load in progress finishes in well under a second */
	plat_mutex_lock(&f->worker_lock);
	struct ap_worker *w = f->worker;
	f->worker = NULL;
	plat_mutex_unlock(&f->worker_lock);
	wk_stop(w);

	obs_enter_graphics();
	gs_effect_destroy(f->effect);
	gs_texrender_destroy(f->tr_src);
	for (int i = 1; i < LEVELS; i++)
		gs_texrender_destroy(f->tr_level[i]);
	gs_texrender_destroy(f->tr_det);
	gs_texrender_destroy(f->tr_ref[0]);
	gs_texrender_destroy(f->tr_ref[1]);
	gs_texrender_destroy(f->tr_blur);
	gs_texrender_destroy(f->tr_blur_mid);
	gs_texrender_destroy(f->tr_sharp);
	gs_texrender_destroy(f->tr_cache);
	gs_texrender_destroy(f->tr_glow_p);
	gs_texrender_destroy(f->tr_glow_8);
	gs_texrender_destroy(f->tr_glow_16);
	gs_texrender_destroy(f->tr_glow_32);
	for (int i = 0; i < GLOW_BLURS; i++) {
		gs_texrender_destroy(f->tr_glow_x[i]);
		gs_texrender_destroy(f->tr_glow[i]);
	}
	gs_texrender_destroy(f->tr_wrap_p);
	gs_texrender_destroy(f->tr_wrap_8);
	gs_texrender_destroy(f->tr_wrap_16);
	gs_texrender_destroy(f->tr_wrap_32);
	gs_texrender_destroy(f->tr_wrap_x);
	gs_texrender_destroy(f->tr_wrap);
	gs_voltexture_destroy(f->lut_tex);
	for (int i = 0; i < AP_STAGE_RING; i++)
		gs_stagesurface_destroy(f->stage[i]);
	gs_texture_destroy(f->mask_tex);
	gs_texture_destroy(f->depth_tex);
	obs_leave_graphics();

	if (f->runtime_ok) {
		/* workers stopped asynchronously (quality switches) may still hold ONNX Runtime objects */
		wk_wait_all_stopped(5000);
		eng_runtime_release();
	}
	bfree(f->mask_cpu);
	bfree(f->depth_cpu);
	ap_lut_slot_free(&f->lut_slot);
	plat_mutex_destroy(&f->lut_lock);
	plat_mutex_destroy(&f->worker_lock);
	plat_mutex_destroy(&f->settings_lock);
	bfree(f);
}

static void ap_defaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, "mode", 0);
	obs_data_set_default_int(settings, "quality", 0);
	obs_data_set_default_int(settings, "aperture", 3);
	obs_data_set_default_int(settings, "bokeh", 40);
	obs_data_set_default_int(settings, "softness", 30);
	obs_data_set_default_int(settings, "offset", 0);
	obs_data_set_default_int(settings, "stability", 50);
	obs_data_set_default_bool(settings, "show_mask", false);
	obs_data_set_default_bool(settings, "depth", true);
	obs_data_set_default_bool(settings, "film", false);
	obs_data_set_default_int(settings, "film_glow", 50);
	obs_data_set_default_int(settings, "film_warmth", 50);
	obs_data_set_default_int(settings, "film_fade", 50);
	obs_data_set_default_int(settings, "film_grain", 50);
	obs_data_set_default_int(settings, "film_vignette", 50);
	obs_data_set_default_int(settings, "film_stock", 0);
	obs_data_set_default_string(settings, "film_lut", "");
	obs_data_set_default_bool(settings, "film_rolloff", false);
	obs_data_set_default_int(settings, "film_wrap", 0);
	obs_data_set_default_int(settings, "film_subject", 0);
	obs_data_set_default_double(settings, "film_fade_time", 0.0);
}

static const char *const k_film_sliders[] = {"film_glow", "film_warmth", "film_fade", "film_grain", "film_vignette"};

/* Only Mode rebuilds the panel. The Film look group is a checkable group (settings key "film", as v0.2's checkbox),
 * so ticking it, or changing anything inside it, never rebuilds the panel (no jump back to the top). */
static bool visibility_modified(obs_properties_t *props, obs_property_t *p, obs_data_t *settings)
{
	UNUSED_PARAMETER(p);
	const int mode = (int)obs_data_get_int(settings, "mode");
	const bool blur = mode == MODE_BLUR;
	obs_property_set_visible(obs_properties_get(props, "aperture"), blur);
	obs_property_set_visible(obs_properties_get(props, "bokeh"), blur);
	obs_property_set_visible(obs_properties_get(props, "depth"), mode != MODE_SHARP);
	obs_property_set_visible(obs_properties_get(props, "film"), mode != MODE_REMOVE);
	return true;
}

static obs_properties_t *ap_properties(void *data)
{
	struct ap_filter *f = data;
	obs_properties_t *props = obs_properties_create();
	obs_property_t *p;

	p = obs_properties_add_list(props, "mode", T("Mode"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, T("Mode.Blur"), 0);
	obs_property_list_add_int(p, T("Mode.Remove"), MODE_REMOVE);
	obs_property_list_add_int(p, T("Mode.Sharp"), MODE_SHARP);
	obs_property_set_modified_callback(p, visibility_modified);

	p = obs_properties_add_list(props, "quality", T("Quality"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, T("Quality.Fast"), 0);
	obs_property_list_add_int(p, T("Quality.HQ"), 1);

	obs_properties_add_bool(props, "depth", T("Depth"));

	p = obs_properties_add_list(props, "aperture", T("Fstop"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	for (int i = 0; i < ap_fstop_count(); i++) {
		char label[16];
		snprintf(label, sizeof(label), "f/%g", (double)ap_fstop(i));
		obs_property_list_add_int(p, label, i);
	}

	p = obs_properties_add_int_slider(props, "bokeh", T("Bokeh"), 0, 100, 1);
	obs_property_int_set_suffix(p, "%");
	p = obs_properties_add_int_slider(props, "softness", T("Softness"), 0, 100, 1);
	obs_property_int_set_suffix(p, "%");
	obs_properties_add_int_slider(props, "offset", T("Offset"), -10, 10, 1);
	p = obs_properties_add_int_slider(props, "stability", T("Stability"), 0, 100, 1);
	obs_property_int_set_suffix(p, "%");
	obs_property_set_long_description(p, T("Stability.Tip"));
	obs_properties_add_bool(props, "show_mask", T("ShowMask"));

	obs_properties_t *fp = obs_properties_create();
	p = obs_properties_add_list(fp, "film_stock", T("FilmStock"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	for (int i = 0; i <= AP_FILM_STOCK_LUT; i++) {
		char key[48];
		snprintf(key, sizeof(key), "FilmStock.%s", ap_film_stock_key(i));
		obs_property_list_add_int(p, T(key), i);
	}
	p = obs_properties_add_path(fp, "film_lut", T("FilmLut"), OBS_PATH_FILE, T("FilmLut.Filter"), NULL);
	obs_property_set_long_description(p, T("FilmLut.Tip"));
	static const char *const film_labels[] = {"FilmGlow", "FilmWarmth", "FilmFade", "FilmGrain", "FilmVignette"};
	for (size_t i = 0; i < sizeof(k_film_sliders) / sizeof(k_film_sliders[0]); i++) {
		p = obs_properties_add_int_slider(fp, k_film_sliders[i], T(film_labels[i]), 0, 100, 1);
		obs_property_int_set_suffix(p, "%");
	}
	obs_property_set_long_description(obs_properties_get(fp, "film_warmth"), T("FilmWarmth.Tip"));
	obs_property_set_long_description(obs_properties_get(fp, "film_grain"), T("FilmGrain.Tip"));
	p = obs_properties_add_int_slider(fp, "film_subject", T("FilmSubject"), 0, 100, 1);
	obs_property_int_set_suffix(p, "%");
	obs_property_set_long_description(p, T("FilmSubject.Tip"));
	p = obs_properties_add_bool(fp, "film_rolloff", T("FilmRolloff"));
	obs_property_set_long_description(p, T("FilmRolloff.Tip"));
	p = obs_properties_add_int_slider(fp, "film_wrap", T("FilmWrap"), 0, 100, 1);
	obs_property_int_set_suffix(p, "%");
	obs_property_set_long_description(p, T("FilmWrap.Tip"));
	p = obs_properties_add_float_slider(fp, "film_fade_time", T("FilmFadeTime"), 0.0, 3.0, 0.1);
	obs_property_float_set_suffix(p, " s");
	obs_property_set_long_description(p, T("FilmFadeTime.Tip"));
	obs_properties_add_group(props, "film", T("Film"), OBS_GROUP_CHECKABLE, fp);

	char status[700];
	if (f && f->init_error[0]) {
		snprintf(status, sizeof(status), "Error: %s", f->init_error);
	} else {
		status[0] = '\0';
		if (f) {
			plat_mutex_lock(&f->worker_lock);
			if (f->worker)
				wk_status(f->worker, status, sizeof(status));
			plat_mutex_unlock(&f->worker_lock);
		}
	}
	char lut[260] = "";
	if (f) {
		plat_mutex_lock(&f->settings_lock);
		const bool lut_on = f->settings.film && f->settings.film_stock == AP_FILM_STOCK_LUT;
		plat_mutex_unlock(&f->settings_lock);
		if (lut_on) {
			plat_mutex_lock(&f->lut_lock);
			snprintf(lut, sizeof(lut), "\n%s",
				 f->lut_want[0] ? (f->lut_loading ? T("Lut.Loading") : f->lut_status) : T("Lut.None"));
			plat_mutex_unlock(&f->lut_lock);
		}
	}
	char text[1200];
	snprintf(text, sizeof(text), "%s: %s%s\n%s", T("Status"), status[0] ? status : "-", lut, T("StatusClosed"));
	p = obs_properties_add_text(props, "status", text, OBS_TEXT_INFO);
	if (strncmp(status, "Error", 5) == 0 || strstr(status, "unavailable"))
		obs_property_text_set_info_type(p, OBS_TEXT_INFO_WARNING);
	return props;
}

static struct obs_source_frame *ap_filter_video(void *data, struct obs_source_frame *frame)
{
	struct ap_filter *f = data;
	atomic_store(&f->new_frame, true);
	return frame;
}

static void ap_tick(void *data, float seconds)
{
	struct ap_filter *f = data;
	plat_mutex_lock(&f->settings_lock);
	f->cur = f->settings;
	plat_mutex_unlock(&f->settings_lock);
	if (!f->runtime_ok)
		return;
	if (f->cur.quality != f->worker_kind || want_depth(&f->cur) != f->worker_depth)
		swap_worker(f, f->cur.quality, want_depth(&f->cur));

	f->status_timer += seconds;
	if (f->status_timer >= STATUS_LOG_INTERVAL && f->worker) {
		char status[600];
		f->status_timer = 0.0f;
		wk_status(f->worker, status, sizeof(status));
		/* log engine changes and errors, not every timing update */
		const char *dot = strstr(status, " \xC2\xB7 ");
		size_t key = dot ? (size_t)(dot - status) : strlen(status);
		if (strncmp(status, f->last_status, key) != 0 || f->last_status[key] != '\0') {
			blog(LOG_INFO, "[obs-aperture] '%s': %s", obs_source_get_name(f->context), status);
			snprintf(f->last_status, sizeof(f->last_status), "%.*s", (int)key, status);
		}
	}
}

static void ap_render(void *data, gs_effect_t *unused)
{
	UNUSED_PARAMETER(unused);
	struct ap_filter *f = data;
	obs_source_t *target = obs_filter_get_target(f->context);
	obs_source_t *parent = obs_filter_get_parent(f->context);
	if (!f->effect || !f->runtime_ok || !f->worker || !target || !parent) {
		obs_source_skip_video_filter(f->context);
		return;
	}
	const uint32_t w = obs_source_get_base_width(target);
	const uint32_t h = obs_source_get_base_height(target);
	if (!w || !h) {
		obs_source_skip_video_filter(f->context);
		return;
	}

	const uint64_t frame_time = obs_get_video_frame_time();
	upload_lut(f);
	struct ap_film_uniforms fu;
	film_look(f, w, frame_time, &fu);
	if (ap_film_skip_filter(f->cur.mode, f->cur.show_mask, fu.look.mix)) {
		f->idle = true; /* Sharp background with Film look off: nothing to change, no detection */
		obs_source_skip_video_filter(f->context);
		return;
	}
	if (f->idle) {
		/* the last cut-out is stale: wait for a newer one (mask_seq is kept, so only a newer mask is taken) */
		f->idle = false;
		wk_skip_published(f->worker, &f->mask_seq, &f->depth_seq); /* incl. the frame in flight when we went idle */
		f->have_refined = false;
		f->have_depth = false;
		sched_invalidate(&f->sched);
		sched_drop_readback(&f->sched);
	}
	if (sched_use_cache(&f->sched, frame_time, w, h)) {
		draw_texture(gs_texrender_get_texture(f->tr_cache), w, h);
		return;
	}

	if (w != f->src_w || h != f->src_h) {
		if (f->src_w)
			swap_worker(f, f->worker_kind, f->worker_depth); /* new resolution: fresh recurrent state */
		f->src_w = w;
		f->src_h = h;
	}
	if (!capture_target(f, target, parent, w, h)) {
		obs_source_skip_video_filter(f->context);
		return;
	}

	uint32_t lw[LEVELS], lh[LEVELS];
	gs_texture_t *lvl[LEVELS];
	sched_level_sizes(w, h, lw, lh, LEVELS);
	lvl[0] = gs_texrender_get_texture(f->tr_src);
	for (int i = 1; i < LEVELS; i++) {
		gs_effect_set_texture(f->p_image, lvl[i - 1]);
		set_texel(f->p_texel, lw[i - 1], lh[i - 1]);
		lvl[i] = run_pass(f, f->tr_level[i], lw[i], lh[i], "Downscale");
		if (!lvl[i]) {
			draw_texture(lvl[0], w, h);
			return;
		}
	}

	const bool async = (obs_source_get_output_flags(parent) & OBS_SOURCE_ASYNC) != 0;
	const bool new_frame = atomic_exchange(&f->new_frame, false);
	submit_staged(f); /* before staging a new one */
	if (sched_should_detect(&f->sched, async, new_frame, os_gettime_ns()))
		detect(f, lvl, lw, lh);

	uint32_t mw = 0, mh = 0;
	if (wk_fetch_mask(f->worker, &f->mask_seq, f->mask_cpu, MASK_CAP, &mw, &mh))
		upload_and_refine(f, mw, mh);
	if (!f->have_refined) {
		draw_texture(lvl[0], w, h); /* no mask yet: show the picture unchanged */
		return;
	}
	gs_texture_t *refined = gs_texrender_get_texture(f->tr_ref[f->ref_cur]);

	/* depth: what stays sharp comes from distance to the subject; the mask only keeps the outline crisp */
	uint32_t dw = 0, dh = 0;
	float focus = f->focus;
	if (want_depth(&f->cur) && wk_fetch_depth(f->worker, &f->depth_seq, f->depth_cpu, DEPTH_CAP, &dw, &dh, &focus)) {
		if (!f->depth_tex)
			f->depth_tex = gs_texture_create(dw, dh, GS_R8, 1, NULL, GS_DYNAMIC);
		if (f->depth_tex) {
			gs_texture_set_image(f->depth_tex, f->depth_cpu, dw, false);
			f->focus = focus;
			f->have_depth = true;
		}
	}
	const bool depth_active = want_depth(&f->cur) && f->have_depth;
	/* High Quality returns a real alpha matte (keep hair detail); Fast returns a probability (feather, gate) */
	const bool matte = wk_active_kind(f->worker) == AP_ENGINE_HQ;
	gs_texture_t *sharp = refined;
	if (depth_active) {
		gs_effect_set_texture(f->p_mask, refined);
		gs_effect_set_texture(f->p_depth, f->depth_tex);
		gs_effect_set_float(f->p_focus, f->focus);
		gs_effect_set_float(f->p_gate, matte ? 0.0f : 1.0f);
		gs_texture_t *t = run_pass(f, f->tr_sharp, f->mask_w, f->mask_h, "Sharpness");
		if (t)
			sharp = t;
	}

	gs_texture_t *bg = lvl[0], *bg_mid = lvl[0];
	if (f->cur.mode == MODE_BLUR && !f->cur.show_mask) {
		const float radius_full = ap_blur_radius_px(ap_fstop(f->cur.aperture), h);
		const int nblur = depth_active ? 2 : 1;
		for (int k = 0; k < nblur; k++) {
			const float radius = k == 0 ? radius_full : radius_full / 3.0f;
			const int ds = ap_blur_downscale(radius);
			const int li = ds == 16 ? 4 : (ds == 8 ? 3 : 2); /* level index = log2(ds) */
			const float radius_work = radius / (float)ds;
			gs_effect_set_texture(f->p_image, lvl[li]);
			gs_effect_set_texture(f->p_mask, sharp);
			set_texel(f->p_texel, lw[li], lh[li]);
			gs_effect_set_float(f->p_radius, radius_work);
			gs_effect_set_float(f->p_taps, (float)ap_tap_count(radius_work));
			gs_effect_set_float(f->p_highlight, (float)f->cur.bokeh / 100.0f);
			gs_texture_t *b = run_pass(f, k == 0 ? f->tr_blur : f->tr_blur_mid, lw[li], lh[li], "LensBlur");
			if (b && k == 0)
				bg = bg_mid = b;
			else if (b)
				bg_mid = b;
		}
	}

	/* film look on the room: glow chain from the 1/4 level, person excluded by the refined cut-out. Glow at 0 and
	 * light wrap at 0 skip their passes (the shader does not read those textures then). */
	struct ap_film_look *look = &fu.look;
	gs_texture_t *glow[1 + GLOW_BLURS] = {NULL};
	gs_texture_t *wrap = NULL;
	bool film = look->mix > 0.0f && f->cur.mode != MODE_REMOVE && !f->cur.show_mask;
	if (film && look->bloom + look->halation > 0.0f && !run_glow(f, lvl[2], lw[2], lh[2], refined, &fu, glow))
		film = false;
	if (film && look->wrap > 0.0f && !(wrap = run_wrap(f, lvl[2], lw[2], lh[2], refined, &fu)))
		film = false;
	for (int i = 0; i < 1 + GLOW_BLURS; i++)
		if (!glow[i])
			glow[i] = lvl[0]; /* not read: any texture */
	if (!wrap)
		wrap = lvl[0];
	f->film_frame = (f->film_frame + 1) % 997u;

	gs_effect_set_texture(f->p_image, lvl[0]);
	gs_effect_set_texture(f->p_blurred, bg);
	gs_effect_set_texture(f->p_blurred_mid, bg_mid);
	gs_effect_set_float(f->p_depth_on, depth_active ? 1.0f : 0.0f);
	gs_effect_set_texture(f->p_mask, sharp);
	set_texel(f->p_mask_texel, f->mask_w, f->mask_h);
	gs_effect_set_float(f->p_softness, (float)f->cur.softness / 100.0f);
	gs_effect_set_float(f->p_offset, (float)f->cur.offset / 10.0f);
	/* shader mode: 0 blur, 1 remove, 2 show mask, 3 sharp background */
	gs_effect_set_float(f->p_mode,
			    f->cur.show_mask ? 2.0f : (f->cur.mode == MODE_SHARP ? 3.0f : (float)f->cur.mode));
	/* OBS clears every parameter when a pass ends: set each one right before the pass that uses it */
	gs_effect_set_float(f->p_matte, matte ? 1.0f : 0.0f);
	struct vec2 frame;
	vec2_set(&frame, (float)w, (float)h);
	gs_effect_set_float(f->p_film_on, film ? 1.0f : 0.0f);
	gs_effect_set_texture(f->p_glow_p, glow[0]);
	gs_effect_set_texture(f->p_glow_s, glow[1]);
	gs_effect_set_texture(f->p_glow_h, glow[2]);
	gs_effect_set_texture(f->p_glow_m, glow[3]);
	gs_effect_set_texture(f->p_glow_w, glow[4]);
	struct vec3 v3;
	vec3_set(&v3, look->wb[0], look->wb[1], look->wb[2]);
	gs_effect_set_vec3(f->p_film_wb, &v3);
	vec3_set(&v3, look->shadow[0], look->shadow[1], look->shadow[2]);
	gs_effect_set_vec3(f->p_film_shadow, &v3);
	vec3_set(&v3, look->black[0], look->black[1], look->black[2]);
	gs_effect_set_vec3(f->p_film_black, &v3);
	vec3_set(&v3, look->hi[0], look->hi[1], look->hi[2]);
	gs_effect_set_vec3(f->p_film_hi, &v3);
	vec3_set(&v3, look->tint[0], look->tint[1], look->tint[2]);
	gs_effect_set_vec3(f->p_film_tint, &v3);
	gs_effect_set_float(f->p_film_sat, look->sat);
	gs_effect_set_float(f->p_film_contrast, look->contrast);
	gs_effect_set_float(f->p_film_white, look->white);
	gs_effect_set_float(f->p_film_vignette, look->vignette);
	gs_effect_set_float(f->p_film_grain, look->grain);
	gs_effect_set_float(f->p_grain_cell, fu.grain_cell_px);
	gs_effect_set_float(f->p_film_seed, (float)f->film_frame);
	gs_effect_set_float(f->p_film_bloom, look->bloom);
	gs_effect_set_float(f->p_film_halation, look->halation);
	gs_effect_set_float(f->p_film_rolloff, look->rolloff);
	gs_effect_set_float(f->p_film_wrap, look->wrap);
	gs_effect_set_float(f->p_film_mix, look->mix);
	gs_effect_set_float(f->p_film_subject, look->subject);
	gs_effect_set_float(f->p_film_lut, look->lut);
	gs_effect_set_texture(f->p_film_lut_tex, f->lut_tex);
	vec3_set(&v3, f->lut_min[0], f->lut_min[1], f->lut_min[2]);
	gs_effect_set_vec3(f->p_lut_min, &v3);
	vec3_set(&v3, f->lut_tex ? f->lut_max[0] : 1.0f, f->lut_tex ? f->lut_max[1] : 1.0f,
		 f->lut_tex ? f->lut_max[2] : 1.0f);
	gs_effect_set_vec3(f->p_lut_max, &v3);
	gs_effect_set_float(f->p_lut_n, f->lut_tex ? (float)f->lut_n : 2.0f);
	gs_effect_set_texture(f->p_wrap_tex, wrap);
	gs_effect_set_vec2(f->p_frame_size, &frame);
	gs_texture_t *out = run_pass(f, f->tr_cache, w, h, "Composite");
	if (!out) {
		draw_texture(lvl[0], w, h);
		return;
	}
	sched_mark_cached(&f->sched, frame_time, w, h);
	draw_texture(out, w, h);
}

struct obs_source_info aperture_filter_info = {
	.id = "aperture_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_VIDEO,
	.get_name = ap_get_name,
	.create = ap_create,
	.destroy = ap_destroy,
	.update = ap_update,
	.get_defaults = ap_defaults,
	.get_properties = ap_properties,
	.video_tick = ap_tick,
	.video_render = ap_render,
	.filter_video = ap_filter_video,
};
