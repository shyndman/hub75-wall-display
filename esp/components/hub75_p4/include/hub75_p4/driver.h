// Public API for the ESP32-P4 HUB75 PARLIO double-buffered streaming driver (512x64 4x1).
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace hub75_p4 {

constexpr size_t WIDTH = 512;
constexpr size_t HEIGHT = 64;
constexpr size_t ROW_PAIRS = HEIGHT / 2;
constexpr size_t BIT_DEPTH = 8;
constexpr size_t SCANOUT_SLOT_COUNT = 2;
constexpr size_t FRAMEBUFFER_PIXELS = WIDTH * HEIGHT;
constexpr uint32_t DEFAULT_CLOCK_HZ = 32'000'000;
constexpr uint8_t DEFAULT_BRIGHTNESS = 220;

struct Pins {
  int8_t r1;
  int8_t g1;
  int8_t b1;
  int8_t r2;
  int8_t g2;
  int8_t b2;
  int8_t a;
  int8_t b;
  int8_t c;
  int8_t d;
  int8_t e;
  int8_t lat;
  int8_t oe;
  int8_t clk;
};

struct Config {
  Pins pins;
  uint32_t clock_hz = DEFAULT_CLOCK_HZ;
  uint8_t brightness = DEFAULT_BRIGHTNESS;
  bool clk_phase_inverted = false;
};

// Pack 8-bit RGB into little-endian RGBX8888 (byte 0 = R, byte 1 = G, byte 2 = B).
constexpr uint32_t pack_rgb(uint8_t r, uint8_t g, uint8_t b) {
  return static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8) | (static_cast<uint32_t>(b) << 16);
}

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

  // Requests a tear-free Framebuffer swap at the next row-0 boundary and blocks until swapped.
  void present();

  // Latches a new brightness (0-255) applied by Core 1 at the next frame boundary.
  void set_brightness(uint8_t brightness);

  // Number of Scanout Slots missed by Core 1 since init().
  uint32_t underrun_count() const;

 private:
  static void scanout_task_entry(void *arg);
  void scanout_loop();
  void prefill_ring(uint8_t start_row);

  ParlioRing *ring_{nullptr};
  uint32_t *framebuffers_[2]{nullptr, nullptr};
  uint8_t front_idx_{0};
  uint8_t back_idx_{1};

  TaskHandle_t scanout_task_{nullptr};
  std::atomic<TaskHandle_t> presenter_task_{nullptr};
  std::atomic<bool> stop_requested_{false};
  std::atomic<bool> swap_pending_{false};
  std::atomic<uint8_t> target_brightness_{DEFAULT_BRIGHTNESS};
  std::atomic<uint32_t> underrun_count_{0};
  uint8_t applied_brightness_{DEFAULT_BRIGHTNESS};
};

}  // namespace hub75_p4
