// Public API for the ESP32-P4 HUB75 PARLIO double-buffered streaming driver (512x64 4x1).
#pragma once

#include "hub75_p4/geometry.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace hub75_p4 {

struct Config {
  Pins pins;
  uint32_t clock_hz = DEFAULT_CLOCK_HZ;
  uint8_t brightness = DEFAULT_BRIGHTNESS;
  bool clk_phase_inverted = false;
};

class ParlioRing;

class Driver {
 public:
  Driver() = default;
  ~Driver();

  Driver(const Driver &) = delete;
  Driver &operator=(const Driver &) = delete;

  bool init(const Config &config);
  void shutdown();

  // Returns the 512x64 RGBX8888 back Framebuffer in PSRAM for Core 0 drawing.
  uint32_t *back_buffer();

  // Requests a tear-free Framebuffer swap at the next Row-Pair 0 boundary and blocks until swapped.
  void present();

  // Latches a new brightness (0-255) applied by Core 1 at the next frame boundary.
  void set_brightness(uint8_t brightness);

  // Number of Scanout Slots missed by Core 1 since init().
  uint32_t underrun_count() const;

 private:
  static void scanout_task_entry(void *arg);
  void scanout_loop();
  void prefill_ring();
  bool record_underrun_if_lapped(uint32_t completed, uint32_t &packed_seq);
  void apply_brightness_remount();

  ParlioRing *ring_{nullptr};
  uint32_t *framebuffers_[2]{nullptr, nullptr};
  uint8_t front_idx_{0};
  uint8_t back_idx_{1};

  TaskHandle_t scanout_task_{nullptr};
  std::atomic<bool> scanout_exited_{true};
  std::atomic<TaskHandle_t> presenter_task_{nullptr};
  std::atomic<bool> stop_requested_{false};
  std::atomic<bool> swap_pending_{false};
  std::atomic<uint8_t> target_brightness_{DEFAULT_BRIGHTNESS};
  std::atomic<uint32_t> underrun_count_{0};
  uint8_t applied_brightness_{DEFAULT_BRIGHTNESS};
};

}  // namespace hub75_p4
