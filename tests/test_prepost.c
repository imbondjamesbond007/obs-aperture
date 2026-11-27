#include "prepost.h"
#include "testutil.h"
#include <string.h>

static void test_half_roundtrip(void)
{
	const float exact[] = {0.0f, 1.0f, 0.5f, -2.0f, 65504.0f};
	for (unsigned i = 0; i < sizeof(exact) / sizeof(exact[0]); i++)
		CHECK(pp_f16_to_f32(pp_f32_to_f16(exact[i])) == exact[i]);
	CHECK_NEAR(pp_f16_to_f32(pp_f32_to_f16(0.1f)), 0.1, 1e-3);
}

/* 2x1 image, stride 8: red, then (0,128,255). */
static const uint8_t k_img[8] = {255, 0, 0, 255, 0, 128, 255, 255};

static void test_nhwc(void)
{
	float out[6] = {-1, -1, -1, -1, -1, -1};
	pp_rgba_to_nhwc_f32(k_img, 8, 2, 1, out);
	const float want[6] = {1, 0, 0, 0, 128.0f / 255.0f, 1};
	for (int i = 0; i < 6; i++)
		CHECK_NEAR(out[i], want[i], 1e-5);
}

static void test_nchw_f16(void)
{
	uint16_t out[6] = {0};
	pp_rgba_to_nchw_f16(k_img, 8, 2, 1, out);
	const float want[6] = {1, 0, /* R plane */ 0, 0.502f, /* G */ 0, 1 /* B */};
	for (int i = 0; i < 6; i++)
		CHECK_NEAR(pp_f16_to_f32(out[i]), want[i], 1e-3);
}

static void test_nchw_f32(void)
{
	float out[6] = {0};
	pp_rgba_to_nchw_f32(k_img, 8, 2, 1, out);
	const float want[6] = {1, 0, 0, 128.0f / 255.0f, 0, 1};
	for (int i = 0; i < 6; i++)
		CHECK_NEAR(out[i], want[i], 1e-5);
}

static void test_f32_mask(void)
{
	const float vals[4] = {0.0f, 0.5f, 1.2f, -0.1f};
	uint8_t mask[4];
	pp_f32_to_mask(vals, 4, mask);
	CHECK(mask[0] == 0);
	CHECK(mask[1] >= 127 && mask[1] <= 129);
	CHECK(mask[2] == 255);
	CHECK(mask[3] == 0);
}

static void test_resize(void)
{
	/* 2x2 -> 1x1 averages */
	const uint8_t q[16] = {0, 0, 0, 255, 100, 0, 0, 255, 0, 200, 0, 255, 0, 0, 40, 255};
	uint8_t one[4];
	pp_resize_rgba_bilinear(q, 2, 2, 8, one, 1, 1);
	CHECK(one[0] == 25 && one[1] == 50 && one[2] == 10 && one[3] == 255);
	/* 1x1 -> 2x2 copies */
	const uint8_t px[4] = {10, 20, 30, 40};
	uint8_t four[16];
	pp_resize_rgba_bilinear(px, 1, 1, 4, four, 2, 2);
	for (int i = 0; i < 4; i++)
		CHECK(four[i * 4] == 10 && four[i * 4 + 1] == 20 && four[i * 4 + 2] == 30 && four[i * 4 + 3] == 40);
	/* same size is the identity */
	uint8_t same[16];
	pp_resize_rgba_bilinear(q, 2, 2, 8, same, 2, 2);
	CHECK(memcmp(same, q, 16) == 0);
}

static void test_nchw_255(void)
{
	float out[6] = {0};
	pp_rgba_to_nchw_f32_255(k_img, 8, 2, 1, out);
	CHECK_NEAR(out[0], 255.0, 1e-4); /* R plane, pixel 0 */
	CHECK_NEAR(out[3], 128.0, 1e-4); /* G plane, pixel 1 */
	CHECK_NEAR(out[5], 255.0, 1e-4); /* B plane, pixel 1 */
}

static void test_depth_u8(void)
{
	const float v[5] = {1.0f, 2.0f, 3.0f, 0.0f, 9.0f};
	float lo, hi;
	uint8_t out[5];
	pp_minmax(v, 5, &lo, &hi);
	CHECK(lo == 0.0f && hi == 9.0f);
	pp_depth_to_u8(v, 5, 1.0f, 3.0f, out);
	CHECK(out[0] == 0);
	CHECK(out[1] >= 127 && out[1] <= 128);
	CHECK(out[2] == 255);
	CHECK(out[3] == 0);   /* clamped low */
	CHECK(out[4] == 255); /* clamped high */
}

static void test_focus(void)
{
	/* 4x2 depth, 2x1 mask: left half is the person */
	const uint8_t depth[8] = {200, 200, 50, 50, 200, 200, 50, 50};
	const uint8_t mask[2] = {255, 0};
	CHECK_NEAR(pp_focus_depth(depth, 4, 2, mask, 2, 1, 0.5f), 200.0 / 255.0, 1e-4);
	const uint8_t none[2] = {0, 0};
	CHECK_NEAR(pp_focus_depth(depth, 4, 2, none, 2, 1, 0.7f), 0.7, 1e-6);
}

static void test_logits(void)
{
	const float logits[6] = {-10, 10, 10, -10, 0, 0};
	uint8_t mask[3] = {0};
	pp_logits2_to_mask(logits, 3, mask);
	CHECK(mask[0] == 255);
	CHECK(mask[1] == 0);
	CHECK(mask[2] >= 127 && mask[2] <= 129);
}

static void test_f16_mask(void)
{
	const float vals[5] = {0.0f, 0.5f, 1.0f, 1.5f, -0.2f};
	uint16_t pha[5];
	uint8_t mask[5];
	for (int i = 0; i < 5; i++)
		pha[i] = pp_f32_to_f16(vals[i]);
	pp_f16_to_mask(pha, 5, mask);
	CHECK(mask[0] == 0);
	CHECK(mask[1] >= 127 && mask[1] <= 129);
	CHECK(mask[2] == 255);
	CHECK(mask[3] == 255);
	CHECK(mask[4] == 0);
}

int main(void)
{
	RUN(test_half_roundtrip);
	RUN(test_nhwc);
	RUN(test_nchw_f16);
	RUN(test_nchw_f32);
	RUN(test_f32_mask);
	RUN(test_resize);
	RUN(test_nchw_255);
	RUN(test_depth_u8);
	RUN(test_focus);
	RUN(test_logits);
	RUN(test_f16_mask);
	TEST_MAIN_END("test_prepost");
}
