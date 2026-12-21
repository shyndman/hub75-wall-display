// Application callbacks invoked by ESPHome's generated src/main.cpp wiring.
#pragma once

namespace esphome::display {
class Display;
}

namespace esphome::hub75 {
class HUB75Display;
}

namespace matrix_app {

void on_boot(esphome::hub75::HUB75Display &display);
void render(esphome::display::Display &it);
void on_render_tick(esphome::hub75::HUB75Display &display);
void on_brightness_change(esphome::hub75::HUB75Display &display, float percent);
void sample_and_log_diagnostics();

}  // namespace matrix_app
