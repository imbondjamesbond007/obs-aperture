/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aperture-filter.h"
#include "worker.h"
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
	obs_register_source(&aperture_filter_info);
	blog(LOG_INFO, "[obs-aperture] loaded version %s", APERTURE_VERSION);
	return true;
}

void obs_module_unload(void)
{
	/* never unload the DLL while a worker that was stopped asynchronously is still running */
	if (!wk_wait_all_stopped(5000))
		blog(LOG_WARNING, "[obs-aperture] a detection thread did not stop in time");
}
