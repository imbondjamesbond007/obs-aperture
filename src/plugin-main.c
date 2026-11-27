/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <obs-module.h>

#define APERTURE_VERSION "0.1.0"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-aperture", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Aperture: lens-style background blur and background removal";
}

bool obs_module_load(void)
{
	blog(LOG_INFO, "[obs-aperture] loaded version %s", APERTURE_VERSION);
	return true;
}
