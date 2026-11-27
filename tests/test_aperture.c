#include "aperture.h"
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

int main(void)
{
	RUN(test_fstops);
	RUN(test_radius);
	RUN(test_downscale);
	RUN(test_taps);
	RUN(test_refine_stability);
	TEST_MAIN_END("test_aperture");
}
