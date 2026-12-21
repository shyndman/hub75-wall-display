// PSRAM Framebuffer double-buffering, Core 1 scanout task, and vsync swap orchestration.
#include "hub75_p4/driver.h"

#include "parlio_ring.h"
#include "row_packer.h"

#include <esp_heap_caps.h>
#include <esp_log.h>

namespace hub75_p4 {

namespace {

constexpr const char *TAG = "hub75_p4";
constexpr size_t PSRAM_ALIGN = 64;
constexpr uint32_t SCANOUT_TASK_STACK_BYTES = 4096;
constexpr UBaseType_t SCANOUT_TASK_PRIORITY = configMAX_PRIORITIES - 2;
constexpr BaseType_t SCANOUT_CORE = 1;

}  // namespace

Driver::~Driver() { shutdown(); }

bool Driver::init(const Config &config) {
  constexpr size_t FB_BYTES = FRAMEBUFFER_PIXELS * sizeof(uint32_t);
  constexpr uint32_t PSRAM_CAPS = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;

  for (size_t i = 0; i < 2; ++i) {
    framebuffers_[i] = static_cast<uint32_t *>(heap_caps_aligned_calloc(PSRAM_ALIGN, 1, FB_BYTES, PSRAM_CAPS));
    if (!framebuffers_[i]) {
      ESP_LOGE(TAG, "PSRAM Framebuffer %zu alloc failed (%zu B)", i, FB_BYTES);
      shutdown();
      return false;
    }
  }

  ring_ = new ParlioRing();
  if (!ring_->init(config)) {
    shutdown();
    return false;
  }

  front_idx_ = 0;
  back_idx_ = 1;
  stop_requested_.store(false, std::memory_order_release);
  swap_pending_.store(false, std::memory_order_release);
  target_brightness_.store(config.brightness, std::memory_order_release);
  applied_brightness_ = config.brightness;
  underrun_count_.store(0, std::memory_order_release);

  prefill_ring(0);

  const BaseType_t created = xTaskCreatePinnedToCore(
      &Driver::scanout_task_entry, "hub75_scanout", SCANOUT_TASK_STACK_BYTES, this, SCANOUT_TASK_PRIORITY,
      &scanout_task_, SCANOUT_CORE);
  if (created != pdPASS) {
    ESP_LOGE(TAG, "Failed to spawn Core 1 scanout task");
    shutdown();
    return false;
  }

  ring_->set_notify_task(scanout_task_);
  ring_->start();

  ESP_LOGI(TAG,
           "HUB75 P4 driver started: %zux%zu RGBX8888 (2x%zu KB PSRAM, %zu SRAM slots, free_internal=%zu B)",
           WIDTH, HEIGHT, FB_BYTES / 1024, SCANOUT_SLOT_COUNT, heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  return true;
}

void Driver::shutdown() {
  if (scanout_task_) {
    stop_requested_.store(true, std::memory_order_release);
    xTaskNotifyGive(scanout_task_);
    while (scanout_task_ != nullptr) {
      vTaskDelay(1);
    }
  }
  if (ring_) {
    ring_->shutdown();
    delete ring_;
    ring_ = nullptr;
  }
  for (auto &fb : framebuffers_) {
    heap_caps_free(fb);
    fb = nullptr;
  }
}

uint32_t *Driver::back_buffer() { return framebuffers_[back_idx_]; }

void Driver::present() {
  presenter_task_.store(xTaskGetCurrentTaskHandle(), std::memory_order_release);
  swap_pending_.store(true, std::memory_order_release);
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
}

void Driver::set_brightness(uint8_t brightness) { target_brightness_.store(brightness, std::memory_order_release); }

uint32_t Driver::underrun_count() const { return underrun_count_.load(std::memory_order_relaxed); }

void Driver::prefill_ring(uint8_t start_row) {
  const uint32_t *front = framebuffers_[front_idx_];
  for (size_t s = 0; s < SCANOUT_SLOT_COUNT; ++s) {
    auto &slot = ring_->slot(s);
    const uint8_t row = static_cast<uint8_t>((start_row + s) % ROW_PAIRS);
    pack_row_pair(front, row, slot.pixels_nc, slot.pad_on_nc, slot.pad_off_nc);
  }
}

void Driver::scanout_task_entry(void *arg) {
  auto *self = static_cast<Driver *>(arg);
  self->scanout_loop();
  self->scanout_task_ = nullptr;
  vTaskDelete(nullptr);
}

void Driver::scanout_loop() {
  uint32_t packed_seq = 0;
  uint8_t next_row = static_cast<uint8_t>(SCANOUT_SLOT_COUNT % ROW_PAIRS);

  while (!stop_requested_.load(std::memory_order_acquire)) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (stop_requested_.load(std::memory_order_acquire)) {
      break;
    }

    const uint32_t completed = ring_->completed_slots();
    const uint32_t pending = completed - packed_seq;
    if (pending == 0) {
      continue;
    }

    if (pending >= SCANOUT_SLOT_COUNT) {
      underrun_count_.fetch_add(pending - SCANOUT_SLOT_COUNT + 1, std::memory_order_relaxed);
      // Resync to the most recently completed slot so we don't overwrite the slot DMA is actively reading.
      packed_seq = completed - 1;
    }

    while (packed_seq != completed) {
      if (next_row == 0) {
        if (swap_pending_.load(std::memory_order_acquire)) {
          std::swap(front_idx_, back_idx_);
          swap_pending_.store(false, std::memory_order_release);
          TaskHandle_t presenter = presenter_task_.exchange(nullptr, std::memory_order_acq_rel);
          if (presenter != nullptr) {
            xTaskNotifyGive(presenter);
          }
        }

        const uint8_t desired = target_brightness_.load(std::memory_order_acquire);
        if (desired != applied_brightness_) {
          applied_brightness_ = desired;
          ring_->stop();
          prefill_ring(0);
          ring_->remount_brightness(desired);
          ring_->start();
          packed_seq = 0;
          next_row = static_cast<uint8_t>(SCANOUT_SLOT_COUNT % ROW_PAIRS);
          break;
        }
      }

      const size_t slot_idx = packed_seq % SCANOUT_SLOT_COUNT;
      auto &slot = ring_->slot(slot_idx);
      pack_row_pair(framebuffers_[front_idx_], next_row, slot.pixels_nc, slot.pad_on_nc, slot.pad_off_nc);

      ++packed_seq;
      next_row = static_cast<uint8_t>((next_row + 1) % ROW_PAIRS);
    }
  }
}

}  // namespace hub75_p4
