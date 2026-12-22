// =============================================================================
// display_app.cpp — HUB75 wall bringup, brightness hook, and test-pattern draw
// =============================================================================
//
// Core 0 application entry points that initialize `hub75_p4`, forward Home
// Assistant brightness changes, and render a 30 FPS scrolling vertical bar
// across all 512 columns (with a 4px yellow top strip) to visually verify
// tear-free double-buffered `present()` swaps, panel seams, and zero-underrun
// scanout under sustained motion.
// =============================================================================
#include "app/display_app.h"

#include <cinttypes>
#include <cmath>
#include <cstring>
#include <soc/parl_io_struct.h>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace display_app {

namespace {

constexpr const char *TAG = "display_app";
constexpr uint32_t STATUS_LOG_INTERVAL_MS = 10000;

void draw_scroll_bar(uint32_t *fb, uint32_t frame_index);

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

  draw_scroll_bar(driver_.back_buffer(), frame_index_++);
  driver_.present();
  last_log_ms_ = esphome::millis();
  last_log_frame_ = frame_index_;
  last_underruns_ = driver_.underrun_count();
  ESP_LOGI(TAG, "4x1 512x64 @ 32MHz ready (pack=%" PRIu32 " us/Row-Pair)", driver_.row_pack_us());
}

void DisplayApp::on_render_tick() {
  if (!initialized_) {
    return;
  }
  const uint32_t t0 = esphome::millis();
  const uint32_t u0 = driver_.underrun_count();
  u_idle_ += (u0 - last_underruns_);

  draw_scroll_bar(driver_.back_buffer(), frame_index_++);
  const uint32_t u1 = driver_.underrun_count();
  u_draw_ += (u1 - u0);

  driver_.present();
  const uint32_t u2 = driver_.underrun_count();
  u_present_ += (u2 - u1);
  last_underruns_ = u2;

  const uint32_t now = esphome::millis();
  const uint32_t dt_ms = now - last_log_ms_;
  if (dt_ms >= STATUS_LOG_INTERVAL_MS) {
    const float fps = static_cast<float>(frame_index_ - last_log_frame_) * 1000.0f / static_cast<float>(dt_ms);
    last_log_ms_ = now;
    last_log_frame_ = frame_index_;
    ESP_LOGI(TAG,
             "frame %" PRIu32 " (%.1f fps) present took %" PRIu32 "ms (rdy=%" PRIu32 " pack=%" PRIu32 "us flush=%" PRIu32
             "us underruns=%" PRIu32 " [idle=%" PRIu32 " draw=%" PRIu32 " present=%" PRIu32 "])",
             frame_index_, fps, now - t0, static_cast<uint32_t>(PARL_IO.st.tx_ready), driver_.row_pack_us(),
             driver_.row_flush_us(), u2, u_idle_, u_draw_, u_present_);
  }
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

void draw_scroll_bar(uint32_t *fb, uint32_t frame_index) {
  constexpr uint32_t TOP_MARKER = hub75_p4::pack_rgb(255, 255, 0);
  constexpr uint32_t BAR_COLOR = hub75_p4::pack_rgb(255, 255, 255);
  constexpr uint32_t SEAM_COLOR = hub75_p4::pack_rgb(255, 0, 0);
  constexpr size_t BAR_WIDTH = 8;
  constexpr size_t STEP_PX = 4;
  constexpr size_t PANEL_WIDTH = 128;

  std::memset(fb, 0, hub75_p4::WIDTH * hub75_p4::HEIGHT * sizeof(uint32_t));

  const size_t bar_x = (static_cast<size_t>(frame_index) * STEP_PX) % hub75_p4::WIDTH;
  for (size_t y = 0; y < hub75_p4::HEIGHT; ++y) {
    uint32_t *row = fb + y * hub75_p4::WIDTH;
    if (y < 4) {
      for (size_t x = 0; x < hub75_p4::WIDTH; ++x) {
        row[x] = TOP_MARKER;
      }
      continue;
    }
    for (size_t p = PANEL_WIDTH; p < hub75_p4::WIDTH; p += PANEL_WIDTH) {
      row[p] = SEAM_COLOR;
    }
    for (size_t dx = 0; dx < BAR_WIDTH; ++dx) {
      row[(bar_x + dx) % hub75_p4::WIDTH] = BAR_COLOR;
    }
  }
}

}  // namespace

}  // namespace display_app
