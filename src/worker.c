/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "worker.h"
#include "mailbox.h"
#include "plat.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TIMING_WINDOW 30

struct ap_worker {
	struct ap_worker_cfg cfg;
	char data_dir[1024];
	plat_thread_t thread;
	bool thread_ok;
	struct ap_frame_slot slot;
	struct ap_mask_box box;

	/* worker-thread only */
	struct ap_engine *engine;
	uint8_t *mask;
	uint32_t hq_runs;
	int fail_hq_after; /* test hook, -1 = off */

	/* shared, under status_lock */
	plat_mutex_t status_lock;
	enum ap_engine_kind active;
	bool have_engine;
	char fallback_reason[512];
	char error[512];
	double ms[TIMING_WINDOW];
	int ms_count, ms_next;
};

static void model_path(const struct ap_worker *wk, enum ap_engine_kind kind, char *out, size_t len)
{
	const char *file = kind == AP_ENGINE_FAST ? "mediapipe.onnx"
				: (wk->cfg.use_gpu ? "rvm_mobilenetv3_fp16.onnx" : "rvm_mobilenetv3_fp32.onnx");
	snprintf(out, len, "%s/models/%s", wk->data_dir, file);
}

static void set_status(struct ap_worker *wk, enum ap_engine_kind active, bool have_engine, const char *fallback,
		       const char *error)
{
	plat_mutex_lock(&wk->status_lock);
	wk->active = active;
	wk->have_engine = have_engine;
	if (fallback)
		snprintf(wk->fallback_reason, sizeof(wk->fallback_reason), "%s", fallback);
	snprintf(wk->error, sizeof(wk->error), "%s", error ? error : "");
	wk->ms_count = wk->ms_next = 0;
	plat_mutex_unlock(&wk->status_lock);
}

static bool start_engine(struct ap_worker *wk, enum ap_engine_kind kind)
{
	char path[1200], err[512] = "";
	free(wk->mask);
	wk->mask = NULL;
	eng_destroy(wk->engine);
	wk->engine = NULL;
	wk->hq_runs = 0;

	model_path(wk, kind, path, sizeof(path));
	wk->engine = eng_create(kind, path, kind == AP_ENGINE_HQ && wk->cfg.use_gpu, err, sizeof(err));
	if (wk->engine) {
		uint32_t w, h;
		eng_input_size(kind, &w, &h);
		wk->mask = malloc((size_t)w * h);
	}
	if (wk->engine && wk->mask) {
		set_status(wk, kind, true, NULL, NULL);
		return true;
	}
	eng_destroy(wk->engine);
	wk->engine = NULL;
	if (kind == AP_ENGINE_HQ) {
		/* fall back to Fast and remember why */
		set_status(wk, AP_ENGINE_FAST, false, err[0] ? err : "out of memory", NULL);
		return start_engine(wk, AP_ENGINE_FAST);
	}
	set_status(wk, AP_ENGINE_FAST, false, NULL, err[0] ? err : "out of memory");
	return false;
}

static void record_ms(struct ap_worker *wk, double ms)
{
	plat_mutex_lock(&wk->status_lock);
	wk->ms[wk->ms_next] = ms;
	wk->ms_next = (wk->ms_next + 1) % TIMING_WINDOW;
	if (wk->ms_count < TIMING_WINDOW)
		wk->ms_count++;
	wk->error[0] = '\0';
	plat_mutex_unlock(&wk->status_lock);
}

static void *worker_main(void *arg)
{
	struct ap_worker *wk = arg;
	struct ap_frame f;
	start_engine(wk, wk->cfg.kind);

	while (!fs_stopped(&wk->slot)) {
		if (!fs_take(&wk->slot, &f, 100) || !wk->engine)
			continue;
		const enum ap_engine_kind kind = wk_active_kind(wk);
		uint32_t ew, eh;
		eng_input_size(kind, &ew, &eh);
		if (f.w != ew || f.h != eh)
			continue; /* frame prepared for the other engine (e.g. just after a fallback) */

		char err[512] = "";
		const uint64_t t0 = plat_now_ns();
		bool ok = eng_run(wk->engine, f.rgba, f.stride, wk->mask, err, sizeof(err));
		if (ok && kind == AP_ENGINE_HQ && wk->fail_hq_after >= 0 && wk->hq_runs++ >= (uint32_t)wk->fail_hq_after) {
			ok = false;
			snprintf(err, sizeof(err), "injected failure");
		}
		if (ok) {
			mb_publish(&wk->box, wk->mask, ew, eh);
			record_ms(wk, (double)(plat_now_ns() - t0) / 1e6);
		} else if (kind == AP_ENGINE_HQ) {
			set_status(wk, AP_ENGINE_FAST, false, err, NULL);
			start_engine(wk, AP_ENGINE_FAST);
		} else {
			plat_mutex_lock(&wk->status_lock);
			snprintf(wk->error, sizeof(wk->error), "%s", err);
			plat_mutex_unlock(&wk->status_lock);
		}
	}
	eng_destroy(wk->engine);
	wk->engine = NULL;
	return NULL;
}

struct ap_worker *wk_start(const struct ap_worker_cfg *cfg)
{
	struct ap_worker *wk = calloc(1, sizeof(*wk));
	if (!wk)
		return NULL;
	wk->cfg = *cfg;
	snprintf(wk->data_dir, sizeof(wk->data_dir), "%s", cfg->data_dir ? cfg->data_dir : ".");
	wk->cfg.data_dir = wk->data_dir;
	wk->active = cfg->kind;
	const char *hook = getenv("APERTURE_TEST_FAIL_HQ_AFTER");
	wk->fail_hq_after = hook ? atoi(hook) : -1;
	plat_mutex_init(&wk->status_lock);
	fs_init(&wk->slot);
	mb_init(&wk->box);
	wk->thread_ok = plat_thread_create(&wk->thread, worker_main, wk);
	if (!wk->thread_ok)
		set_status(wk, cfg->kind, false, NULL, "could not start the worker thread");
	return wk;
}

void wk_submit(struct ap_worker *wk, const uint8_t *rgba, uint32_t w, uint32_t h, uint32_t stride, uint64_t ts)
{
	if (wk && wk->thread_ok)
		fs_put(&wk->slot, rgba, w, h, stride, ts);
}

bool wk_fetch_mask(struct ap_worker *wk, uint64_t *seq, uint8_t *dst, uint32_t cap, uint32_t *w, uint32_t *h)
{
	return wk && mb_try_fetch(&wk->box, seq, dst, cap, w, h);
}

enum ap_engine_kind wk_active_kind(struct ap_worker *wk)
{
	plat_mutex_lock(&wk->status_lock);
	enum ap_engine_kind k = wk->active;
	plat_mutex_unlock(&wk->status_lock);
	return k;
}

void wk_status(struct ap_worker *wk, char *buf, size_t len)
{
	plat_mutex_lock(&wk->status_lock);
	if (!wk->have_engine && wk->error[0]) {
		snprintf(buf, len, "Error: %s", wk->error);
	} else {
		char timing[64];
		if (wk->ms_count) {
			double sum = 0;
			for (int i = 0; i < wk->ms_count; i++)
				sum += wk->ms[i];
			snprintf(timing, sizeof(timing), " \xC2\xB7 %.1f ms", sum / wk->ms_count);
		} else {
			snprintf(timing, sizeof(timing), " \xC2\xB7 starting");
		}
		if (wk->active == AP_ENGINE_HQ)
			snprintf(buf, len, "High Quality (%s)%s", wk->cfg.use_gpu ? "GPU" : "CPU", timing);
		else if (wk->fallback_reason[0])
			snprintf(buf, len, "High Quality unavailable (%s) \xE2\x80\x94 using Fast%s", wk->fallback_reason,
				 timing);
		else
			snprintf(buf, len, "Fast (CPU)%s", timing);
		if (wk->error[0]) {
			size_t used = strlen(buf);
			if (used < len)
				snprintf(buf + used, len - used, " (last error: %s)", wk->error);
		}
	}
	plat_mutex_unlock(&wk->status_lock);
}

static plat_mutex_t g_reap_lock = PLAT_MUTEX_STATIC_INIT;
static int g_reap_pending;

static void *reaper_main(void *arg)
{
	wk_stop(arg);
	plat_mutex_lock(&g_reap_lock);
	g_reap_pending--;
	plat_mutex_unlock(&g_reap_lock);
	return NULL;
}

void wk_stop_async(struct ap_worker *wk)
{
	if (!wk)
		return;
	fs_stop(&wk->slot); /* the worker exits its loop as soon as it can */
	plat_thread_t t;
	plat_mutex_lock(&g_reap_lock);
	g_reap_pending++;
	plat_mutex_unlock(&g_reap_lock);
	if (plat_thread_create(&t, reaper_main, wk)) {
		plat_thread_detach(t);
	} else {
		plat_mutex_lock(&g_reap_lock);
		g_reap_pending--;
		plat_mutex_unlock(&g_reap_lock);
		wk_stop(wk); /* could not hand off: stop inline */
	}
}

int wk_pending_stops(void)
{
	plat_mutex_lock(&g_reap_lock);
	int n = g_reap_pending;
	plat_mutex_unlock(&g_reap_lock);
	return n;
}

bool wk_wait_all_stopped(uint32_t timeout_ms)
{
	const uint64_t deadline = plat_now_ns() + (uint64_t)timeout_ms * 1000000ull;
	while (wk_pending_stops() > 0) {
		if (plat_now_ns() >= deadline)
			return false;
		plat_sleep_ms(5);
	}
	return true;
}

void wk_stop(struct ap_worker *wk)
{
	if (!wk)
		return;
	fs_stop(&wk->slot);
	if (wk->thread_ok)
		plat_thread_join(wk->thread);
	eng_destroy(wk->engine);
	free(wk->mask);
	mb_free(&wk->box);
	fs_free(&wk->slot);
	plat_mutex_destroy(&wk->status_lock);
	free(wk);
}
