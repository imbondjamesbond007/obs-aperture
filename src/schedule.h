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
};

void sched_init(struct ap_sched *s);
/* true if the result rendered earlier in this same video frame (and size) can be drawn again */
bool sched_use_cache(const struct ap_sched *s, uint64_t frame_time, uint32_t w, uint32_t h);
void sched_mark_cached(struct ap_sched *s, uint64_t frame_time, uint32_t w, uint32_t h);
void sched_invalidate(struct ap_sched *s);
/* async: detect only when the camera delivered a new frame; otherwise rate-limited. Records the detection. */
bool sched_should_detect(struct ap_sched *s, bool async, bool new_frame, uint64_t now_ns);
/* n = number of detections so far. Write slot n%3; read the slot written one detection ago (>= 16 ms old). */
void sched_ring_slots(uint32_t n, uint32_t *write_slot, uint32_t *read_slot, bool *read_valid);
/* Halving chain: level 0 = full size, each next level half (min 1). */
void sched_level_sizes(uint32_t w, uint32_t h, uint32_t *lw, uint32_t *lh, int n_levels);
/* Smallest level that is at least want_w x want_h; level 0 if none is. */
int sched_pick_level(const uint32_t *lw, const uint32_t *lh, int n_levels, uint32_t want_w, uint32_t want_h);
