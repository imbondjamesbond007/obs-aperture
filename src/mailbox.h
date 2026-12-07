/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Hand-off between the graphics thread and the detection worker.
 * Frame slot: latest frame wins, the worker blocks on it.
 * Mask box: the worker publishes, the graphics thread only ever try-locks. */
#pragma once
#include "plat.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct ap_frame {
	uint8_t *rgba;
	uint32_t w, h, stride;
	uint64_t ts;
};

struct ap_frame_slot {
	plat_mutex_t lock;
	plat_cond_t cond;
	uint8_t *pending, *taken;
	size_t pending_cap, taken_cap;
	struct ap_frame pending_info;
	bool has_pending;
	bool stopped;
};

void fs_init(struct ap_frame_slot *fs);
void fs_free(struct ap_frame_slot *fs);
/* Copies the frame; replaces any frame the worker has not taken yet. */
void fs_put(struct ap_frame_slot *fs, const uint8_t *rgba, uint32_t w, uint32_t h, uint32_t stride, uint64_t ts);
/* Waits up to timeout_ms for a frame. false on timeout or after fs_stop.
 * out->rgba stays valid until the next fs_take on this slot. */
bool fs_take(struct ap_frame_slot *fs, struct ap_frame *out, uint32_t timeout_ms);
void fs_stop(struct ap_frame_slot *fs);
bool fs_stopped(struct ap_frame_slot *fs);

struct ap_mask_box {
	plat_mutex_t lock;
	uint8_t *mask;
	size_t cap;
	uint32_t w, h;
	uint64_t seq;
	float aux;
};

void mb_init(struct ap_mask_box *mb);
void mb_free(struct ap_mask_box *mb);
void mb_publish(struct ap_mask_box *mb, const uint8_t *mask, uint32_t w, uint32_t h);
void mb_publish_aux(struct ap_mask_box *mb, const uint8_t *mask, uint32_t w, uint32_t h, float aux);
bool mb_try_fetch_aux(struct ap_mask_box *mb, uint64_t *seq_inout, uint8_t *dst, uint32_t cap, uint32_t *w,
		      uint32_t *h, float *aux);
/* Marks every mask published so far as seen (*seq_inout = latest seq): only a later one will be fetched. */
void mb_skip_published(struct ap_mask_box *mb, uint64_t *seq_inout);
/* Never blocks. true only if a mask newer than *seq_inout was copied into dst (cap bytes). */
bool mb_try_fetch(struct ap_mask_box *mb, uint64_t *seq_inout, uint8_t *dst, uint32_t cap, uint32_t *w, uint32_t *h);
