// Display lifecycle, brightness control, and test-pattern rendering over hub75_p4.
#pragma once

#include <cstdint>

namespace display_app {

void on_boot();
void on_render_tick();
void on_brightness_change(float percent);
uint32_t underrun_count();

}  // namespace display_app
