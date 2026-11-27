/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aperture.h"
#include <math.h>

static const float k_fstops[] = {1.2f, 1.4f, 1.8f, 2.0f, 2.8f, 4.0f, 5.6f, 8.0f, 11.0f, 16.0f};
#define FSTOP_COUNT ((int)(sizeof(k_fstops) / sizeof(k_fstops[0])))

/* Blur radius as a fraction of frame height at f/2. */
#define APERTURE_K 0.03f

int ap_fstop_count(void)
{
	return FSTOP_COUNT;
}

float ap_fstop(int index)
{
	if (index < 0)
		index = 0;
	if (index >= FSTOP_COUNT)
		index = FSTOP_COUNT - 1;
	return k_fstops[index];
}

float ap_blur_radius_px(float fstop, uint32_t frame_h)
{
	if (fstop <= 0.0f)
		fstop = k_fstops[0];
	return APERTURE_K * (2.0f / fstop) * (float)frame_h;
}

int ap_blur_downscale(float radius_full_px)
{
	return radius_full_px / 4.0f > 48.0f ? 8 : 4;
}

int ap_tap_count(float radius_work_px)
{
	long taps = lroundf(radius_work_px * 2.0f);
	if (taps < 24)
		taps = 24;
	if (taps > 96)
		taps = 96;
	return (int)taps;
}
