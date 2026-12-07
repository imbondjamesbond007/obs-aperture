#include "aperture.h"
#include <string.h>
#include "testutil.h"

static void test_fstops(void)
{
	CHECK(ap_fstop_count() == 10);
	CHECK_NEAR(ap_fstop(0), 1.2f, 1e-6);
	CHECK_NEAR(ap_fstop(3), 2.0f, 1e-6);
	CHECK_NEAR(ap_fstop(9), 16.0f, 1e-6);
	CHECK_NEAR(ap_fstop(-1), 1.2f, 1e-6);
	CHECK_NEAR(ap_fstop(99), 16.0f, 1e-6);
}

static void test_radius(void)
{
	CHECK_NEAR(ap_blur_radius_px(2.0f, 2160), 64.8, 0.05);
	CHECK_NEAR(ap_blur_radius_px(1.2f, 2160), 108.0, 0.05);
	CHECK_NEAR(ap_blur_radius_px(16.0f, 2160), 8.1, 0.05);
}

static void test_downscale(void)
{
	/* blur where the disc is at most 12 working pixels wide, so the taps cover it densely */
	CHECK(ap_blur_downscale(8.1f) == 4);   /* f/16 at 2160p */
	CHECK(ap_blur_downscale(40.0f) == 4);
	CHECK(ap_blur_downscale(64.8f) == 8);  /* f/2 at 2160p */
	CHECK(ap_blur_downscale(108.0f) == 16); /* f/1.2 at 2160p */
	CHECK(ap_blur_downscale(400.0f) == 16); /* capped */
}

static void test_taps(void)
{
	/* about one tap per 3 square pixels of the disc, 32..128 */
	CHECK(ap_tap_count(2.0f) == 32);
	CHECK(ap_tap_count(6.0f) == 38);
	CHECK(ap_tap_count(8.1f) == 69);
	CHECK(ap_tap_count(12.0f) == 128);
}

static void test_refine_stability(void)
{
	/* High Quality (RVM) already carries memory from frame to frame; smoothing on top of it
	 * leaves a ghost of the hair where the head just was. */
	CHECK_NEAR(ap_refine_stability(50, 1), 0.0, 1e-6);
	CHECK_NEAR(ap_refine_stability(100, 1), 0.0, 1e-6);
	/* Fast keeps the Stability slider, clamped to 0..1 */
	CHECK_NEAR(ap_refine_stability(50, 0), 0.5, 1e-6);
	CHECK_NEAR(ap_refine_stability(150, 0), 1.0, 1e-6);
	CHECK_NEAR(ap_refine_stability(-5, 0), 0.0, 1e-6);
}


static void check_vec3(const float *v, float a, float b, float c)
{
	CHECK_NEAR(v[0], a, 1e-5);
	CHECK_NEAR(v[1], b, 1e-5);
	CHECK_NEAR(v[2], c, 1e-5);
}

static void test_film_params_defaults(void)
{
	struct ap_film_settings s = {50, 50, 50, 50, 50, 0, 0, false, true, 0};
	struct ap_film_uniforms u;
	ap_film_params(&s, 1456, &u);
	check_vec3(u.look.wb, 1.08f, 1.0f, 0.82f);
	check_vec3(u.look.shadow, 0.02f, 0.006f, -0.01f);
	CHECK_NEAR(u.look.sat, 0.9, 1e-5);
	check_vec3(u.look.black, 0.03f, 0.02f, 0.01f);
	CHECK_NEAR(u.look.white, 0.98, 1e-5);
	CHECK_NEAR(u.look.vignette, 0.22, 1e-5);
	CHECK_NEAR(u.look.grain, 0.012, 1e-5);
	CHECK_NEAR(u.look.bloom, 0.7, 1e-5);
	CHECK_NEAR(u.look.halation, 1.8, 1e-5);
	CHECK_NEAR(u.bloom_thr, 0.55, 1e-6);
	CHECK_NEAR(u.hal_thr, 0.65, 1e-6);
	CHECK_NEAR(u.sigma_px[0], 6.0, 1e-4);
	CHECK_NEAR(u.sigma_px[1], 14.0, 1e-4);
	CHECK_NEAR(u.sigma_px[2], 20.0, 1e-4);
	CHECK_NEAR(u.sigma_px[3], 60.0, 1e-4);
	CHECK_NEAR(u.grain_cell_px, 0.7, 1e-5);
	CHECK(u.glow_ds[0] == 4 && u.glow_ds[1] == 4 && u.glow_ds[2] == 8 && u.glow_ds[3] == 16);
}

static void test_film_params_zero_is_neutral(void)
{
	struct ap_film_settings s = {0, 0, 0, 0, 0, 0, 0, false, true, 0};
	struct ap_film_uniforms u;
	ap_film_params(&s, 1456, &u);
	check_vec3(u.look.wb, 1.0f, 1.0f, 1.0f);
	check_vec3(u.look.shadow, 0.0f, 0.0f, 0.0f);
	CHECK_NEAR(u.look.sat, 1.0, 1e-6);
	check_vec3(u.look.black, 0.0f, 0.0f, 0.0f);
	CHECK_NEAR(u.look.white, 1.0, 1e-6);
	CHECK(u.look.vignette == 0.0f && u.look.grain == 0.0f && u.look.bloom == 0.0f && u.look.halation == 0.0f);
}

static void test_film_params_scale_with_width(void)
{
	struct ap_film_settings s = {50, 50, 50, 50, 50, 0, 0, false, true, 0};
	struct ap_film_uniforms u;
	ap_film_params(&s, 2912, &u);
	CHECK_NEAR(u.sigma_px[0], 12.0, 1e-4);
	CHECK_NEAR(u.sigma_px[1], 28.0, 1e-4);
	CHECK_NEAR(u.sigma_px[2], 40.0, 1e-4);
	CHECK_NEAR(u.sigma_px[3], 120.0, 1e-4);
	CHECK_NEAR(u.grain_cell_px, 1.4, 1e-5);
	CHECK_NEAR(u.bloom_thr, 0.55, 1e-6); /* thresholds do not scale */
}

static void test_film_params_clamp(void)
{
	struct ap_film_settings hi = {150, 150, 150, 150, 150, 0, 0, false, true, 0}, top = {100, 100, 100, 100, 100, 0, 0, false, true, 0};
	struct ap_film_settings lo = {-5, -5, -5, -5, -5, 0, 0, false, true, 0}, zero = {0, 0, 0, 0, 0, 0, 0, false, true, 0};
	struct ap_film_uniforms a, b;
	ap_film_params(&hi, 1456, &a);
	ap_film_params(&top, 1456, &b);
	CHECK_NEAR(a.look.wb[2], b.look.wb[2], 1e-6);
	CHECK_NEAR(a.look.bloom, b.look.bloom, 1e-6);
	CHECK_NEAR(a.look.grain, 0.024, 1e-5);
	ap_film_params(&lo, 1456, &a);
	ap_film_params(&zero, 1456, &b);
	CHECK_NEAR(a.look.wb[2], b.look.wb[2], 1e-6);
	CHECK(a.look.halation == 0.0f);
}

static void test_glow_downscale(void)
{
	CHECK(ap_glow_downscale(6.0f) == 4);    /* 1.5 texels at 1/4 */
	CHECK(ap_glow_downscale(18.0f) == 4);   /* exactly 4.5 */
	CHECK(ap_glow_downscale(36.96f) == 16); /* halation at 4K: 9.2 at 1/4, 4.6 at 1/8 */
	CHECK(ap_glow_downscale(30.0f) == 8);
	CHECK(ap_glow_downscale(158.2f) == 32); /* wide bloom at 4K: 9.9 texels at 1/16 would be cut short */
	CHECK(ap_glow_downscale(500.0f) == 32); /* capped */
}

static void test_want_depth(void)
{
	CHECK(ap_want_depth(AP_MODE_BLUR, true));
	CHECK(ap_want_depth(AP_MODE_REMOVE, true)); /* v0.1: Remove with depth uses the depth-gated cut-out */
	CHECK(!ap_want_depth(AP_MODE_SHARP, true));
	CHECK(!ap_want_depth(AP_MODE_BLUR, false));
	CHECK(!ap_want_depth(AP_MODE_REMOVE, false));
}

static void test_swap_keeps_mask(void)
{
	CHECK(ap_swap_keeps_mask(0, 0));  /* Fast, depth toggled */
	CHECK(ap_swap_keeps_mask(1, 1));  /* High Quality, depth toggled */
	CHECK(!ap_swap_keeps_mask(0, 1)); /* engine change: a fresh cut-out */
}

static struct ap_film_uniforms film(int glow, int colour, int fade, int grain, int vignette, int stock, int wrap,
				    bool rolloff, bool on, uint32_t w)
{
	struct ap_film_settings s = {glow, colour, fade, grain, vignette, stock, wrap, rolloff, on, 0};
	struct ap_film_uniforms u;
	ap_film_params(&s, w, &u);
	return u;
}

static void test_film_v1_settings_are_v1(void)
{
	struct ap_film_uniforms u = film(50, 50, 50, 50, 50, 0, 0, false, true, 1456);
	check_vec3(u.look.hi, 0.0f, 0.0f, 0.0f);
	check_vec3(u.look.tint, 1.0f, 1.0f, 1.0f);
	CHECK_NEAR(u.look.contrast, 1.0, 1e-6);
	CHECK(u.look.lut == 0.0f && u.look.rolloff == 0.0f && u.look.wrap == 0.0f);
	CHECK(u.look.mix == 1.0f);
	CHECK(film(50, 50, 50, 50, 50, 0, 0, false, false, 1456).look.mix == 0.0f);
}

static void test_film_stock_noir(void)
{
	struct ap_film_uniforms u = film(50, 50, 50, 50, 50, 3, 0, false, true, 1456);
	CHECK_NEAR(u.look.sat, 0.0, 1e-6);
	CHECK_NEAR(u.look.contrast, 1.25, 1e-5);
	CHECK(u.look.halation == 0.0f);
	CHECK_NEAR(u.look.grain, 0.0216, 1e-6);
	u = film(50, 100, 50, 50, 50, 3, 0, false, true, 1456);
	CHECK_NEAR(u.look.sat, 0.0, 1e-6);      /* 1 - 2 = -1, clamped */
	CHECK_NEAR(u.look.contrast, 1.5, 1e-5); /* twice the step */
}

static void test_film_stock_sepia_and_clamps(void)
{
	struct ap_film_uniforms u = film(50, 50, 50, 50, 50, 10, 0, false, true, 1456);
	check_vec3(u.look.tint, 1.08f, 0.95f, 0.75f);
	u = film(50, 100, 50, 50, 50, 5, 0, false, true, 1456); /* bleach bypass contrast 1.35 at 100 % */
	CHECK_NEAR(u.look.contrast, 1.7, 1e-5);
	u = film(50, 100, 50, 50, 50, 11, 0, false, true, 1456); /* vivid sat 1.3 -> 1.6 */
	CHECK_NEAR(u.look.sat, 1.6, 1e-5);
	u = film(50, 100, 50, 50, 50, 9, 0, false, true, 1456); /* dreamy contrast 0.8 -> 0.6 */
	CHECK_NEAR(u.look.contrast, 0.6, 1e-5);
	u = film(50, 100, 50, 50, 50, 8, 0, false, true, 1456); /* moonlight wb red 0.82 -> 0.64 */
	CHECK_NEAR(u.look.wb[0], 0.64, 1e-5);
}

static void test_film_stock_lut(void)
{
	struct ap_film_uniforms u = film(50, 50, 50, 50, 50, AP_FILM_STOCK_LUT, 0, false, true, 1456);
	CHECK_NEAR(u.look.lut, 1.0, 1e-6);
	check_vec3(u.look.wb, 1.0f, 1.0f, 1.0f);
	CHECK_NEAR(u.look.sat, 1.0, 1e-6);
	CHECK_NEAR(u.look.bloom, 0.7, 1e-5); /* glow, fade, grain, vignette as Cinema room */
	check_vec3(u.look.black, 0.03f, 0.02f, 0.01f);
	CHECK_NEAR(film(50, 25, 50, 50, 50, AP_FILM_STOCK_LUT, 0, false, true, 1456).look.lut, 0.5, 1e-6);
	CHECK_NEAR(film(50, 100, 50, 50, 50, AP_FILM_STOCK_LUT, 0, false, true, 1456).look.lut, 2.0, 1e-6);
}

static void test_film_stock_out_of_range_is_cinema(void)
{
	struct ap_film_uniforms a = film(50, 50, 50, 50, 50, 99, 0, false, true, 1456);
	struct ap_film_uniforms b = film(50, 50, 50, 50, 50, -1, 0, false, true, 1456);
	check_vec3(a.look.wb, 1.08f, 1.0f, 0.82f);
	check_vec3(b.look.wb, 1.08f, 1.0f, 0.82f);
	CHECK(a.look.lut == 0.0f);
}

static void test_film_stock_keys(void)
{
	CHECK(AP_FILM_STOCKS == 12 && AP_FILM_STOCK_LUT == 12);
	CHECK(strcmp(ap_film_stock_key(0), "cinema") == 0);
	CHECK(strcmp(ap_film_stock_key(11), "vivid") == 0);
	CHECK(strcmp(ap_film_stock_key(AP_FILM_STOCK_LUT), "lut") == 0);
	CHECK(ap_film_stock_key(13) == NULL && ap_film_stock_key(-1) == NULL);
}

static void test_film_wrap_rolloff(void)
{
	struct ap_film_uniforms u = film(50, 50, 50, 50, 50, 0, 50, true, true, 1456);
	CHECK_NEAR(u.look.wrap, 1.6, 1e-5);
	CHECK(u.look.rolloff == 1.0f);
	CHECK_NEAR(u.wrap_sigma_px, 22.0, 1e-4);
	CHECK(u.wrap_ds == 8);
	CHECK_NEAR(film(0, 0, 0, 0, 0, 0, 100, false, true, 1456).look.wrap, 3.2, 1e-5);
	CHECK_NEAR(film(0, 0, 0, 0, 0, 0, 150, false, true, 1456).look.wrap, 3.2, 1e-5);
	u = film(50, 50, 50, 50, 50, 0, 50, false, true, 3840);
	CHECK_NEAR(u.wrap_sigma_px, 58.02, 0.01);
	CHECK(u.wrap_ds == 16);
}

static struct ap_film_look look_of(float v)
{
	struct ap_film_look l;
	float *p = (float *)&l;
	for (size_t i = 0; i < sizeof(l) / sizeof(float); i++)
		p[i] = v;
	return l;
}

#define SEC 1000000000ull

static void test_film_anim_first_set_snaps(void)
{
	struct ap_film_anim a = {0};
	struct ap_film_look t = look_of(1.0f), out;
	ap_film_anim_set(&a, &t, true, 1.0f, 5 * SEC);
	ap_film_anim_get(&a, 5 * SEC, &out);
	CHECK(out.sat == 1.0f && out.mix == 1.0f);
	CHECK(!ap_film_anim_running(&a, 5 * SEC));
}

static void test_film_anim_fades_smoothly(void)
{
	struct ap_film_anim a = {0};
	struct ap_film_look l0 = look_of(0.0f), l1 = look_of(1.0f), out;
	ap_film_anim_set(&a, &l0, false, 1.0f, 0);
	ap_film_anim_set(&a, &l1, true, 1.0f, 10 * SEC);
	ap_film_anim_get(&a, 10 * SEC, &out);
	CHECK_NEAR(out.mix, 0.0, 1e-6);
	ap_film_anim_get(&a, 10 * SEC + SEC / 2, &out);
	CHECK_NEAR(out.mix, 0.5, 1e-6);
	CHECK_NEAR(out.wb[1], 0.5, 1e-6);
	ap_film_anim_get(&a, 10 * SEC + SEC / 4, &out);
	CHECK_NEAR(out.contrast, 0.15625, 1e-6); /* smoothstep(0.25) */
	CHECK(ap_film_anim_running(&a, 10 * SEC + SEC / 2));
	ap_film_anim_get(&a, 11 * SEC, &out);
	CHECK(out.mix == 1.0f && !ap_film_anim_running(&a, 11 * SEC));
}

static void test_film_anim_retarget_starts_from_screen(void)
{
	struct ap_film_anim a = {0};
	struct ap_film_look l0 = look_of(0.0f), l1 = look_of(1.0f), l2 = look_of(-1.0f), out;
	ap_film_anim_set(&a, &l0, false, 1.0f, 0);
	ap_film_anim_set(&a, &l1, true, 1.0f, 10 * SEC);
	ap_film_anim_set(&a, &l2, true, 1.0f, 10 * SEC + SEC / 4); /* on screen: 0.15625 */
	ap_film_anim_get(&a, 10 * SEC + SEC / 4, &out);
	CHECK_NEAR(out.sat, 0.15625, 1e-6);
	ap_film_anim_get(&a, 11 * SEC + SEC / 4, &out);
	CHECK_NEAR(out.sat, -1.0, 1e-6);
}

static void test_film_anim_target_update(void)
{
	struct ap_film_anim a = {0};
	struct ap_film_look l0 = look_of(0.0f), l1 = look_of(1.0f), l3 = look_of(3.0f), out;
	ap_film_anim_set(&a, &l0, false, 1.0f, 0);
	ap_film_anim_set(&a, &l1, true, 1.0f, 10 * SEC);
	ap_film_anim_set(&a, &l3, false, 1.0f, 10 * SEC + SEC / 2); /* slider moved mid-fade: same fade, new end */
	ap_film_anim_get(&a, 10 * SEC + SEC / 2, &out);
	CHECK_NEAR(out.white, 1.5, 1e-6);
	ap_film_anim_get(&a, 11 * SEC, &out);
	CHECK_NEAR(out.white, 3.0, 1e-6);
	ap_film_anim_set(&a, &l0, false, 1.0f, 12 * SEC); /* not fading: snap */
	ap_film_anim_get(&a, 12 * SEC, &out);
	CHECK(out.white == 0.0f);
	ap_film_anim_set(&a, &l1, true, 0.0f, 13 * SEC); /* fade time 0: snap */
	ap_film_anim_get(&a, 13 * SEC, &out);
	CHECK(out.white == 1.0f && !ap_film_anim_running(&a, 13 * SEC));
}

static void test_film_on_you(void)
{
	struct ap_film_settings s = {50, 50, 50, 50, 50, 0, 0, false, true, 0};
	struct ap_film_uniforms u;
	ap_film_params(&s, 1456, &u);
	CHECK(u.look.subject == 0.0f);
	s.subject = 50;
	ap_film_params(&s, 1456, &u);
	CHECK_NEAR(u.look.subject, 0.5, 1e-6);
	s.subject = 150;
	ap_film_params(&s, 1456, &u);
	CHECK_NEAR(u.look.subject, 1.0, 1e-6);
	s.subject = -5;
	ap_film_params(&s, 1456, &u);
	CHECK(u.look.subject == 0.0f);
}

static void test_film_skip_filter(void)
{
	CHECK(ap_film_skip_filter(AP_MODE_SHARP, false, 0.0f));
	CHECK(!ap_film_skip_filter(AP_MODE_SHARP, false, 0.01f)); /* still fading out */
	CHECK(!ap_film_skip_filter(AP_MODE_SHARP, true, 0.0f));   /* Show mask */
	CHECK(!ap_film_skip_filter(AP_MODE_BLUR, false, 0.0f));
	CHECK(!ap_film_skip_filter(AP_MODE_REMOVE, false, 0.0f));
}

int main(void)
{
	RUN(test_fstops);
	RUN(test_radius);
	RUN(test_downscale);
	RUN(test_taps);
	RUN(test_refine_stability);
	RUN(test_film_params_defaults);
	RUN(test_film_params_zero_is_neutral);
	RUN(test_film_params_scale_with_width);
	RUN(test_film_params_clamp);
	RUN(test_glow_downscale);
	RUN(test_want_depth);
	RUN(test_swap_keeps_mask);
	RUN(test_film_v1_settings_are_v1);
	RUN(test_film_stock_noir);
	RUN(test_film_stock_sepia_and_clamps);
	RUN(test_film_stock_lut);
	RUN(test_film_stock_out_of_range_is_cinema);
	RUN(test_film_stock_keys);
	RUN(test_film_wrap_rolloff);
	RUN(test_film_anim_first_set_snaps);
	RUN(test_film_anim_fades_smoothly);
	RUN(test_film_anim_retarget_starts_from_screen);
	RUN(test_film_anim_target_update);
	RUN(test_film_skip_filter);
	RUN(test_film_on_you);
	TEST_MAIN_END("test_aperture");
}
