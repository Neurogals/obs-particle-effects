#include <obs-module.h>
#include <plugin-support.h>

#include "particle-source.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")
OBS_MODULE_AUTHOR("Particle Effects Project")

bool obs_module_load(void)
{
	register_particle_effects_source();
	obs_log(LOG_INFO, "Particle Effects loaded (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	obs_log(LOG_INFO, "Particle Effects unloaded");
}
