#include "mailbox.h"
#include "plat.h"
#include "testutil.h"
#include <stdatomic.h>
#include <string.h>

static uint8_t g_px[4 * 4 * 4];

static void test_latest_wins(void)
{
	struct ap_frame_slot fs;
	struct ap_frame f;
	fs_init(&fs);
	fs_put(&fs, g_px, 4, 4, 16, 1);
	fs_put(&fs, g_px, 4, 4, 16, 2);
	fs_put(&fs, g_px, 4, 4, 16, 3);
	CHECK(fs_take(&fs, &f, 100));
	CHECK(f.ts == 3);
	CHECK(f.w == 4 && f.h == 4 && f.stride == 16);
	uint64_t t0 = plat_now_ns();
	CHECK(!fs_take(&fs, &f, 10));
	CHECK(plat_now_ns() - t0 >= 9000000ull);
	fs_free(&fs);
}

struct stop_ctx {
	struct ap_frame_slot *fs;
	bool result;
	uint64_t returned_ns;
};

static void *stop_thread(void *arg)
{
	struct stop_ctx *c = arg;
	struct ap_frame f;
	c->result = fs_take(c->fs, &f, 5000);
	c->returned_ns = plat_now_ns();
	return NULL;
}

static void test_stop_unblocks(void)
{
	struct ap_frame_slot fs;
	struct stop_ctx c = {&fs, true, 0};
	plat_thread_t t;
	fs_init(&fs);
	CHECK(plat_thread_create(&t, stop_thread, &c));
	plat_sleep_ms(50);
	uint64_t stop_at = plat_now_ns();
	fs_stop(&fs);
	plat_thread_join(t);
	CHECK(!c.result);
	CHECK(c.returned_ns - stop_at < 100000000ull);
	fs_free(&fs);
}

static void test_mask_seq(void)
{
	struct ap_mask_box mb;
	uint8_t m1[6] = {1, 2, 3, 4, 5, 6}, m2[6] = {9, 9, 9, 9, 9, 9}, dst[6] = {0};
	uint64_t seq = 0;
	uint32_t w = 0, h = 0;
	mb_init(&mb);
	mb_publish(&mb, m1, 3, 2);
	mb_publish(&mb, m2, 3, 2);
	CHECK(mb_try_fetch(&mb, &seq, dst, sizeof(dst), &w, &h));
	CHECK(seq == 2);
	CHECK(w == 3 && h == 2);
	CHECK(memcmp(dst, m2, 6) == 0);
	CHECK(!mb_try_fetch(&mb, &seq, dst, sizeof(dst), &w, &h));
	/* too small a destination is refused, not overflowed */
	uint8_t small[2];
	uint64_t seq0 = 0;
	CHECK(!mb_try_fetch(&mb, &seq0, small, sizeof(small), &w, &h));
	mb_free(&mb);
}

static void test_mask_aux(void)
{
	struct ap_mask_box mb;
	uint8_t m[2] = {1, 2}, dst[2];
	uint64_t seq = 0;
	uint32_t w, h;
	float aux = 0.0f;
	mb_init(&mb);
	mb_publish_aux(&mb, m, 2, 1, 0.75f);
	CHECK(mb_try_fetch_aux(&mb, &seq, dst, sizeof(dst), &w, &h, &aux));
	CHECK(aux == 0.75f && seq == 1);
	mb_free(&mb);
}

static void test_try_fetch_never_blocks(void)
{
	struct ap_mask_box mb;
	uint8_t m[4] = {1, 2, 3, 4}, dst[4];
	uint64_t seq = 0;
	uint32_t w, h;
	mb_init(&mb);
	mb_publish(&mb, m, 2, 2);
	plat_mutex_lock(&mb.lock); /* simulate the worker holding the box */
	uint64_t t0 = plat_now_ns();
	CHECK(!mb_try_fetch(&mb, &seq, dst, sizeof(dst), &w, &h));
	CHECK(plat_now_ns() - t0 < 1000000ull);
	plat_mutex_unlock(&mb.lock);
	CHECK(mb_try_fetch(&mb, &seq, dst, sizeof(dst), &w, &h));
	mb_free(&mb);
}

#define STRESS_N 10000
struct stress_ctx {
	struct ap_frame_slot *fs;
	_Atomic uint64_t last_ts;
};

static void *stress_consumer(void *arg)
{
	struct stress_ctx *c = arg;
	struct ap_frame f;
	for (;;) {
		if (fs_take(c->fs, &f, 50)) {
			CHECK(f.ts > atomic_load(&c->last_ts)); /* never goes backwards */
			atomic_store(&c->last_ts, f.ts);
		} else if (fs_stopped(c->fs)) {
			break;
		}
	}
	return NULL;
}

static void test_stress(void)
{
	struct ap_frame_slot fs;
	struct stress_ctx c;
	c.fs = &fs;
	atomic_init(&c.last_ts, 0);
	plat_thread_t t;
	fs_init(&fs);
	CHECK(plat_thread_create(&t, stress_consumer, &c));
	for (uint64_t i = 1; i <= STRESS_N; i++)
		fs_put(&fs, g_px, (uint32_t)(1 + i % 4), 4, 16, i);
	uint64_t deadline = plat_now_ns() + 2000000000ull;
	while (atomic_load(&c.last_ts) != STRESS_N && plat_now_ns() < deadline)
		plat_sleep_ms(1);
	fs_stop(&fs);
	plat_thread_join(t);
	CHECK(atomic_load(&c.last_ts) == STRESS_N);
	fs_free(&fs);
}

static void test_skip_published(void)
{
	/* resuming after an idle stretch: whatever was published before (an old cut-out) must not be taken */
	struct ap_mask_box mb;
	uint8_t m[16] = {0}, dst[16];
	uint32_t w, h;
	uint64_t seq = 0;
	mb_init(&mb);
	mb_publish(&mb, m, 4, 4);
	mb_publish(&mb, m, 4, 4);
	mb_skip_published(&mb, &seq);
	CHECK(seq == 2);
	CHECK(!mb_try_fetch(&mb, &seq, dst, sizeof(dst), &w, &h));
	mb_publish(&mb, m, 4, 4);
	CHECK(mb_try_fetch(&mb, &seq, dst, sizeof(dst), &w, &h));
	mb_free(&mb);
}

int main(void)
{
	memset(g_px, 7, sizeof(g_px));
	RUN(test_latest_wins);
	RUN(test_stop_unblocks);
	RUN(test_mask_seq);
	RUN(test_mask_aux);
	RUN(test_try_fetch_never_blocks);
	RUN(test_stress);
	RUN(test_skip_published);
	TEST_MAIN_END("test_mailbox");
}
