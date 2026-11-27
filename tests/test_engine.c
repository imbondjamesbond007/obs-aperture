#include "engine.h"
#include "testutil.h"
#include <stdint.h>
#include <string.h>

#define RT_DIR "deps/ort/linux"
#define MODELS "deps/models/"

static uint8_t *load_file(const char *path, size_t want)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	uint8_t *buf = malloc(want);
	size_t got = fread(buf, 1, want, f);
	fclose(f);
	if (got != want) {
		free(buf);
		return NULL;
	}
	return buf;
}

static int max_abs_diff(const uint8_t *a, const uint8_t *b, size_t n)
{
	int m = 0;
	for (size_t i = 0; i < n; i++) {
		int d = abs((int)a[i] - (int)b[i]);
		if (d > m)
			m = d;
	}
	return m;
}

static void test_runtime_missing(void)
{
	char err[256] = "";
	CHECK(!eng_runtime_load("/nonexistent/runtime", err, sizeof(err)));
	CHECK(strstr(err, "/nonexistent/runtime") != NULL);
}

static void test_engine_missing_model(void)
{
	char err[256] = "";
	struct ap_engine *e = eng_create(AP_ENGINE_FAST, MODELS "nope.onnx", false, err, sizeof(err));
	CHECK(e == NULL);
	CHECK(strstr(err, "nope.onnx") != NULL);
}

static void test_engine_fast_astronaut(void)
{
	uint32_t w, h;
	char err[256] = "";
	eng_input_size(AP_ENGINE_FAST, &w, &h);
	CHECK(w == 256 && h == 144);
	uint8_t *img = load_file("tests/data/astronaut_256x144.rgba", (size_t)w * h * 4);
	CHECK(img != NULL);
	struct ap_engine *e = eng_create(AP_ENGINE_FAST, MODELS "mediapipe.onnx", false, err, sizeof(err));
	if (!e)
		fprintf(stderr, "  eng_create: %s\n", err);
	CHECK(e != NULL);
	if (!e || !img) {
		free(img);
		return;
	}
	uint8_t *mask = calloc((size_t)w * h, 1);
	CHECK(eng_run(e, img, w * 4, mask, err, sizeof(err)));
	CHECK(mask[50 * w + 128] > 200);
	CHECK(mask[5 * w + 5] < 50);
	uint8_t *ref = load_file("build/ref_fast.u8", (size_t)w * h);
	CHECK(ref != NULL);
	if (ref)
		CHECK(max_abs_diff(mask, ref, (size_t)w * h) <= 2);
	free(ref);
	free(mask);
	free(img);
	eng_destroy(e);
}

static void test_engine_hq_cpu_astronaut(void)
{
	uint32_t w, h;
	char err[256] = "";
	eng_input_size(AP_ENGINE_HQ, &w, &h);
	CHECK(w == 640 && h == 360);
	uint8_t *img = load_file("tests/data/astronaut_640x360.rgba", (size_t)w * h * 4);
	struct ap_engine *e = eng_create(AP_ENGINE_HQ, MODELS "rvm_mobilenetv3_fp32.onnx", false, err, sizeof(err));
	if (!e)
		fprintf(stderr, "  eng_create: %s\n", err);
	CHECK(e != NULL && img != NULL);
	if (!e || !img) {
		free(img);
		return;
	}
	uint8_t *mask = calloc((size_t)w * h, 1);
	for (int i = 0; i < 3; i++)
		CHECK(eng_run(e, img, w * 4, mask, err, sizeof(err)));
	CHECK(mask[180 * w + 320] > 200);
	CHECK(mask[10 * w + 10] < 50);
	uint8_t *ref = load_file("build/ref_hq.u8", (size_t)w * h);
	CHECK(ref != NULL);
	if (ref)
		CHECK(max_abs_diff(mask, ref, (size_t)w * h) <= 3);
	free(ref);

	/* state reset: still runs and still finds the person */
	eng_reset_state(e);
	CHECK(eng_run(e, img, w * 4, mask, err, sizeof(err)));
	CHECK(mask[180 * w + 320] > 200);
	free(mask);
	free(img);
	eng_destroy(e);
}

int main(void)
{
	RUN(test_runtime_missing);
	char err[256] = "";
	if (!eng_runtime_load(RT_DIR, err, sizeof(err))) {
		fprintf(stderr, "runtime load failed: %s\n", err);
		return 1;
	}
	RUN(test_engine_missing_model);
	RUN(test_engine_fast_astronaut);
	RUN(test_engine_hq_cpu_astronaut);
	eng_runtime_release();
	TEST_MAIN_END("test_engine");
}
