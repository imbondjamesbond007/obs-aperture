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

/* Largest blur radius, in working pixels, that the spiral taps still cover densely. */
#define MAX_WORK_RADIUS 12.0f

int ap_blur_downscale(float radius_full_px)
{
	for (int d = 4; d < 16; d *= 2)
		if (radius_full_px / (float)d <= MAX_WORK_RADIUS)
			return d;
	return 16;
}

int ap_tap_count(float radius_work_px)
{
	/* about one tap per 3 square pixels of the disc */
	long taps = lroundf(3.14159265f * radius_work_px * radius_work_px / 3.0f);
	if (taps < 32)
		taps = 32;
	if (taps > 128)
		taps = 128;
	return (int)taps;
}

float ap_refine_stability(int stability_pct, int matte)
{
	if (matte)
		return 0.0f;
	if (stability_pct < 0)
		stability_pct = 0;
	if (stability_pct > 100)
		stability_pct = 100;
	return (float)stability_pct / 100.0f;
}
