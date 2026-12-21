// =============================================================================
// parlio_ring.h — ESP32-P4 PARLIO TX LL + circular AXI-GDMA Scanout Slot ring
// =============================================================================
//
// Why this file exists:
//   Standard HUB75 drivers allocate a full 32-Row-Pair bitstream (~272 KB) in
//   internal SRAM so DMA can loop over the whole frame autonomously. On ESP32-P4,
//   that leaves no internal SRAM for double buffering and starves Wi-Fi/TLS/app
//   heaps.
//
//   ParlioRing replaces that 272 KB buffer with a tiny 2-slot (~16 KB) circular
//   AXI-GDMA ring in internal SRAM. Hardware loops over the two Scanout Slots
//   continuously at 32 MHz without ever stalling the PARLIO TX FIFO, firing an
//   EOF interrupt at each slot boundary so Core 1 can pack the next Row-Pair
//   into the just-finished slot.
//
// Lifecycle:
//   ParlioRing ring;
//   ring.init(cfg);                  // Allocates SRAM slots, configures PARLIO + GDMA
//   // Caller pre-packs slots 0..1 via ring.slot_write_view(i)
//   ring.set_notify_task(core1_hdl); // Register Core 1 task for EOF wakeups
//   ring.start();                    // Launch continuous circular DMA
//   // ... on brightness change (from Core 1 at frame boundary):
//   ring.stop();
//   ring.remount_brightness(new_b);
//   ring.start();
// =============================================================================
#pragma once

#include "hub75_p4/driver.h"
#include "row_packer.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

#include <esp_intr_alloc.h>
#include <esp_private/gdma.h>
#include <esp_private/gdma_link.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace hub75_p4 {

/// Internal-SRAM backing storage for one Scanout Slot (one Row-Pair across 8 Bit Planes).
///
/// Each buffer has two addresses pointing to the same physical L2MEM bytes:
///   - `*_dma`: normal cached address used for `heap_caps_free()` and GDMA descriptor mounting.
///   - `*_nc`:  non-cacheable L2MEM mirror used by Core 1 when packing pixels so writes
///              bypass the L2 cache and are immediately visible to AXI-GDMA without
///              needing a per-row cache writeback.
struct ScanoutSlot {
  uint16_t *pixels_dma{nullptr};   ///< Cached/DMA address of 8x512 pixel words (8,192 B).
  uint16_t *pixels_nc{nullptr};    ///< Non-cacheable CPU write mirror of `pixels_dma`.
  uint16_t *pad_on_dma{nullptr};   ///< Cached/DMA address of 256 OE-low hold words (512 B).
  uint16_t *pad_on_nc{nullptr};    ///< Non-cacheable CPU write mirror of `pad_on_dma`.
  uint16_t *pad_off_dma{nullptr};  ///< Cached/DMA address of 256 OE-high hold words (512 B).
  uint16_t *pad_off_nc{nullptr};   ///< Non-cacheable CPU write mirror of `pad_off_dma`.
};

/// Owns the ESP32-P4 PARLIO TX peripheral, 14 HUB75 GPIO routes, AXI-GDMA TX channel,
/// circular descriptor chain, and internal-SRAM Scanout Slots.
///
/// Non-copyable; destructor calls shutdown().
class ParlioRing {
 public:
  ParlioRing() = default;
  ~ParlioRing();

  ParlioRing(const ParlioRing &) = delete;
  ParlioRing &operator=(const ParlioRing &) = delete;

  /// Allocates internal-SRAM Scanout Slots, configures 16-bit clock-gated PARLIO TX
  /// and GPIO routing, allocates the AXI-GDMA channel and descriptor list, and mounts
  /// the initial circular ring for `config.brightness`. Does not start DMA yet.
  bool init(const Config &config);

  /// Stops DMA/PARLIO, detaches the notification task, releases interrupts, GDMA
  /// channel/link list, and frees all Scanout Slot SRAM. Safe to call repeatedly.
  void shutdown();

  /// Registers the FreeRTOS task handle woken via `vTaskNotifyGiveFromISR()` on every
  /// completed Scanout Slot EOF. Pass `nullptr` before destroying the task.
  void set_notify_task(TaskHandle_t task);

  /// Resets the PARLIO TX FIFO/clock, starts circular AXI-GDMA from descriptor 0,
  /// waits for TX ready, and enables clock-gated shift output. No-op if already running.
  void start();

  /// Disables the PARLIO TX clock, stops and resets AXI-GDMA, flushes the FIFO, and
  /// masks PARLIO TX interrupts. No-op if already stopped.
  void stop();

  /// Rebuilds all GDMA OE Window descriptors for `brightness` and resets
  /// `completed_slots_` to 0. Caller MUST call stop() first and re-pack the ring
  /// before calling start().
  bool remount_brightness(uint8_t brightness);

  /// Returns the non-cacheable CPU write view for Scanout Slot `index` (`0 .. SCANOUT_SLOT_COUNT - 1`).
  SlotWriteView slot_write_view(size_t index) const {
    return {slots_[index].pixels_nc, slots_[index].pad_on_nc, slots_[index].pad_off_nc};
  }

  /// Monotonic count of Scanout Slots finished by AXI-GDMA since start() or the last
  /// remount_brightness(). Incremented from the IRAM GDMA EOF ISR with release semantics.
  uint32_t completed_slots() const { return completed_slots_.load(std::memory_order_acquire); }

 private:
  bool allocate_slots();
  bool configure_gpio_and_parlio(const Config &config);
  bool configure_gdma_ring();
  bool mount_ring(uint8_t brightness);

  static bool IRAM_ATTR on_gdma_tx_eof(gdma_channel_handle_t chan, gdma_event_data_t *event_data, void *user_data);

  ScanoutSlot slots_[SCANOUT_SLOT_COUNT]{};
  intr_handle_t parlio_intr_{nullptr};
  gdma_channel_handle_t dma_chan_{nullptr};
  gdma_link_list_handle_t dma_link_{nullptr};
  bool running_{false};

  std::atomic<TaskHandle_t> notify_task_{nullptr};
  std::atomic<uint32_t> completed_slots_{0};
};

}  // namespace hub75_p4
