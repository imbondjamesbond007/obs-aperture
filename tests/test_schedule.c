#include "schedule.h"
#include "testutil.h"

static void test_cache_same_frame(void)
{
	struct ap_sched s;
	sched_init(&s);
	CHECK(!sched_use_cache(&s, 100, 4, 4));
	sched_mark_cached(&s, 100, 4, 4);
	CHECK(sched_use_cache(&s, 100, 4, 4));
	CHECK(!sched_use_cache(&s, 101, 4, 4)); /* next frame renders again */
	CHECK(!sched_use_cache(&s, 100, 8, 8)); /* size changed */
	sched_invalidate(&s);
	CHECK(!sched_use_cache(&s, 100, 4, 4));
}

static void test_detect_async(void)
{
	struct ap_sched s;
	sched_init(&s);
	CHECK(!sched_should_detect(&s, true, false, 0));
	CHECK(sched_should_detect(&s, true, true, 1000));
}

static void test_detect_sync_rate(void)
{
	struct ap_sched s;
	sched_init(&s);
	CHECK(sched_should_detect(&s, false, false, 1000000000ull));
	CHECK(!sched_should_detect(&s, false, false, 1010000000ull)); /* +10 ms */
	CHECK(sched_should_detect(&s, false, false, 1034000000ull));  /* +34 ms */
}

static void test_readback_next_render(void)
{
	/* A frame staged for the detector is read back at the very next render (>= 1 video frame later,
	 * so the GPU copy is done and mapping does not stall), not at the next camera frame: that kept
	 * the cut-out 1-2 camera frames behind a moving head. */
	struct ap_sched s;
	sched_init(&s);
	uint32_t slot = 99, id = 99;
	CHECK(!sched_take_readback(&s, &slot, &id)); /* nothing staged yet */
	CHECK(sched_stage_slot(&s) == 0);
	sched_staged(&s, 7);                         /* render N: detection 7 copied into slot 0 */
	CHECK(sched_take_readback(&s, &slot, &id));  /* render N+1: read it, no new camera frame needed */
	CHECK(slot == 0 && id == 7);
	CHECK(!sched_take_readback(&s, &slot, &id)); /* each staged frame is read once */
	CHECK(sched_stage_slot(&s) == 1);            /* the next frame goes to another slot */
	sched_staged(&s, 8);
	sched_drop_readback(&s);                     /* e.g. the staging surfaces were recreated */
	CHECK(!sched_take_readback(&s, &slot, &id));
}

static void test_pick_level(void)
{
	const uint32_t w4k[4] = {3840, 1920, 960, 480}, h4k[4] = {2160, 1080, 540, 270};
	CHECK(sched_pick_level(w4k, h4k, 4, 256, 144) == 3);
	CHECK(sched_pick_level(w4k, h4k, 4, 640, 360) == 2);
	const uint32_t w1080[4] = {1920, 960, 480, 240}, h1080[4] = {1080, 540, 270, 135};
	CHECK(sched_pick_level(w1080, h1080, 4, 256, 144) == 2);
	const uint32_t wtiny[2] = {200, 100}, htiny[2] = {100, 50};
	CHECK(sched_pick_level(wtiny, htiny, 2, 256, 144) == 0); /* nothing big enough: use the largest */
}

static void test_level_sizes(void)
{
	uint32_t w[4], h[4];
	sched_level_sizes(3840, 2160, w, h, 4);
	CHECK(w[0] == 3840 && h[0] == 2160 && w[1] == 1920 && w[3] == 480 && h[3] == 270);
	sched_level_sizes(3, 1, w, h, 4);
	CHECK(w[3] >= 1 && h[3] >= 1); /* never zero */
}

int main(void)
{
	RUN(test_cache_same_frame);
	RUN(test_detect_async);
	RUN(test_detect_sync_rate);
	RUN(test_readback_next_render);
	RUN(test_pick_level);
	RUN(test_level_sizes);
	TEST_MAIN_END("test_schedule");
}
