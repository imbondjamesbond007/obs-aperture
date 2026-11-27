#include "engine.h"
#include "plat.h"
#include "testutil.h"
#include "worker.h"
#include <string.h>

static uint8_t *g_fast_img, *g_hq_img;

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

/* Waits up to timeout_ms for a new mask; returns true if one arrived. */
static bool wait_mask(struct ap_worker *wk, uint64_t *seq, uint8_t *dst, uint32_t cap, uint32_t timeout_ms)
{
	uint32_t w, h;
	uint64_t deadline = plat_now_ns() + (uint64_t)timeout_ms * 1000000ull;
	while (plat_now_ns() < deadline) {
		if (wk_fetch_mask(wk, seq, dst, cap, &w, &h))
			return true;
		plat_sleep_ms(2);
	}
	return false;
}

static void test_worker_fast_roundtrip(void)
{
	struct ap_worker_cfg cfg = {AP_ENGINE_FAST, "deps", false, false};
	struct ap_worker *wk = wk_start(&cfg);
	uint8_t mask[256 * 144];
	uint64_t seq = 0;
	char status[256];
	CHECK(wk != NULL);
	wk_submit(wk, g_fast_img, 256, 144, 256 * 4, 1);
	CHECK(wait_mask(wk, &seq, mask, sizeof(mask), 2000));
	CHECK(mask[50 * 256 + 128] > 200);
	wk_status(wk, status, sizeof(status));
	CHECK(strncmp(status, "Fast", 4) == 0);
	CHECK(wk_active_kind(wk) == AP_ENGINE_FAST);
	wk_stop(wk);
}

static void test_worker_hq_failure_falls_back(void)
{
	setenv("APERTURE_TEST_FAIL_HQ_AFTER", "2", 1);
	struct ap_worker_cfg cfg = {AP_ENGINE_HQ, "deps", false, false};
	struct ap_worker *wk = wk_start(&cfg);
	static uint8_t mask[640 * 360];
	uint64_t seq = 0;
	char status[256];
	for (int i = 1; i <= 5 && wk_active_kind(wk) == AP_ENGINE_HQ; i++) {
		wk_submit(wk, g_hq_img, 640, 360, 640 * 4, (uint64_t)i);
		wait_mask(wk, &seq, mask, sizeof(mask), 3000);
	}
	uint64_t deadline = plat_now_ns() + 3000000000ull;
	while (wk_active_kind(wk) != AP_ENGINE_FAST && plat_now_ns() < deadline)
		plat_sleep_ms(5);
	CHECK(wk_active_kind(wk) == AP_ENGINE_FAST);
	wk_status(wk, status, sizeof(status));
	CHECK(strstr(status, "using Fast") != NULL);
	/* masks keep arriving at the Fast size */
	wk_submit(wk, g_fast_img, 256, 144, 256 * 4, 100);
	CHECK(wait_mask(wk, &seq, mask, sizeof(mask), 2000));
	wk_stop(wk);
	unsetenv("APERTURE_TEST_FAIL_HQ_AFTER");
}

static void test_worker_destroy_during_run(void)
{
	struct ap_worker_cfg cfg = {AP_ENGINE_FAST, "deps", false, false};
	for (int i = 0; i < 200; i++) {
		struct ap_worker *wk = wk_start(&cfg);
		CHECK(wk != NULL);
		wk_submit(wk, g_fast_img, 256, 144, 256 * 4, 1);
		if (i % 2)
			plat_sleep_ms(1);
		wk_stop(wk);
	}
}

static void test_worker_bad_model_dir(void)
{
	struct ap_worker_cfg cfg = {AP_ENGINE_FAST, "/nonexistent", false, false};
	struct ap_worker *wk = wk_start(&cfg);
	char status[256] = "";
	CHECK(wk != NULL);
	uint64_t deadline = plat_now_ns() + 2000000000ull;
	do {
		wk_status(wk, status, sizeof(status));
		if (strncmp(status, "Error:", 6) == 0)
			break;
		plat_sleep_ms(5);
	} while (plat_now_ns() < deadline);
	CHECK(strncmp(status, "Error:", 6) == 0);
	wk_submit(wk, g_fast_img, 256, 144, 256 * 4, 1); /* harmless */
	plat_sleep_ms(20);
	wk_stop(wk);
}

static void test_worker_depth_published(void)
{
	struct ap_worker_cfg cfg = {AP_ENGINE_FAST, "deps", false, true};
	struct ap_worker *wk = wk_start(&cfg);
	static uint8_t depth[320 * 192];
	uint64_t seq = 0;
	uint32_t w = 0, h = 0;
	float focus = -1.0f;
	bool got = false;
	uint64_t deadline = plat_now_ns() + 3000000000ull;
	wk_submit(wk, g_fast_img, 256, 144, 256 * 4, 1);
	while (!got && plat_now_ns() < deadline) {
		got = wk_fetch_depth(wk, &seq, depth, sizeof(depth), &w, &h, &focus);
		plat_sleep_ms(2);
	}
	CHECK(got);
	CHECK(w == 320 && h == 192);
	CHECK(focus > 0.0f && focus <= 1.0f);
	char status[256];
	wk_status(wk, status, sizeof(status));
	CHECK(strstr(status, "depth") != NULL);
	wk_stop(wk);
}

static void test_worker_depth_bad_model_keeps_mask(void)
{
	setenv("APERTURE_TEST_DEPTH_MODEL", "nope.onnx", 1);
	struct ap_worker_cfg cfg = {AP_ENGINE_FAST, "deps", false, true};
	struct ap_worker *wk = wk_start(&cfg);
	uint8_t mask[256 * 144];
	uint64_t seq = 0;
	char status[256];
	wk_submit(wk, g_fast_img, 256, 144, 256 * 4, 1);
	CHECK(wait_mask(wk, &seq, mask, sizeof(mask), 2000));
	wk_status(wk, status, sizeof(status));
	CHECK(strstr(status, "depth off") != NULL);
	wk_stop(wk);
	unsetenv("APERTURE_TEST_DEPTH_MODEL");
}

static void test_worker_depth_disabled(void)
{
	struct ap_worker_cfg cfg = {AP_ENGINE_FAST, "deps", false, false};
	struct ap_worker *wk = wk_start(&cfg);
	uint8_t mask[256 * 144];
	static uint8_t depth[320 * 192];
	uint64_t seq = 0, dseq = 0;
	uint32_t w, h;
	float focus;
	wk_submit(wk, g_fast_img, 256, 144, 256 * 4, 1);
	CHECK(wait_mask(wk, &seq, mask, sizeof(mask), 2000));
	CHECK(!wk_fetch_depth(wk, &dseq, depth, sizeof(depth), &w, &h, &focus));
	wk_stop(wk);
}

static void test_worker_stop_async_returns_fast(void)
{
	struct ap_worker_cfg cfg = {AP_ENGINE_HQ, "deps", false, false};
	for (int i = 0; i < 5; i++) {
		struct ap_worker *wk = wk_start(&cfg); /* the worker is busy loading the HQ model (>= 50 ms) */
		wk_submit(wk, g_hq_img, 640, 360, 640 * 4, 1);
		wk_stop_async(wk);
		/* a blocking stop would only return after the load finished, leaving nothing pending */
		CHECK(wk_pending_stops() >= 1);
		CHECK(wk_wait_all_stopped(10000));
	}
	CHECK(wk_pending_stops() == 0);
}

int main(void)
{
	char err[256];
	g_fast_img = load_file("tests/data/astronaut_256x144.rgba", 256 * 144 * 4);
	g_hq_img = load_file("tests/data/astronaut_640x360.rgba", 640 * 360 * 4);
	if (!g_fast_img || !g_hq_img || !eng_runtime_load("deps/ort/linux", err, sizeof(err))) {
		fprintf(stderr, "setup failed\n");
		return 1;
	}
	RUN(test_worker_fast_roundtrip);
	RUN(test_worker_hq_failure_falls_back);
	RUN(test_worker_destroy_during_run);
	RUN(test_worker_bad_model_dir);
	RUN(test_worker_depth_published);
	RUN(test_worker_depth_bad_model_keeps_mask);
	RUN(test_worker_depth_disabled);
	RUN(test_worker_stop_async_returns_fast);
	eng_runtime_release();
	free(g_fast_img);
	free(g_hq_img);
	TEST_MAIN_END("test_worker");
}
