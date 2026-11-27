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
	CHECK(ap_blur_downscale(64.8f) == 4);
	CHECK(ap_blur_downscale(200.0f) == 8);
}

static void test_taps(void)
{
	CHECK(ap_tap_count(2.0f) == 24);
	CHECK(ap_tap_count(20.0f) == 40);
	CHECK(ap_tap_count(100.0f) == 96);
}

int main(void)
{
	RUN(test_fstops);
	RUN(test_radius);
	RUN(test_downscale);
	RUN(test_taps);
	TEST_MAIN_END("test_aperture");
}
