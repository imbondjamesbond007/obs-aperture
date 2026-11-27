/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "prepost.h"
#include <math.h>
#include <string.h>

uint16_t pp_f32_to_f16(float v)
{
	uint32_t x;
	memcpy(&x, &v, sizeof(x));
	const uint32_t sign = (x >> 16) & 0x8000u;
	const uint32_t fexp = (x >> 23) & 0xffu;
	uint32_t mant = x & 0x7fffffu;

	if (fexp == 0xffu) /* inf / nan */
		return (uint16_t)(sign | 0x7c00u | (mant ? 0x200u : 0u));

	const int32_t exp = (int32_t)fexp - 127 + 15;
	if (exp >= 31) /* overflow -> inf */
		return (uint16_t)(sign | 0x7c00u);

	if (exp <= 0) { /* subnormal half or zero */
		if (exp < -10)
			return (uint16_t)sign;
		mant |= 0x800000u;
		const uint32_t shift = (uint32_t)(14 - exp);
		uint32_t half = mant >> shift;
		const uint32_t rem = mant & ((1u << shift) - 1u);
		const uint32_t halfway = 1u << (shift - 1u);
		if (rem > halfway || (rem == halfway && (half & 1u)))
			half++;
		return (uint16_t)(sign | half);
	}

	uint32_t half = sign | ((uint32_t)exp << 10) | (mant >> 13);
	const uint32_t rem = mant & 0x1fffu;
	if (rem > 0x1000u || (rem == 0x1000u && (half & 1u)))
		half++; /* a carry into the exponent is the correct rounding */
	return (uint16_t)half;
}

float pp_f16_to_f32(uint16_t h)
{
	const uint32_t sign = ((uint32_t)h & 0x8000u) << 16;
	uint32_t exp = ((uint32_t)h >> 10) & 0x1fu;
	uint32_t mant = (uint32_t)h & 0x3ffu;
	uint32_t x;

	if (exp == 0) {
		if (mant == 0) {
			x = sign;
		} else { /* normalise subnormal */
			exp = 127 - 15 + 1;
			while (!(mant & 0x400u)) {
				mant <<= 1;
				exp--;
			}
			mant &= 0x3ffu;
			x = sign | (exp << 23) | (mant << 13);
		}
	} else if (exp == 31) {
		x = sign | 0x7f800000u | (mant << 13);
	} else {
		x = sign | ((exp - 15 + 127) << 23) | (mant << 13);
	}
	float f;
	memcpy(&f, &x, sizeof(f));
	return f;
}

static const float k_inv255 = 1.0f / 255.0f;

void pp_rgba_to_nhwc_f32(const uint8_t *rgba, uint32_t stride, uint32_t w, uint32_t h, float *out)
{
	for (uint32_t y = 0; y < h; y++) {
		const uint8_t *row = rgba + (size_t)y * stride;
		for (uint32_t x = 0; x < w; x++) {
			*out++ = row[x * 4 + 0] * k_inv255;
			*out++ = row[x * 4 + 1] * k_inv255;
			*out++ = row[x * 4 + 2] * k_inv255;
		}
	}
}

void pp_rgba_to_nchw_f32(const uint8_t *rgba, uint32_t stride, uint32_t w, uint32_t h, float *out)
{
	const size_t plane = (size_t)w * h;
	for (uint32_t y = 0; y < h; y++) {
		const uint8_t *row = rgba + (size_t)y * stride;
		for (uint32_t x = 0; x < w; x++) {
			const size_t i = (size_t)y * w + x;
			out[i] = row[x * 4 + 0] * k_inv255;
			out[plane + i] = row[x * 4 + 1] * k_inv255;
			out[2 * plane + i] = row[x * 4 + 2] * k_inv255;
		}
	}
}

void pp_rgba_to_nchw_f16(const uint8_t *rgba, uint32_t stride, uint32_t w, uint32_t h, uint16_t *out)
{
	uint16_t lut[256];
	for (int i = 0; i < 256; i++)
		lut[i] = pp_f32_to_f16(i * k_inv255);
	const size_t plane = (size_t)w * h;
	for (uint32_t y = 0; y < h; y++) {
		const uint8_t *row = rgba + (size_t)y * stride;
		for (uint32_t x = 0; x < w; x++) {
			const size_t i = (size_t)y * w + x;
			out[i] = lut[row[x * 4 + 0]];
			out[plane + i] = lut[row[x * 4 + 1]];
			out[2 * plane + i] = lut[row[x * 4 + 2]];
		}
	}
}

static uint8_t unit_to_byte(float p)
{
	if (!(p > 0.0f)) /* also catches NaN */
		return 0;
	if (p >= 1.0f)
		return 255;
	return (uint8_t)lrintf(p * 255.0f);
}

void pp_logits2_to_mask(const float *logits, uint32_t n, uint8_t *mask)
{
	for (uint32_t i = 0; i < n; i++) {
		const float d = logits[2 * i] - logits[2 * i + 1]; /* background - person */
		mask[i] = unit_to_byte(1.0f / (1.0f + expf(d)));
	}
}

void pp_f16_to_mask(const uint16_t *pha, uint32_t n, uint8_t *mask)
{
	for (uint32_t i = 0; i < n; i++)
		mask[i] = unit_to_byte(pp_f16_to_f32(pha[i]));
}

void pp_f32_to_mask(const float *pha, uint32_t n, uint8_t *mask)
{
	for (uint32_t i = 0; i < n; i++)
		mask[i] = unit_to_byte(pha[i]);
}

static float clampf(float v, float lo, float hi)
{
	return v < lo ? lo : (v > hi ? hi : v);
}

void pp_resize_rgba_bilinear(const uint8_t *src, uint32_t sw, uint32_t sh, uint32_t sstride, uint8_t *dst, uint32_t dw,
			     uint32_t dh)
{
	const float sx_scale = (float)sw / (float)dw, sy_scale = (float)sh / (float)dh;
	for (uint32_t y = 0; y < dh; y++) {
		const float sy = clampf(((float)y + 0.5f) * sy_scale - 0.5f, 0.0f, (float)(sh - 1));
		const uint32_t y0 = (uint32_t)sy, y1 = y0 + 1 < sh ? y0 + 1 : y0;
		const float fy = sy - (float)y0;
		for (uint32_t x = 0; x < dw; x++) {
			const float sx = clampf(((float)x + 0.5f) * sx_scale - 0.5f, 0.0f, (float)(sw - 1));
			const uint32_t x0 = (uint32_t)sx, x1 = x0 + 1 < sw ? x0 + 1 : x0;
			const float fx = sx - (float)x0;
			const uint8_t *p00 = src + (size_t)y0 * sstride + x0 * 4, *p01 = src + (size_t)y0 * sstride + x1 * 4;
			const uint8_t *p10 = src + (size_t)y1 * sstride + x0 * 4, *p11 = src + (size_t)y1 * sstride + x1 * 4;
			uint8_t *d = dst + ((size_t)y * dw + x) * 4;
			for (int c = 0; c < 4; c++) {
				const float top = p00[c] + (p01[c] - p00[c]) * fx;
				const float bot = p10[c] + (p11[c] - p10[c]) * fx;
				d[c] = (uint8_t)(top + (bot - top) * fy + 0.5f);
			}
		}
	}
}

void pp_rgba_to_nchw_f32_255(const uint8_t *rgba, uint32_t stride, uint32_t w, uint32_t h, float *out)
{
	const size_t plane = (size_t)w * h;
	for (uint32_t y = 0; y < h; y++) {
		const uint8_t *row = rgba + (size_t)y * stride;
		for (uint32_t x = 0; x < w; x++) {
			const size_t i = (size_t)y * w + x;
			out[i] = row[x * 4 + 0];
			out[plane + i] = row[x * 4 + 1];
			out[2 * plane + i] = row[x * 4 + 2];
		}
	}
}

void pp_minmax(const float *v, uint32_t n, float *lo, float *hi)
{
	float a = n ? v[0] : 0.0f, b = a;
	for (uint32_t i = 1; i < n; i++) {
		if (v[i] < a)
			a = v[i];
		if (v[i] > b)
			b = v[i];
	}
	*lo = a;
	*hi = b;
}

void pp_depth_to_u8(const float *v, uint32_t n, float lo, float hi, uint8_t *out)
{
	const float range = hi - lo > 1e-6f ? hi - lo : 1e-6f;
	for (uint32_t i = 0; i < n; i++)
		out[i] = unit_to_byte((v[i] - lo) / range);
}

float pp_focus_depth(const uint8_t *depth, uint32_t dw, uint32_t dh, const uint8_t *mask, uint32_t mw, uint32_t mh,
		     float fallback)
{
	uint64_t sum = 0, count = 0;
	for (uint32_t y = 0; y < dh; y++) {
		const uint32_t my = (uint32_t)(((uint64_t)y * mh) / dh);
		for (uint32_t x = 0; x < dw; x++) {
			const uint32_t mx = (uint32_t)(((uint64_t)x * mw) / dw);
			if (mask[(size_t)my * mw + mx] >= 128) {
				sum += depth[(size_t)y * dw + x];
				count++;
			}
		}
	}
	return count ? (float)sum / ((float)count * 255.0f) : fallback;
}
