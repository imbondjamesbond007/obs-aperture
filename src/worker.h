/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Detection worker: one thread per filter. Owns the engine; falls back from HQ to Fast on any failure. */
#pragma once
#include "engine.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct ap_worker_cfg {
	enum ap_engine_kind kind;
	const char *data_dir; /* contains models/ */
	bool use_gpu;         /* HQ via DirectML with the fp16 model; false = fp32 model on CPU (tests) */
	bool depth;           /* also estimate depth (same device as the person engine) */
};

struct ap_worker;

/* ONNX Runtime must already be loaded (eng_runtime_load). Never returns NULL unless out of memory. */
struct ap_worker *wk_start(const struct ap_worker_cfg *cfg);
/* Frames must be exactly eng_input_size(wk_active_kind()); others are ignored. Never blocks for long. */
/* Marks the masks and depth maps published so far as seen (resume after an idle stretch: they are stale). */
void wk_skip_published(struct ap_worker *wk, uint64_t *mask_seq, uint64_t *depth_seq);
void wk_submit(struct ap_worker *wk, const uint8_t *rgba, uint32_t w, uint32_t h, uint32_t stride, uint64_t ts);
/* Never blocks. true if a mask newer than *seq was copied. */
bool wk_fetch_mask(struct ap_worker *wk, uint64_t *seq, uint8_t *dst, uint32_t cap, uint32_t *w, uint32_t *h);
/* Never blocks. true if a depth map (0..255, larger = nearer) newer than *seq was copied; focus = subject depth 0..1. */
bool wk_fetch_depth(struct ap_worker *wk, uint64_t *seq, uint8_t *dst, uint32_t cap, uint32_t *w, uint32_t *h,
		    float *focus);
enum ap_engine_kind wk_active_kind(struct ap_worker *wk);
/* "Fast (CPU) · 1.6 ms", "High Quality (GPU) · 3.1 ms", "High Quality unavailable (...) — using Fast · ...",
 * or "Error: ...". */
void wk_status(struct ap_worker *wk, char *buf, size_t len);
/* Stops and joins the thread, frees everything. */
void wk_stop(struct ap_worker *wk);
/* Signals stop and returns at once; a background thread joins and frees. */
void wk_stop_async(struct ap_worker *wk);
/* Number of wk_stop_async calls still finishing. */
int wk_pending_stops(void);
/* Waits up to timeout_ms for all async stops to finish (call before unloading the module). */
bool wk_wait_all_stopped(uint32_t timeout_ms);
