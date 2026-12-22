// =============================================================================
// driver.cpp — PSRAM double buffering, Core 1 scanout task, and vsync swap
// =============================================================================
//
// Orchestrates the split between Core 0 (rendering into a logical 512x64 PSRAM
// back Framebuffer) and Core 1 (streaming packed Row-Pairs into the 16 KB
// internal-SRAM ParlioRing), providing tear-free frame swaps while keeping
// Core 0 unblocked and Core 1 idle ~70-80% of the time between EOF wakeups.
//
// Concurrency & timing details:
//   1. Tear-free vsync swap at Row-Pair 0:
//      `present()` sets `swap_pending_` and sleeps on a direct task notification.
//      Core 1 only swaps `front_idx_`/`back_idx_` when `next_row_pair == 0`
//      (the top of a new frame) and immediately wakes the presenter task, so
//      the wall never shows half of an old frame and half of a new frame.
//   2. Pre- and post-pack Underrun detection:
//      With a 2-slot ring, AXI-GDMA is reading slot `(packed_seq + 1) % 2`
//      while Core 1 packs `packed_seq % 2`. If `completed - packed_seq >= 2`
//      either when Core 1 wakes up OR right after `pack_row_pair()` finishes,
//      GDMA lapped Core 1. We increment `underrun_count_` and fast-forward
//      `packed_seq = completed - 1` to resync onto the safest free slot.
//   3. Deferred brightness remount after Row-Pair 31:
//      Changing brightness rebuilds the GDMA OE Window descriptor chain, which
//      requires stopping DMA briefly. When `next_row_pair == 0` sees a new
//      `target_brightness_`, Row-Pair 31 is still being transmitted in the
//      other slot — so we arm `brightness_remount_armed` and perform the
//      stop/prefill/remount/start on the *next* EOF, after Row-Pair 31 finishes.
//   4. Safe shutdown ordering:
//      `shutdown()` detaches the ISR notify handle and stops DMA *before*
//      waking Core 1 with `stop_requested_`, then spins on `scanout_exited_`
//      so the GDMA EOF ISR can never notify a deleted FreeRTOS task.
// =============================================================================
#include "hub75_p4/driver.h"

#include "parlio_ring.h"
#include "row_packer.h"

#include <cinttypes>

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>

namespace hub75_p4 {

namespace {

constexpr const char *TAG = "hub75_p4";
constexpr size_t PSRAM_ALIGN = 64;
constexpr uint32_t SCANOUT_TASK_STACK_BYTES = 4096;
constexpr UBaseType_t SCANOUT_TASK_PRIORITY = 18;
constexpr BaseType_t SCANOUT_CORE = 1;

}  // namespace

Driver::~Driver() { shutdown(); }

bool Driver::init(const Config &config) {
  constexpr size_t FB_BYTES = FRAMEBUFFER_PIXELS * sizeof(uint32_t);
  constexpr uint32_t FB_CAPS = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

  for (size_t i = 0; i < 2; ++i) {
    framebuffers_[i] = static_cast<uint32_t *>(heap_caps_aligned_calloc(PSRAM_ALIGN, 1, FB_BYTES, FB_CAPS));
    if (!framebuffers_[i]) {
      ESP_LOGE(TAG, "Internal SRAM Framebuffer %zu alloc failed (%zu B, free=%zu B)", i, FB_BYTES,
               heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
      shutdown();
      return false;
    }
  }

  ring_ = new ParlioRing();
  front_idx_ = 0;
  back_idx_ = 1;
  init_config_ = config;
  init_caller_ = xTaskGetCurrentTaskHandle();
  init_ok_.store(false, std::memory_order_release);
  stop_requested_.store(false, std::memory_order_release);
  scanout_exited_.store(false, std::memory_order_release);
  swap_pending_.store(false, std::memory_order_release);
  target_brightness_.store(config.brightness, std::memory_order_release);
  applied_brightness_ = config.brightness;
  underrun_count_.store(0, std::memory_order_release);

  const BaseType_t created = xTaskCreatePinnedToCore(
      &Driver::scanout_task_entry, "hub75_scanout", SCANOUT_TASK_STACK_BYTES, this, SCANOUT_TASK_PRIORITY,
      &scanout_task_, SCANOUT_CORE);
  if (created != pdPASS) {
    ESP_LOGE(TAG, "Failed to spawn Core 1 scanout task");
    scanout_exited_.store(true, std::memory_order_release);
    shutdown();
    return false;
  }

  // Wait for Core 1 to initialize ParlioRing (pinning GDMA/PARLIO ISRs to Core 1) and start DMA.
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  if (!init_ok_.load(std::memory_order_acquire)) {
    shutdown();
    return false;
  }

  ESP_LOGI(TAG,
           "HUB75 P4 driver started on Core 1: %zux%zu RGBX8888 (2x%zu KB PSRAM, %zu SRAM slots, pack=%" PRIu32
           "us flush=%" PRIu32 "us, free_internal=%zu B)",
           WIDTH, HEIGHT, FB_BYTES / 1024, SCANOUT_SLOT_COUNT, row_pack_us_, row_flush_us_,
           heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  return true;
}

void Driver::shutdown() {
  // Quiesce DMA notifications before stopping Core 1 so the EOF ISR cannot notify a deleted task.
  if (ring_) {
    ring_->set_notify_task(nullptr);
    ring_->stop();
  }
  if (scanout_task_) {
    stop_requested_.store(true, std::memory_order_release);
    xTaskNotifyGive(scanout_task_);
    while (!scanout_exited_.load(std::memory_order_acquire)) {
      vTaskDelay(1);
    }
    scanout_task_ = nullptr;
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
  constexpr TickType_t PRESENT_TIMEOUT_TICKS = pdMS_TO_TICKS(250);
  presenter_task_.store(xTaskGetCurrentTaskHandle(), std::memory_order_release);
  swap_pending_.store(true, std::memory_order_release);
  if (ulTaskNotifyTake(pdTRUE, PRESENT_TIMEOUT_TICKS) == 0) {
    presenter_task_.store(nullptr, std::memory_order_release);
    swap_pending_.store(false, std::memory_order_release);
    ESP_LOGE(TAG, "present() timed out waiting for vsync swap (completed_slots=%" PRIu32 ")",
             ring_ ? ring_->completed_slots() : 0);
  }
}

void Driver::set_brightness(uint8_t brightness) { target_brightness_.store(brightness, std::memory_order_release); }

uint32_t Driver::underrun_count() const { return underrun_count_.load(std::memory_order_relaxed); }

uint32_t Driver::row_pack_us() const { return row_pack_us_; }

uint32_t Driver::row_flush_us() const { return row_flush_us_; }

void Driver::prefill_ring() {
  const uint32_t *front = framebuffers_[front_idx_];
  int64_t pack_total_us = 0;
  int64_t flush_total_us = 0;
  for (size_t s = 0; s < SCANOUT_SLOT_COUNT; ++s) {
    const int64_t t0 = esp_timer_get_time();
    pack_row_pair(front, static_cast<uint8_t>(s % ROW_PAIRS), ring_->slot_write_view(s));
    const int64_t t1 = esp_timer_get_time();
    ring_->flush_slot(s);
    const int64_t t2 = esp_timer_get_time();
    pack_total_us += (t1 - t0);
    flush_total_us += (t2 - t1);
  }
  row_pack_us_ = static_cast<uint32_t>(pack_total_us / static_cast<int64_t>(SCANOUT_SLOT_COUNT));
  row_flush_us_ = static_cast<uint32_t>(flush_total_us / static_cast<int64_t>(SCANOUT_SLOT_COUNT));
}

void Driver::scanout_task_entry(void *arg) {
  auto *self = static_cast<Driver *>(arg);
  if (!self->ring_->init(self->init_config_)) {
    self->init_ok_.store(false, std::memory_order_release);
    xTaskNotifyGive(self->init_caller_);
    self->scanout_exited_.store(true, std::memory_order_release);
    vTaskDelete(nullptr);
    return;
  }

  self->prefill_ring();
  self->ring_->set_notify_task(xTaskGetCurrentTaskHandle());
  self->ring_->start();
  self->init_ok_.store(true, std::memory_order_release);
  xTaskNotifyGive(self->init_caller_);

  self->scanout_loop();
  self->scanout_exited_.store(true, std::memory_order_release);
  vTaskDelete(nullptr);
}

// Wakes on every Scanout Slot EOF from AXI-GDMA, packs the next Row-Pair into the completed slot,
// detects Underruns before and after packing, swaps Framebuffers at Row-Pair 0, and applies
// brightness changes only after Row-Pair 31 finishes transmitting.
void Driver::scanout_loop() {
  uint32_t packed_seq = 0;
  uint8_t next_row_pair = static_cast<uint8_t>(SCANOUT_SLOT_COUNT % ROW_PAIRS);
  bool brightness_remount_armed = false;
  bool defer_lower_half = false;

  while (!stop_requested_.load(std::memory_order_acquire)) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (stop_requested_.load(std::memory_order_acquire)) {
      break;
    }

    uint32_t completed = ring_->completed_slots();
    if (completed == packed_seq) {
      continue;
    }
    const bool lapped_before = record_underrun_if_lapped(completed, packed_seq);

    for (size_t burst = 0; burst < SCANOUT_SLOT_COUNT && packed_seq != completed; ++burst) {
      if (brightness_remount_armed) {
        brightness_remount_armed = false;
        apply_brightness_remount();
        packed_seq = 0;
        next_row_pair = static_cast<uint8_t>(SCANOUT_SLOT_COUNT % ROW_PAIRS);
        break;
      }

      if (next_row_pair == 0) {
        if (defer_lower_half) {
          defer_lower_half = false;
          if (TaskHandle_t presenter = presenter_task_.exchange(nullptr, std::memory_order_acq_rel)) {
            xTaskNotifyGive(presenter);
          }
        } else if (swap_pending_.load(std::memory_order_acquire)) {
          std::swap(front_idx_, back_idx_);
          swap_pending_.store(false, std::memory_order_release);
          defer_lower_half = true;
        }
        brightness_remount_armed =
            !defer_lower_half && (target_brightness_.load(std::memory_order_acquire) != applied_brightness_);
      }

      const size_t slot_idx = packed_seq % SCANOUT_SLOT_COUNT;
      const uint32_t *upper_fb = framebuffers_[front_idx_];
      const uint32_t *lower_fb = defer_lower_half ? framebuffers_[back_idx_] : upper_fb;
      pack_row_pair(upper_fb, lower_fb, next_row_pair, ring_->slot_write_view(slot_idx));
      ring_->flush_slot(slot_idx);

      const uint32_t completed_after = ring_->completed_slots();
      completed = completed_after;
      if (!record_underrun_if_lapped(completed_after, packed_seq)) {
        ++packed_seq;
      } else if (lapped_before) {
        taskYIELD();
        break;
      }
      next_row_pair = static_cast<uint8_t>((next_row_pair + 1) % ROW_PAIRS);
    }
  }
}

bool Driver::record_underrun_if_lapped(uint32_t completed, uint32_t &packed_seq) {
  const uint32_t pending = completed - packed_seq;
  if (pending < SCANOUT_SLOT_COUNT) {
    return false;
  }
  underrun_count_.fetch_add(pending - SCANOUT_SLOT_COUNT + 1, std::memory_order_relaxed);
  packed_seq = completed - 1;
  return true;
}

void Driver::apply_brightness_remount() {
  const uint8_t desired = target_brightness_.load(std::memory_order_acquire);
  applied_brightness_ = desired;
  ring_->stop();
  prefill_ring();
  ring_->remount_brightness(desired);
  ring_->start();
}

}  // namespace hub75_p4
