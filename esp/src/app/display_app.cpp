// =============================================================================
// display_app.cpp — HUB75 wall bringup, brightness hook, and test-pattern draw
// =============================================================================
//
// Core 0 application entry points that initialize `hub75_p4`, forward Home
// Assistant brightness changes, and render a 4-bar RGBW verification pattern
// (one solid 128x64 bar per physical panel: Red, Green, Blue, White from
// logical left to right) to confirm panel order, 180° rotation, RGB wiring,
// and tear-free `present()` timing before plugging in networked frame sources.
// =============================================================================
#include "app/display_app.h"

#include <cinttypes>
#include <cmath>
#include <iterator>
#include <soc/parl_io_struct.h>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace display_app {

namespace {

constexpr const char *TAG = "display_app";

void draw_test_bars(uint32_t *fb);

}  // namespace

void DisplayApp::on_boot() {
  hub75_p4::Config cfg{};
  cfg.pins = MATRIX_PINS;

  initialized_ = driver_.init(cfg);
  if (!initialized_) {
    ESP_LOGE(TAG, "hub75_p4 init failed");
    return;
  }

  draw_test_bars(driver_.back_buffer());
  driver_.present();
  ESP_LOGI(TAG, "4x1 512x64 @ 32MHz ready (pack=%" PRIu32 " us/Row-Pair)", driver_.row_pack_us());
}

void DisplayApp::on_render_tick() {
  if (!initialized_) {
    return;
  }
  const uint32_t t0 = esphome::millis();
  draw_test_bars(driver_.back_buffer());
  driver_.present();
  const uint32_t elapsed_ms = esphome::millis() - t0;

  ESP_LOGI(TAG, "frame present took %" PRIu32 "ms (rdy=%" PRIu32 " pack=%" PRIu32 "us flush=%" PRIu32 "us underruns=%" PRIu32 ")",
           elapsed_ms, static_cast<uint32_t>(PARL_IO.st.tx_ready), driver_.row_pack_us(), driver_.row_flush_us(),
           driver_.underrun_count());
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

namespace {

void draw_test_bars(uint32_t *fb) {
  static constexpr uint32_t BAR_COLORS[] = {
      hub75_p4::pack_rgb(255, 0, 0),
      hub75_p4::pack_rgb(0, 255, 0),
      hub75_p4::pack_rgb(0, 0, 255),
      hub75_p4::pack_rgb(255, 255, 255),
  };
  constexpr uint32_t TOP_MARKER = hub75_p4::pack_rgb(255, 255, 0);
  constexpr size_t BAR_WIDTH = hub75_p4::WIDTH / std::size(BAR_COLORS);

  for (size_t y = 0; y < hub75_p4::HEIGHT; ++y) {
    uint32_t *row = fb + y * hub75_p4::WIDTH;
    for (size_t x = 0; x < hub75_p4::WIDTH; ++x) {
      row[x] = (y < 4) ? TOP_MARKER : BAR_COLORS[x / BAR_WIDTH];
    }
  }
}

}  // namespace

}  // namespace display_app
