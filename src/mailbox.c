/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "mailbox.h"
#include <stdlib.h>
#include <string.h>

static bool ensure_cap(uint8_t **buf, size_t *cap, size_t need)
{
	if (*cap >= need)
		return true;
	uint8_t *n = realloc(*buf, need);
	if (!n)
		return false;
	*buf = n;
	*cap = need;
	return true;
}

void fs_init(struct ap_frame_slot *fs)
{
	memset(fs, 0, sizeof(*fs));
	plat_mutex_init(&fs->lock);
	plat_cond_init(&fs->cond);
}

void fs_free(struct ap_frame_slot *fs)
{
	free(fs->pending);
	free(fs->taken);
	plat_cond_destroy(&fs->cond);
	plat_mutex_destroy(&fs->lock);
	memset(fs, 0, sizeof(*fs));
}

void fs_put(struct ap_frame_slot *fs, const uint8_t *rgba, uint32_t w, uint32_t h, uint32_t stride, uint64_t ts)
{
	const size_t bytes = (size_t)stride * h;
	plat_mutex_lock(&fs->lock);
	if (!fs->stopped && ensure_cap(&fs->pending, &fs->pending_cap, bytes)) {
		memcpy(fs->pending, rgba, bytes);
		fs->pending_info.w = w;
		fs->pending_info.h = h;
		fs->pending_info.stride = stride;
		fs->pending_info.ts = ts;
		fs->has_pending = true;
		plat_cond_broadcast(&fs->cond);
	}
	plat_mutex_unlock(&fs->lock);
}

bool fs_take(struct ap_frame_slot *fs, struct ap_frame *out, uint32_t timeout_ms)
{
	const uint64_t deadline = plat_now_ns() + (uint64_t)timeout_ms * 1000000ull;
	bool got = false;
	plat_mutex_lock(&fs->lock);
	while (!fs->has_pending && !fs->stopped) {
		const uint64_t now = plat_now_ns();
		if (now >= deadline)
			break;
		uint32_t left_ms = (uint32_t)((deadline - now + 999999ull) / 1000000ull);
		plat_cond_wait_ms(&fs->cond, &fs->lock, left_ms);
	}
	if (fs->has_pending && !fs->stopped) {
		/* swap buffers so the worker owns the taken one without holding the lock */
		uint8_t *tmp = fs->taken;
		size_t tmp_cap = fs->taken_cap;
		fs->taken = fs->pending;
		fs->taken_cap = fs->pending_cap;
		fs->pending = tmp;
		fs->pending_cap = tmp_cap;
		*out = fs->pending_info;
		out->rgba = fs->taken;
		fs->has_pending = false;
		got = true;
	}
	plat_mutex_unlock(&fs->lock);
	return got;
}

void fs_stop(struct ap_frame_slot *fs)
{
	plat_mutex_lock(&fs->lock);
	fs->stopped = true;
	plat_cond_broadcast(&fs->cond);
	plat_mutex_unlock(&fs->lock);
}

bool fs_stopped(struct ap_frame_slot *fs)
{
	plat_mutex_lock(&fs->lock);
	bool s = fs->stopped;
	plat_mutex_unlock(&fs->lock);
	return s;
}

void mb_init(struct ap_mask_box *mb)
{
	memset(mb, 0, sizeof(*mb));
	plat_mutex_init(&mb->lock);
}

void mb_free(struct ap_mask_box *mb)
{
	free(mb->mask);
	plat_mutex_destroy(&mb->lock);
	memset(mb, 0, sizeof(*mb));
}

void mb_publish_aux(struct ap_mask_box *mb, const uint8_t *mask, uint32_t w, uint32_t h, float aux)
{
	const size_t bytes = (size_t)w * h;
	plat_mutex_lock(&mb->lock);
	if (ensure_cap(&mb->mask, &mb->cap, bytes)) {
		memcpy(mb->mask, mask, bytes);
		mb->w = w;
		mb->h = h;
		mb->aux = aux;
		mb->seq++;
	}
	plat_mutex_unlock(&mb->lock);
}

void mb_publish(struct ap_mask_box *mb, const uint8_t *mask, uint32_t w, uint32_t h)
{
	mb_publish_aux(mb, mask, w, h, 0.0f);
}

bool mb_try_fetch_aux(struct ap_mask_box *mb, uint64_t *seq_inout, uint8_t *dst, uint32_t cap, uint32_t *w,
		      uint32_t *h, float *aux)
{
	if (!plat_mutex_trylock(&mb->lock))
		return false;
	bool copied = false;
	if (mb->seq > *seq_inout && (size_t)mb->w * mb->h <= cap) {
		memcpy(dst, mb->mask, (size_t)mb->w * mb->h);
		*w = mb->w;
		*h = mb->h;
		if (aux)
			*aux = mb->aux;
		*seq_inout = mb->seq;
		copied = true;
	}
	plat_mutex_unlock(&mb->lock);
	return copied;
}

bool mb_try_fetch(struct ap_mask_box *mb, uint64_t *seq_inout, uint8_t *dst, uint32_t cap, uint32_t *w, uint32_t *h)
{
	return mb_try_fetch_aux(mb, seq_inout, dst, cap, w, h, NULL);
}

void mb_skip_published(struct ap_mask_box *mb, uint64_t *seq_inout)
{
	plat_mutex_lock(&mb->lock);
	if (mb->seq > *seq_inout)
		*seq_inout = mb->seq;
	plat_mutex_unlock(&mb->lock);
}
