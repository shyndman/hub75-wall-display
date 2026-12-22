// =============================================================================
// display_app.h — Application-level HUB75 wall controller and test renderer
// =============================================================================
//
// Bridges the standalone ESPHome runtime in `esp/src/main.cpp` (boot sequence,
// periodic render interval, and Home Assistant brightness slider) to the
// double-buffered `hub75_p4::Driver`, isolating future network and image-
// decoding frame producers from ESPHome's generated `main.cpp` boilerplate.
//
// Example (as wired in esp/src/main.cpp):
//   g_display_app.on_boot();                  // Initialize 512x64 driver + first frame
//   g_display_app.on_brightness_change(80.f); // Forward HA slider percentage (0..100)
//   g_display_app.on_render_tick();           // Draw next frame and vsync-present
// =============================================================================
#pragma once

#include <cstdint>

#include "hub75_p4/driver.h"

namespace display_app {

/// Waveshare ESP32-P4-NANO HUB75 pinout for the 4x1 512x64 right-to-left chain.
/// GPIOs 39..48 are powered by the ESP32-P4 internal LDO channel 4 (configured in main.cpp).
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

/// Owns the application's `hub75_p4::Driver` instance and handles boot bringup,
/// periodic test-frame presentation, and Home Assistant brightness updates.
class DisplayApp {
 public:
  /// Initializes `hub75_p4::Driver` with `MATRIX_PINS` at 32 MHz and presents
  /// the initial 4-bar RGBW verification frame.
  void on_boot();

  /// Redraws the back Framebuffer and calls `present()`, logging frame presentation
  /// latency, PARLIO TX readiness, and cumulative Underrun count.
  void on_render_tick();

  /// Converts a 0..100% Home Assistant slider value to 0..255 and latches it on
  /// the driver for application at the next frame boundary.
  void on_brightness_change(float percent);

  /// Returns the driver's cumulative Scanout Slot Underrun count (0 if not initialized).
  uint32_t underrun_count() const;

 private:
  hub75_p4::Driver driver_{};
  uint32_t frame_index_{0};
  uint32_t last_log_ms_{0};
  uint32_t last_log_frame_{0};
  uint32_t last_underruns_{0};
  uint32_t u_draw_{0};
  uint32_t u_present_{0};
  uint32_t u_idle_{0};
  bool initialized_{false};
};

}  // namespace display_app
