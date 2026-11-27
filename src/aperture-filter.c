/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The OBS filter: graphics-thread passes around the detection worker. */
#include "aperture-filter.h"
#include "aperture.h"
#include "engine.h"
#include "plat.h"
#include "schedule.h"
#include "worker.h"

#include <graphics/vec2.h>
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
	bool show_mask, depth;
};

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

	/* graphics thread only */
	struct ap_settings cur;
	int worker_kind;
	bool worker_depth;
	struct ap_sched sched;
	gs_effect_t *effect;
	gs_eparam_t *p_image, *p_mask, *p_mask_new, *p_mask_prev, *p_blurred, *p_texel, *p_mask_texel, *p_stability,
		*p_radius, *p_taps, *p_highlight, *p_softness, *p_offset, *p_mode, *p_blurred_mid, *p_depth, *p_focus,
		*p_depth_on, *p_matte, *p_gate;
	gs_texrender_t *tr_src, *tr_level[LEVELS], *tr_det, *tr_ref[2], *tr_blur, *tr_blur_mid, *tr_sharp, *tr_cache;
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
}

static void reset_mask_state(struct ap_filter *f)
{
	f->mask_seq = 0;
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
	f->worker = nw;
	f->worker_kind = kind;
	f->worker_depth = depth;
	plat_mutex_unlock(&f->worker_lock);
	wk_stop_async(old); /* never stall the graphics thread on an engine load */
	reset_mask_state(f);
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
}

static void ap_destroy(void *data);

static void *ap_create(obs_data_t *settings, obs_source_t *source)
{
	struct ap_filter *f = bzalloc(sizeof(*f));
	char err[512] = "";
	f->context = source;
	plat_mutex_init(&f->settings_lock);
	plat_mutex_init(&f->worker_lock);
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
	if (f->runtime_ok) {
		struct ap_worker_cfg cfg = {(enum ap_engine_kind)f->cur.quality, f->data_dir, USE_GPU, f->cur.depth};
		f->worker = wk_start(&cfg);
		f->worker_kind = f->cur.quality;
		f->worker_depth = f->cur.depth;
	}
	return f;
}

static void ap_destroy(void *data)
{
	struct ap_filter *f = data;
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
}

static bool mode_modified(obs_properties_t *props, obs_property_t *p, obs_data_t *settings)
{
	UNUSED_PARAMETER(p);
	const bool blur = obs_data_get_int(settings, "mode") == 0;
	obs_property_set_visible(obs_properties_get(props, "aperture"), blur);
	obs_property_set_visible(obs_properties_get(props, "bokeh"), blur);
	return true;
}

static obs_properties_t *ap_properties(void *data)
{
	struct ap_filter *f = data;
	obs_properties_t *props = obs_properties_create();
	obs_property_t *p;

	p = obs_properties_add_list(props, "mode", T("Mode"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, T("Mode.Blur"), 0);
	obs_property_list_add_int(p, T("Mode.Remove"), 1);
	obs_property_set_modified_callback(p, mode_modified);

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
	char text[900];
	snprintf(text, sizeof(text), "%s: %s\n%s", T("Status"), status[0] ? status : "-", T("StatusClosed"));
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
	if (f->cur.quality != f->worker_kind || f->cur.depth != f->worker_depth)
		swap_worker(f, f->cur.quality, f->cur.depth);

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
	if (f->cur.depth && wk_fetch_depth(f->worker, &f->depth_seq, f->depth_cpu, DEPTH_CAP, &dw, &dh, &focus)) {
		if (!f->depth_tex)
			f->depth_tex = gs_texture_create(dw, dh, GS_R8, 1, NULL, GS_DYNAMIC);
		if (f->depth_tex) {
			gs_texture_set_image(f->depth_tex, f->depth_cpu, dw, false);
			f->focus = focus;
			f->have_depth = true;
		}
	}
	const bool depth_active = f->cur.depth && f->have_depth;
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
	if (f->cur.mode == 0 && !f->cur.show_mask) {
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

	gs_effect_set_texture(f->p_image, lvl[0]);
	gs_effect_set_texture(f->p_blurred, bg);
	gs_effect_set_texture(f->p_blurred_mid, bg_mid);
	gs_effect_set_float(f->p_depth_on, depth_active ? 1.0f : 0.0f);
	gs_effect_set_texture(f->p_mask, sharp);
	set_texel(f->p_mask_texel, f->mask_w, f->mask_h);
	gs_effect_set_float(f->p_softness, (float)f->cur.softness / 100.0f);
	gs_effect_set_float(f->p_offset, (float)f->cur.offset / 10.0f);
	gs_effect_set_float(f->p_mode, f->cur.show_mask ? 2.0f : (float)f->cur.mode);
	/* OBS clears every parameter when a pass ends: set each one right before the pass that uses it */
	gs_effect_set_float(f->p_matte, matte ? 1.0f : 0.0f);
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
