// =============================================================================
// driver.h — Public API for the double-buffered ESP32-P4 HUB75 streaming driver
// =============================================================================
//
// Drives the 4x1 512x64 wall with smooth, tear-free updates while leaving
// internal SRAM and Core 0 free for networking and image decoding by splitting
// work across memory tiers and CPU cores:
//   - Two full 512x64 RGBX8888 Framebuffers (2 x 128 KB) live in external PSRAM.
//   - Core 0 draws directly into back_buffer() in logical (x, y) coordinates
//     with zero coordinate transforms, then calls present().
//   - Core 1 runs a lightweight scanout task that packs one Row-Pair at a time
//     (applying 180° rotation and CIE-1931 gamma) into a 2-slot (~16 KB)
//     internal-SRAM ring streamed continuously by AXI-GDMA + PARLIO TX at 32 MHz.
//
// Typical usage (from Core 0):
//   hub75_p4::Driver driver;
//   hub75_p4::Config cfg{.pins = MATRIX_PINS};
//   if (driver.init(cfg)) {
//     uint32_t *fb = driver.back_buffer();
//     fb[0] = hub75_p4::pack_rgb(255, 0, 0);  // Logical top-left pixel
//     driver.present();                       // Blocks until vsync swap (~10 ms max)
//   }
//
// Threading contract:
//   - init(), shutdown(), back_buffer(), and present() are called from a single
//     producer task (typically Core 0).
//   - set_brightness() and underrun_count() are thread-safe and lock-free.
// =============================================================================
#pragma once

#include "hub75_p4/geometry.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace hub75_p4 {

/// Startup configuration for Driver::init().
struct Config {
  Pins pins;                                    ///< 14-pin HUB75 GPIO assignment.
  uint32_t clock_hz = DEFAULT_CLOCK_HZ;         ///< Target PARLIO pixel shift clock in Hz.
  uint8_t brightness = DEFAULT_BRIGHTNESS;      ///< Initial global brightness (0..255).
  bool clk_phase_inverted = false;              ///< False = shift on falling edge (standard HUB75); true = rising.
};

class ParlioRing;

/// Double-buffered, Core-1-streamed HUB75 display driver for the 4x1 512x64 wall.
///
/// Owns both PSRAM Framebuffers, the internal-SRAM ParlioRing, and the Core 1
/// FreeRTOS scanout task. Non-copyable; destructor calls shutdown().
class Driver {
 public:
  Driver() = default;
  ~Driver();

  Driver(const Driver &) = delete;
  Driver &operator=(const Driver &) = delete;

  /// Allocates both PSRAM Framebuffers and the 2-slot internal-SRAM ParlioRing,
  /// pre-packs the initial Row-Pairs, spawns the Core 1 scanout task, and starts
  /// continuous 32 MHz PARLIO output.
  /// Returns false (and cleans up any partial allocations) on failure.
  bool init(const Config &config);

  /// Stops PARLIO/AXI-GDMA output, quiesces and joins the Core 1 scanout task,
  /// and frees all internal-SRAM and PSRAM allocations. Safe to call repeatedly.
  void shutdown();

  /// Returns a writable pointer to the current back Framebuffer in PSRAM
  /// (`WIDTH * HEIGHT` RGBX8888 pixels in logical row-major order, top-left = (0, 0)).
  /// Must only be called after init() succeeds; the pointer changes after present().
  uint32_t *back_buffer();

  /// Requests a tear-free front/back Framebuffer swap at the next Row-Pair 0
  /// frame boundary and blocks the calling task until Core 1 completes the swap
  /// (at most one refresh period, ~10.2 ms at 32 MHz).
  /// Note: the newly returned back_buffer() holds the previous front frame's pixels.
  void present();

  /// Schedules a global brightness update (0 = blank, 255 = full) applied cleanly
  /// by Core 1 at the next frame boundary after Row-Pair 31 finishes transmitting.
  /// Non-blocking and safe to call from any task (e.g. Home Assistant slider callback).
  void set_brightness(uint8_t brightness);

  /// Returns the cumulative number of Scanout Slots missed (lapped by AXI-GDMA)
  /// since init(). A healthy system stays at 0; non-zero counts indicate Core 1
  /// contention or PSRAM stall pressure.
  uint32_t underrun_count() const;

  /// Returns the average time (in microseconds) to pack one Row-Pair during prefill_ring().
  uint32_t row_pack_us() const;

  /// Returns the average time (in microseconds) to flush one Scanout Slot during prefill_ring().
  uint32_t row_flush_us() const;

 private:
  static void scanout_task_entry(void *arg);
  void scanout_loop();
  void prefill_ring();
  bool record_underrun_if_lapped(uint32_t completed, uint32_t &packed_seq);
  void apply_brightness_remount();

  Config init_config_{};
  TaskHandle_t init_caller_{nullptr};
  std::atomic<bool> init_ok_{false};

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
  uint32_t row_pack_us_{0};
  uint32_t row_flush_us_{0};
  uint8_t applied_brightness_{DEFAULT_BRIGHTNESS};
};

}  // namespace hub75_p4
