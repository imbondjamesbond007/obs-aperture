/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "schedule.h"
#include <string.h>

void sched_init(struct ap_sched *s)
{
	memset(s, 0, sizeof(*s));
}

bool sched_use_cache(const struct ap_sched *s, uint64_t frame_time, uint32_t w, uint32_t h)
{
	return s->cache_valid && s->cached_frame == frame_time && s->cached_w == w && s->cached_h == h;
}

void sched_mark_cached(struct ap_sched *s, uint64_t frame_time, uint32_t w, uint32_t h)
{
	s->cache_valid = true;
	s->cached_frame = frame_time;
	s->cached_w = w;
	s->cached_h = h;
}

void sched_invalidate(struct ap_sched *s)
{
	s->cache_valid = false;
}

bool sched_should_detect(struct ap_sched *s, bool async, bool new_frame, uint64_t now_ns)
{
	bool go;
	if (async)
		go = new_frame;
	else
		go = !s->detected_once || now_ns - s->last_detect_ns >= AP_SYNC_DETECT_INTERVAL_NS;
	if (go) {
		s->detected_once = true;
		s->last_detect_ns = now_ns;
	}
	return go;
}

void sched_ring_slots(uint32_t n, uint32_t *write_slot, uint32_t *read_slot, bool *read_valid)
{
	*write_slot = n % AP_STAGE_RING;
	*read_slot = (n + AP_STAGE_RING - 1) % AP_STAGE_RING;
	*read_valid = n >= 1;
}

void sched_level_sizes(uint32_t w, uint32_t h, uint32_t *lw, uint32_t *lh, int n_levels)
{
	for (int i = 0; i < n_levels; i++) {
		lw[i] = w ? w : 1;
		lh[i] = h ? h : 1;
		w = w / 2;
		h = h / 2;
	}
}

int sched_pick_level(const uint32_t *lw, const uint32_t *lh, int n_levels, uint32_t want_w, uint32_t want_h)
{
	int best = 0;
	for (int i = 0; i < n_levels; i++)
		if (lw[i] >= want_w && lh[i] >= want_h)
			best = i;
	return best;
}
