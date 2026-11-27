/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Aperture (f-stop) to lens-blur parameters. Pure functions. */
#pragma once
#include <stdint.h>

int ap_fstop_count(void);
/* f-number for a slider index; index is clamped to the valid range. */
float ap_fstop(int index);
/* Blur disc radius in full-resolution pixels: 0.03 * (2.0 / N) * frame_h. */
float ap_blur_radius_px(float fstop, uint32_t frame_h);
/* Working-resolution divisor for the blur pass (4, 8 or 16): the smallest that keeps the radius <= 12 px. */
int ap_blur_downscale(float radius_full_px);
/* Number of spiral taps for a radius at working resolution (32..128). */
int ap_tap_count(float radius_work_px);
/* Temporal mask smoothing strength (0..1) from the Stability slider (percent).
 * High Quality (matte != 0) returns 0: its model is recurrent, and smoothing on top leaves ghost hair. */
float ap_refine_stability(int stability_pct, int matte);
