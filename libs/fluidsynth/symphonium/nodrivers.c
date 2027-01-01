/* The settings of FluidSynth register those of its drivers and of its command shell, which
 * are not embedded in Symphonium. */
#include "fluid_adriver.h"
#include "fluid_cmd.h"
#include "fluid_mdriver.h"

void fluid_shell_settings(fluid_settings_t *settings) { (void)settings; }
void fluid_file_renderer_settings(fluid_settings_t *settings) { (void)settings; }
void fluid_audio_driver_settings(fluid_settings_t *settings) { (void)settings; }
void fluid_midi_driver_settings(fluid_settings_t *settings) { (void)settings; }
