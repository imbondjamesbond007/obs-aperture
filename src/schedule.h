/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Per-frame decisions of the filter, kept free of OBS so they can be unit-tested. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define AP_SYNC_DETECT_INTERVAL_NS 33000000ull /* non-async sources: at most ~30 detections/s */
#define AP_STAGE_RING 3

struct ap_sched {
	bool cache_valid;
	uint64_t cached_frame;
	uint32_t cached_w, cached_h;
	bool detected_once;
	uint64_t last_detect_ns;
	uint32_t stage_n;   /* frames staged for the detector so far */
	bool rb_pending;    /* a staged frame waits to be read back */
	uint32_t rb_slot, rb_id;
};

void sched_init(struct ap_sched *s);
/* true if the result rendered earlier in this same video frame (and size) can be drawn again */
bool sched_use_cache(const struct ap_sched *s, uint64_t frame_time, uint32_t w, uint32_t h);
void sched_mark_cached(struct ap_sched *s, uint64_t frame_time, uint32_t w, uint32_t h);
void sched_invalidate(struct ap_sched *s);
/* async: detect only when the camera delivered a new frame; otherwise rate-limited. Records the detection. */
bool sched_should_detect(struct ap_sched *s, bool async, bool new_frame, uint64_t now_ns);
/* Detector readback. A frame is staged (GPU copy) during one render and read back at the next render,
 * >= 1 video frame later, so mapping never waits for the GPU and the cut-out lags only one camera frame. */
uint32_t sched_stage_slot(const struct ap_sched *s);        /* staging slot for the next frame */
void sched_staged(struct ap_sched *s, uint32_t id);          /* that slot now holds frame `id` */
bool sched_take_readback(struct ap_sched *s, uint32_t *slot, uint32_t *id); /* once per staged frame */
void sched_drop_readback(struct ap_sched *s);                /* staging surfaces recreated / engine swapped */
/* Halving chain: level 0 = full size, each next level half (min 1). */
void sched_level_sizes(uint32_t w, uint32_t h, uint32_t *lw, uint32_t *lh, int n_levels);
/* Smallest level that is at least want_w x want_h; level 0 if none is. */
int sched_pick_level(const uint32_t *lw, const uint32_t *lh, int n_levels, uint32_t want_w, uint32_t want_h);
