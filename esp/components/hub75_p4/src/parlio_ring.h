// ESP32-P4 PARLIO TX LL + self-looping AXI-GDMA Scanout Slot ring.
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

struct ScanoutSlot {
  // Cached pointers (owned for free/DMA mounting) and non-cacheable L2MEM mirrors for CPU writes.
  uint16_t *pixels_dma{nullptr};
  uint16_t *pixels_nc{nullptr};
  uint16_t *pad_on_dma{nullptr};
  uint16_t *pad_on_nc{nullptr};
  uint16_t *pad_off_dma{nullptr};
  uint16_t *pad_off_nc{nullptr};
};

class ParlioRing {
 public:
  ParlioRing() = default;
  ~ParlioRing();

  ParlioRing(const ParlioRing &) = delete;
  ParlioRing &operator=(const ParlioRing &) = delete;

  bool init(const Config &config);
  void shutdown();

  // Register the Core 1 task to wake on each completed Scanout Slot EOF interrupt.
  void set_notify_task(TaskHandle_t task);

  void start();
  void stop();

  // Remounts OE hold descriptors for a new brightness and resets completed_slots_. Caller must stop() first.
  bool remount_brightness(uint8_t brightness);

  SlotWriteView slot_write_view(size_t index) const {
    return {slots_[index].pixels_nc, slots_[index].pad_on_nc, slots_[index].pad_off_nc};
  }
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
