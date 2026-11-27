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
