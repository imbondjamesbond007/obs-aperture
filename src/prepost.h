/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Model input/output conversions. Input pixels are RGBA bytes (OBS GS_RGBA). */
#pragma once
#include <stdint.h>

uint16_t pp_f32_to_f16(float v);
float pp_f16_to_f32(uint16_t h);

/* RGBA -> NHWC float RGB in [0,1] (MediaPipe). out has w*h*3 floats. */
void pp_rgba_to_nhwc_f32(const uint8_t *rgba, uint32_t stride, uint32_t w, uint32_t h, float *out);
/* RGBA -> NCHW fp16 RGB in [0,1] (RVM). out has 3*w*h halves. */
void pp_rgba_to_nchw_f16(const uint8_t *rgba, uint32_t stride, uint32_t w, uint32_t h, uint16_t *out);
/* RGBA -> NCHW float RGB in [0,1] (RVM fp32 test path). out has 3*w*h floats. */
void pp_rgba_to_nchw_f32(const uint8_t *rgba, uint32_t stride, uint32_t w, uint32_t h, float *out);

/* Two-class logits (background, person) interleaved per pixel -> 0..255 person mask. */
void pp_logits2_to_mask(const float *logits, uint32_t n, uint8_t *mask);
/* fp16 alpha in [0,1] (clamped) -> 0..255 mask. */
void pp_f16_to_mask(const uint16_t *pha, uint32_t n, uint8_t *mask);
/* float alpha in [0,1] (clamped) -> 0..255 mask. */
void pp_f32_to_mask(const float *pha, uint32_t n, uint8_t *mask);
