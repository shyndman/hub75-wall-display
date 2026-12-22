// =============================================================================
// display_app.cpp — HUB75 wall bringup, brightness hook, and server startup
// =============================================================================
//
// Core 0 application entry points that initialize `hub75_p4` (whose internal
// SRAM Framebuffers start zero-initialized/blank), spawn the Core 0
// `FrameServer` TCP listener, and forward Home Assistant brightness updates.
// =============================================================================
#include "app/display_app.h"

#include <cinttypes>
#include <cmath>

#include "esphome/core/log.h"

namespace display_app {

namespace {

constexpr const char *TAG = "display_app";

}  // namespace

void DisplayApp::on_boot() {
  hub75_p4::Config cfg{};
  cfg.pins = MATRIX_PINS;
  cfg.clk_phase_inverted = true;

  initialized_ = driver_.init(cfg);
  if (!initialized_) {
    ESP_LOGE(TAG, "hub75_p4 init failed");
    return;
  }

  ESP_LOGI(TAG, "4x1 512x64 @ 32MHz ready (pack=%" PRIu32 " us/Row-Pair)", driver_.row_pack_us());
  server_.start(DEFAULT_FRAME_PORT);
}

void DisplayApp::on_brightness_change(float percent) {
  constexpr float MAX_BRIGHTNESS = 255.0f;
  constexpr float PERCENT_SCALE = 100.0f;
  const uint8_t raw = static_cast<uint8_t>(std::lround((percent / PERCENT_SCALE) * MAX_BRIGHTNESS));

  ESP_LOGI(TAG, "setting brightness to %.0f%% (raw=%" PRIu8 "/255)", percent, raw);
  if (initialized_) {
    driver_.set_brightness(raw);
  }
}

uint32_t DisplayApp::underrun_count() const { return initialized_ ? driver_.underrun_count() : 0; }

}  // namespace display_app
