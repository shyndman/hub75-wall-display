// HUB75 P4 driver bringup, brightness slider callback, and 4-bar RGBW placeholder renderer.
#include "app/display_app.h"

#include <cinttypes>
#include <cmath>
#include <iterator>
#include <soc/parl_io_struct.h>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "hub75_p4/driver.h"

namespace display_app {

namespace {

constexpr const char *TAG = "display_app";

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

hub75_p4::Driver driver;
bool initialized = false;

void draw_test_bars(uint32_t *fb) {
  static constexpr uint32_t BAR_COLORS[] = {
      hub75_p4::pack_rgb(255, 0, 0),
      hub75_p4::pack_rgb(0, 255, 0),
      hub75_p4::pack_rgb(0, 0, 255),
      hub75_p4::pack_rgb(255, 255, 255),
  };
  constexpr size_t BAR_COUNT = std::size(BAR_COLORS);
  constexpr size_t BAR_WIDTH = hub75_p4::WIDTH / BAR_COUNT;

  for (size_t y = 0; y < hub75_p4::HEIGHT; ++y) {
    uint32_t *row = fb + y * hub75_p4::WIDTH;
    for (size_t x = 0; x < hub75_p4::WIDTH; ++x) {
      row[x] = BAR_COLORS[x / BAR_WIDTH];
    }
  }
}

}  // namespace

void on_boot() {
  hub75_p4::Config cfg{};
  cfg.pins = MATRIX_PINS;

  initialized = driver.init(cfg);
  if (!initialized) {
    ESP_LOGE(TAG, "hub75_p4 init failed");
    return;
  }

  draw_test_bars(driver.back_buffer());
  driver.present();
  ESP_LOGI(TAG, "4x1 512x64 (180 deg) @ 32MHz ready");
}

void on_render_tick() {
  if (!initialized) {
    return;
  }
  const uint32_t t0 = esphome::millis();
  draw_test_bars(driver.back_buffer());
  driver.present();
  const uint32_t elapsed_ms = esphome::millis() - t0;

  ESP_LOGI(TAG, "frame present took %" PRIu32 "ms (rdy=%" PRIu32 " underruns=%" PRIu32 ")", elapsed_ms,
           static_cast<uint32_t>(PARL_IO.st.tx_ready), driver.underrun_count());
}

void on_brightness_change(float percent) {
  constexpr float MAX_BRIGHTNESS = 255.0f;
  constexpr float PERCENT_SCALE = 100.0f;
  const uint8_t raw = static_cast<uint8_t>(std::lround((percent / PERCENT_SCALE) * MAX_BRIGHTNESS));

  ESP_LOGI(TAG, "setting brightness to %.0f%% (raw=%" PRIu8 "/255)", percent, raw);
  if (initialized) {
    driver.set_brightness(raw);
  }
}

uint32_t underrun_count() { return initialized ? driver.underrun_count() : 0; }

}  // namespace display_app
