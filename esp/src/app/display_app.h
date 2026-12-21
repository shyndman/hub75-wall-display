// Application-scoped HUB75 display lifecycle, brightness control, and test-pattern rendering.
#pragma once

#include <cstdint>

#include "hub75_p4/driver.h"

namespace display_app {

// Waveshare ESP32-P4-NANO HUB75 pinout (4x1 512x64 chain, rotated 180°).
constexpr hub75_p4::Pins MATRIX_PINS{
    .r1 = 20,
    .g1 = 21,
    .b1 = 22,
    .r2 = 23,
    .g2 = 36,
    .b2 = 33,
    .a = 2,
    .b = 3,
    .c = 4,
    .d = 5,
    .e = 45,
    .lat = 46,
    .oe = 48,
    .clk = 47,
};

class DisplayApp {
 public:
  void on_boot();
  void on_render_tick();
  void on_brightness_change(float percent);
  uint32_t underrun_count() const;

 private:
  hub75_p4::Driver driver_{};
  bool initialized_{false};
};

}  // namespace display_app
