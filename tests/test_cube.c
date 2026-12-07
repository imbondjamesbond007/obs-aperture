#include "cube.h"
#include "testutil.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static bool parse(const char *text, struct ap_cube *c, char *err)
{
	return ap_cube_parse(text, strlen(text), c, err, 128);
}

static void test_valid_cube_with_bom_crlf_comments(void)
{
	const char *t = "\xEF\xBB\xBF# made by hand\r\n"
			"TITLE \"Warm test\"\r\n"
			"\r\n"
			"  LUT_3D_SIZE 2\r\n"
			"DOMAIN_MIN 0 0 0\r\n"
			"DOMAIN_MAX 1.0 1.0 1.0\r\n"
			"0 0 0\r\n"
			"1 0 0\r\n"
			"0 1 0\r\n"
			"1 1 0\r\n"
			"\t0 0 1\r\n"
			"1 0 1 # trailing comment\r\n"
			"0 1 1\r\n"
			"0.9 0.8 0.7\r\n";
	struct ap_cube c;
	char err[128] = "";
	CHECK(parse(t, &c, err));
	CHECK(c.size == 2);
	CHECK(strcmp(c.title, "Warm test") == 0);
	CHECK(c.rgba[4 * 1 + 0] == 1.0f && c.rgba[4 * 1 + 1] == 0.0f); /* red fastest */
	CHECK(c.rgba[4 * 4 + 2] == 1.0f);                                /* row 5 = blue */
	CHECK_NEAR(c.rgba[4 * 7 + 0], 0.9, 1e-6);
	CHECK_NEAR(c.rgba[4 * 7 + 2], 0.7, 1e-6);
	CHECK(c.rgba[4 * 7 + 3] == 1.0f); /* alpha */
	CHECK(c.dmin[0] == 0.0f && c.dmax[2] == 1.0f);
	ap_cube_free(&c);
	CHECK(c.rgba == NULL);
}

static void test_rejects_1d_lut(void)
{
	struct ap_cube c;
	char err[128] = "";
	CHECK(!parse("LUT_1D_SIZE 2\n0 0 0\n1 1 1\n", &c, err));
	CHECK(strstr(err, "1D") != NULL);
	CHECK(c.rgba == NULL);
}

static void test_rejects_missing_size_and_wrong_count(void)
{
	struct ap_cube c;
	char err[128] = "";
	CHECK(!parse("0 0 0\n1 1 1\n", &c, err));
	CHECK(!parse("LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n", &c, err)); /* 7 rows */
	CHECK(strstr(err, "7") != NULL);
	CHECK(!parse("LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n1 1 1\n", &c, err));
	CHECK(!parse("", &c, err));
	CHECK(c.rgba == NULL);
}

static void test_rejects_bad_numbers_and_sizes(void)
{
	struct ap_cube c;
	char err[128] = "";
	CHECK(!parse("LUT_3D_SIZE 2\n0 abc 0\n", &c, err));
	CHECK(!parse("LUT_3D_SIZE 2\n0,5 0 0\n", &c, err)); /* decimal comma */
	CHECK(!parse("LUT_3D_SIZE 2\n0 0\n", &c, err));     /* two numbers */
	CHECK(!parse("LUT_3D_SIZE 2\n0 0 0 0\n", &c, err)); /* four numbers */
	CHECK(!parse("LUT_3D_SIZE 1\n0 0 0\n", &c, err));
	CHECK(!parse("LUT_3D_SIZE 129\n", &c, err));
	CHECK(!parse("LUT_3D_SIZE x\n", &c, err));
	CHECK(!parse("LUT_3D_SIZE 2\nDOMAIN_MIN 1 0 0\nDOMAIN_MAX 1 1 1\n0 0 0\n", &c, err)); /* empty domain */
	CHECK(c.rgba == NULL);
}

static void test_number_forms_and_domain(void)
{
	char text[512] = "LUT_3D_SIZE 2\nDOMAIN_MIN -0.5 0 0\nDOMAIN_MAX 1.5 1 1\n";
	strcat(text, "-1.5e-1 +2 .5\n");
	for (int i = 0; i < 7; i++)
		strcat(text, "1E0 0.25 3.\n");
	struct ap_cube c;
	char err[128] = "";
	CHECK(parse(text, &c, err));
	CHECK_NEAR(c.rgba[0], -0.15, 1e-6);
	CHECK_NEAR(c.rgba[1], 2.0, 1e-6);
	CHECK_NEAR(c.rgba[2], 0.5, 1e-6);
	CHECK_NEAR(c.rgba[4], 1.0, 1e-6);
	CHECK_NEAR(c.rgba[6], 3.0, 1e-6);
	CHECK_NEAR(c.dmin[0], -0.5, 1e-6);
	CHECK_NEAR(c.dmax[0], 1.5, 1e-6);
	ap_cube_free(&c);
}

static void test_input_range_and_unknown_keywords(void)
{
	char text[512] = "LUT_3D_SIZE 2\nLUT_3D_INPUT_RANGE 0 2\nLUT_IN_VIDEO_RANGE\n";
	for (int i = 0; i < 8; i++)
		strcat(text, "0.5 0.5 0.5\n");
	struct ap_cube c;
	char err[128] = "";
	CHECK(parse(text, &c, err));
	CHECK(c.dmin[1] == 0.0f && c.dmax[1] == 2.0f);
	CHECK(c.title[0] == '\0');
	ap_cube_free(&c);
}

static struct ap_cube tiny_cube(float v)
{
	char text[256] = "LUT_3D_SIZE 2\n";
	for (int i = 0; i < 8; i++)
		snprintf(text + strlen(text), sizeof(text) - strlen(text), "%g %g %g\n", (double)v, (double)v, (double)v);
	struct ap_cube c;
	char err[128];
	CHECK(parse(text, &c, err));
	return c;
}

static void test_lut_slot_handover(void)
{
	struct ap_lut_slot slot = {0};
	struct ap_cube out;
	CHECK(ap_lut_slot_take(&slot, &out) == AP_LUT_NONE);
	struct ap_cube a = tiny_cube(0.25f);
	ap_lut_slot_put(&slot, &a); /* moved in */
	CHECK(a.rgba == NULL);
	CHECK(ap_lut_slot_take(&slot, &out) == AP_LUT_NEW);
	CHECK(out.rgba && out.rgba[0] == 0.25f);
	ap_cube_free(&out);
	CHECK(ap_lut_slot_take(&slot, &out) == AP_LUT_NONE);
	/* a failed load (no cube) tells the graphics thread to drop the old LUT, replacing a waiting one */
	struct ap_cube b = tiny_cube(0.5f), failed = {0};
	ap_lut_slot_put(&slot, &b);
	ap_lut_slot_put(&slot, &failed);
	CHECK(ap_lut_slot_take(&slot, &out) == AP_LUT_CLEAR);
	CHECK(out.rgba == NULL);
	CHECK(ap_lut_slot_take(&slot, &out) == AP_LUT_NONE);
	/* a good load after a failure wins */
	struct ap_cube c = tiny_cube(0.75f);
	ap_lut_slot_put(&slot, &failed);
	ap_lut_slot_put(&slot, &c);
	CHECK(ap_lut_slot_take(&slot, &out) == AP_LUT_NEW && out.rgba[0] == 0.75f);
	ap_cube_free(&out);
	ap_lut_slot_free(&slot);
}

int main(void)
{
	RUN(test_valid_cube_with_bom_crlf_comments);
	RUN(test_rejects_1d_lut);
	RUN(test_rejects_missing_size_and_wrong_count);
	RUN(test_rejects_bad_numbers_and_sizes);
	RUN(test_number_forms_and_domain);
	RUN(test_input_range_and_unknown_keywords);
	RUN(test_lut_slot_handover);
	TEST_MAIN_END("test_cube");
}
