#include "prepost.h"
#include "testutil.h"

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
	RUN(test_logits);
	RUN(test_f16_mask);
	TEST_MAIN_END("test_prepost");
}
