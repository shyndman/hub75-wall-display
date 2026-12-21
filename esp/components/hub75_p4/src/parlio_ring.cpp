// =============================================================================
// parlio_ring.cpp — ESP32-P4 PARLIO TX LL + circular AXI-GDMA Scanout Slot ring
// =============================================================================
//
// How this file serves the wall display goal:
//   Instead of holding all 32 Row-Pairs (~272 KB) in internal SRAM, ParlioRing
//   keeps only two Scanout Slots (~16 KB) in internal SRAM and lets AXI-GDMA
//   loop over them forever at 32 MHz. That frees ~256 KB of internal SRAM for
//   double buffering (via PSRAM) and future networking/image-decoding work
//   while maintaining rock-solid, zero-underrun PARLIO timing.
//
// Tricky hardware details:
//   1. Non-cacheable L2MEM mirrors (`CACHE_LL_L2MEM_NON_CACHE_ADDR`):
//      ESP32-P4's L2 cache sits between CPU cores and L2MEM, whereas AXI-GDMA
//      reads L2MEM directly. After allocating each slot, we writeback+invalidate
//      its cache lines once (`esp_cache_msync`) and give Core 1 the uncached
//      mirror pointers (`*_nc`). Core 1 writes land straight in L2MEM with zero
//      per-row cache flushes and zero stale-cache tearing.
//   2. MSB clock-gating (`BIT_CLK_GATE` = bit 15):
//      PARLIO TX is configured with 16-bit bus width and MSB clock-gating
//      (`parlio_ll_tx_enable_clock_gating`). Pixel words set bit 15 so CLK
//      toggles and shifts data into the HUB75 chain; OE padding words clear
//      bit 15 so CLK stays quiet while OE holds the latched Bit Plane lit or
//      blanked.
//   3. Continuous circular GDMA chain (`GDMA_FINAL_LINK_TO_DEFAULT` vs `HEAD`):
//      Every Scanout Slot is mounted as a sequence of descriptors: for each of
//      the 8 Bit Planes, one 512-word pixel descriptor followed by 0..N reusable
//      256-word `pad_off`/`pad_on` OE Window descriptors. Only the final
//      descriptor of each slot sets `mark_eof = true` (firing `on_gdma_tx_eof`
//      to wake Core 1), and only the very last descriptor of the last slot sets
//      `GDMA_FINAL_LINK_TO_HEAD` to close the loop; every intermediate segment
//      MUST use `GDMA_FINAL_LINK_TO_DEFAULT` so GDMA chains through the list.
//   4. Dummy transfer length (`PARLIO_LOOP_DUMMY_BIT_LEN`):
//      PARLIO TX LL requires a non-zero bit length even when AXI-GDMA loops
//      indefinitely; `PARLIO_LL_TX_EOF_COND_DATA_LEN` with `0x01` keeps the TX
//      engine running continuously without halting on GDMA EOF markers.
// =============================================================================
#include "parlio_ring.h"

#include <algorithm>
#include <cinttypes>

#include <driver/gpio.h>
#include <esp_attr.h>
#include <esp_cache.h>
#include <esp_clk_tree.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_private/esp_clk_tree_common.h>
#include <esp_private/gpio.h>
#include <esp_private/periph_ctrl.h>
#include <esp_rom_gpio.h>
#include <hal/cache_ll.h>
#include <hal/gdma_channel.h>
#include <hal/gdma_ll.h>
#include <hal/hal_utils.h>
#include <hal/parlio_ll.h>
#include <hal/parlio_periph.h>
#include <soc/io_mux_reg.h>
#include <soc/parl_io_struct.h>

namespace hub75_p4 {

namespace {

constexpr const char *TAG = "hub75_p4.ring";
constexpr size_t CACHE_LINE_ALIGN = 64;
constexpr size_t DMA_DESC_ALIGN = 8;
constexpr size_t DMA_BURST_BYTES = 64;
constexpr uint32_t PARLIO_PLL_HZ = 160'000'000;
// Worst-case OE Window splits per Bit Plane: leading blank + active on + trailing blank.
constexpr size_t MAX_OE_RUNS_PER_BIT_PLANE = 3;
// Non-zero dummy transfer length required by PARLIO TX LL in continuous circular DMA mode.
constexpr uint32_t PARLIO_LOOP_DUMMY_BIT_LEN = 0x01;

void IRAM_ATTR parlio_tx_isr(void * /*arg*/) {
  const uint32_t status = parlio_ll_tx_get_interrupt_status(&PARL_IO);
  if (status != 0) {
    parlio_ll_clear_interrupt_status(&PARL_IO, status);
  }
}

void route_hub75_gpios(const Pins &p) {
  const int8_t all_pins[] = {p.r1, p.g1, p.b1, p.r2, p.g2, p.b2, p.a, p.b, p.c, p.d, p.e, p.lat, p.oe, p.clk};
  uint64_t pin_mask = 0;
  for (int8_t pin : all_pins) {
    pin_mask |= 1ULL << pin;
  }
  gpio_config_t io_conf{};
  io_conf.pin_bit_mask = pin_mask;
  io_conf.mode = GPIO_MODE_OUTPUT;
  io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
  io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
  io_conf.intr_type = GPIO_INTR_DISABLE;
  gpio_config(&io_conf);
  for (int8_t pin : all_pins) {
    gpio_set_drive_capability(static_cast<gpio_num_t>(pin), GPIO_DRIVE_CAP_2);
  }
  gpio_set_level(static_cast<gpio_num_t>(p.oe), 1);  // Blanked until transfer starts

  const auto &parlio_group = soc_parlio_signals[0];
  const int data_pins[16] = {
      p.b2, p.b1, p.g2, p.g1, p.r2, p.r1, GPIO_NUM_NC, GPIO_NUM_NC,
      p.oe, p.lat, p.a, p.b, p.c, p.d, p.e, GPIO_NUM_NC,
  };
  for (size_t i = 0; i < 16; ++i) {
    if (data_pins[i] >= 0) {
      gpio_func_sel(static_cast<gpio_num_t>(data_pins[i]), PIN_FUNC_GPIO);
      esp_rom_gpio_connect_out_signal(data_pins[i], parlio_group.tx_units[0].data_sigs[i], false, false);
    }
  }
  gpio_func_sel(static_cast<gpio_num_t>(p.clk), PIN_FUNC_GPIO);
  esp_rom_gpio_connect_out_signal(p.clk, parlio_group.tx_units[0].clk_out_sig, false, false);
}

size_t count_slot_segments(uint8_t brightness) {
  size_t segs = 0;
  for (uint8_t bit_plane = 0; bit_plane < BIT_DEPTH; ++bit_plane) {
    const OeWindow win = compute_oe_window(bit_plane, brightness);
    segs += 1;
    segs += (win.leading_blank + PAD_CHUNK_WORDS - 1) / PAD_CHUNK_WORDS;
    segs += (win.active_on + PAD_CHUNK_WORDS - 1) / PAD_CHUNK_WORDS;
    segs += (win.trailing_blank + PAD_CHUNK_WORDS - 1) / PAD_CHUNK_WORDS;
  }
  return segs;
}

}  // namespace

ParlioRing::~ParlioRing() { shutdown(); }

bool ParlioRing::init(const Config &config) {
  if (!allocate_slots() || !configure_gpio_and_parlio(config) || !configure_gdma_ring() ||
      !mount_ring(config.brightness)) {
    shutdown();
    return false;
  }
  return true;
}

void ParlioRing::set_notify_task(TaskHandle_t task) { notify_task_.store(task, std::memory_order_release); }

// Resets PARLIO TX clock/FIFO, launches circular AXI-GDMA from descriptor 0, and enables clock gating.
void ParlioRing::start() {
  if (running_) {
    return;
  }
  parlio_ll_clear_interrupt_status(&PARL_IO, PARLIO_LL_EVENT_TX_MASK);
  parlio_ll_enable_interrupt(&PARL_IO, PARLIO_LL_EVENT_TX_MASK, true);

  PERIPH_RCC_ATOMIC() {
    parlio_ll_tx_reset_clock(&PARL_IO);
    parlio_ll_tx_enable_clock(&PARL_IO, false);
  }
  parlio_ll_tx_reset_fifo(&PARL_IO);
  parlio_ll_tx_set_idle_data_value(&PARL_IO, BIT_OE);
  parlio_ll_tx_set_eof_condition(&PARL_IO, PARLIO_LL_TX_EOF_COND_DATA_LEN);
  parlio_ll_tx_set_trans_bit_len(&PARL_IO, PARLIO_LOOP_DUMMY_BIT_LEN);

  gdma_start(dma_chan_, gdma_link_get_head_addr(dma_link_));
  while (!parlio_ll_tx_is_ready(&PARL_IO)) {
  }
  parlio_ll_tx_start(&PARL_IO, true);
  PERIPH_RCC_ATOMIC() { parlio_ll_tx_enable_clock(&PARL_IO, true); }

  running_ = true;
}

void ParlioRing::stop() {
  if (!running_) {
    return;
  }
  PERIPH_RCC_ATOMIC() {
    parlio_ll_tx_enable_clock(&PARL_IO, false);
    parlio_ll_tx_reset_clock(&PARL_IO);
  }
  if (dma_chan_) {
    gdma_stop(dma_chan_);
    gdma_reset(dma_chan_);
  }
  parlio_ll_tx_reset_fifo(&PARL_IO);
  parlio_ll_tx_start(&PARL_IO, false);
  parlio_ll_enable_interrupt(&PARL_IO, PARLIO_LL_EVENT_TX_MASK, false);
  running_ = false;
}

bool ParlioRing::remount_brightness(uint8_t brightness) {
  completed_slots_.store(0, std::memory_order_release);
  return mount_ring(brightness);
}

void ParlioRing::shutdown() {
  stop();
  notify_task_.store(nullptr, std::memory_order_release);

  if (parlio_intr_) {
    esp_intr_free(parlio_intr_);
    parlio_intr_ = nullptr;
  }
  if (dma_chan_) {
    gdma_disconnect(dma_chan_);
    gdma_del_channel(dma_chan_);
    dma_chan_ = nullptr;
  }
  if (dma_link_) {
    gdma_del_link_list(dma_link_);
    dma_link_ = nullptr;
  }
  for (auto &slot : slots_) {
    heap_caps_free(slot.pixels_dma);
    heap_caps_free(slot.pad_on_dma);
    heap_caps_free(slot.pad_off_dma);
    slot = {};
  }
}

bool ParlioRing::allocate_slots() {
  constexpr uint32_t SRAM_CAPS = MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL;
  constexpr size_t PIXEL_BYTES = BIT_DEPTH * WIDTH * sizeof(uint16_t);
  constexpr size_t PAD_BYTES = PAD_CHUNK_WORDS * sizeof(uint16_t);

  for (size_t s = 0; s < SCANOUT_SLOT_COUNT; ++s) {
    auto &slot = slots_[s];
    slot.pixels_dma = static_cast<uint16_t *>(heap_caps_aligned_calloc(CACHE_LINE_ALIGN, 1, PIXEL_BYTES, SRAM_CAPS));
    slot.pad_on_dma = static_cast<uint16_t *>(heap_caps_aligned_calloc(CACHE_LINE_ALIGN, 1, PAD_BYTES, SRAM_CAPS));
    slot.pad_off_dma = static_cast<uint16_t *>(heap_caps_aligned_calloc(CACHE_LINE_ALIGN, 1, PAD_BYTES, SRAM_CAPS));
    if (!slot.pixels_dma || !slot.pad_on_dma || !slot.pad_off_dma) {
      ESP_LOGE(TAG, "Internal SRAM alloc failed for Scanout Slot %zu (free=%zu B)", s,
               heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
      return false;
    }

    // Write back and invalidate L2MEM lines once; Core 1 writes via non-cacheable mirrors afterward.
    esp_cache_msync(slot.pixels_dma, PIXEL_BYTES, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE);
    esp_cache_msync(slot.pad_on_dma, PAD_BYTES, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE);
    esp_cache_msync(slot.pad_off_dma, PAD_BYTES, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE);

    slot.pixels_nc = reinterpret_cast<uint16_t *>(CACHE_LL_L2MEM_NON_CACHE_ADDR(slot.pixels_dma));
    slot.pad_on_nc = reinterpret_cast<uint16_t *>(CACHE_LL_L2MEM_NON_CACHE_ADDR(slot.pad_on_dma));
    slot.pad_off_nc = reinterpret_cast<uint16_t *>(CACHE_LL_L2MEM_NON_CACHE_ADDR(slot.pad_off_dma));
  }

  const size_t total_kb = (SCANOUT_SLOT_COUNT * (PIXEL_BYTES + 2 * PAD_BYTES)) / 1024;
  ESP_LOGI(TAG, "Allocated %zu internal-SRAM Scanout Slots (%zu KB total)", SCANOUT_SLOT_COUNT, total_kb);
  return true;
}

// Configures all 14 HUB75 GPIOs, 16-bit clock-gated PARLIO TX LL, and output signal routing.
bool ParlioRing::configure_gpio_and_parlio(const Config &config) {
  PERIPH_RCC_ATOMIC() {
    parlio_ll_enable_bus_clock(0, true);
    parlio_ll_reset_register(0);
  }
  esp_err_t err = esp_clk_tree_enable_src(static_cast<soc_module_clk_t>(PARLIO_CLK_SRC_DEFAULT), true);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to enable PARLIO clock source: %s", esp_err_to_name(err));
    return false;
  }

  hal_utils_clk_div_t clk_div{};
  clk_div.integer = std::max<uint32_t>(1, PARLIO_PLL_HZ / config.clock_hz);
  PERIPH_RCC_ATOMIC() {
    parlio_ll_tx_enable_clock(&PARL_IO, true);
    parlio_ll_tx_set_clock_source(&PARL_IO, PARLIO_CLK_SRC_DEFAULT);
    parlio_ll_tx_set_clock_div(&PARL_IO, &clk_div);
    parlio_ll_tx_reset_clock(&PARL_IO);
  }
  parlio_ll_tx_reset_fifo(&PARL_IO);
  PERIPH_RCC_ATOMIC() { parlio_ll_tx_enable_clock(&PARL_IO, false); }

  parlio_ll_tx_enable_clock_gating(&PARL_IO, true);
  parlio_ll_tx_set_bus_width(&PARL_IO, 16);
  parlio_ll_tx_set_valid_delay(&PARL_IO, 0, 0);
#if HAL_CONFIG(CHIP_SUPPORT_MIN_REV) >= 300
  parlio_ll_tx_clock_gating_from_valid(&PARL_IO, false);
#else
  parlio_ll_tx_treat_msb_as_valid(&PARL_IO, false);
#endif
  parlio_ll_tx_set_shift_clock_edge(&PARL_IO,
                                    config.clk_phase_inverted ? PARLIO_SHIFT_EDGE_POS : PARLIO_SHIFT_EDGE_NEG);
  parlio_ll_clear_interrupt_status(&PARL_IO, PARLIO_LL_EVENT_TX_MASK);

  err = esp_intr_alloc_intrstatus(soc_parlio_signals[0].tx_irq_id, ESP_INTR_FLAG_LOWMED | ESP_INTR_FLAG_IRAM,
                                  reinterpret_cast<uint32_t>(parlio_ll_get_interrupt_status_reg(&PARL_IO)),
                                  PARLIO_LL_EVENT_TX_MASK, parlio_tx_isr, nullptr, &parlio_intr_);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to install PARLIO TX ISR: %s", esp_err_to_name(err));
    return false;
  }

  route_hub75_gpios(config.pins);
  ESP_LOGI(TAG, "PARLIO TX ready: clk=%.2f MHz (div=%" PRIu32 ")",
           static_cast<float>(PARLIO_PLL_HZ / clk_div.integer) / 1e6f, clk_div.integer);
  return true;
}

// Allocates the AXI-GDMA TX channel, registers the EOF ISR, and allocates the circular descriptor list.
bool ParlioRing::configure_gdma_ring() {
  gdma_channel_alloc_config_t dma_cfg{};
  dma_cfg.flags.isr_cache_safe = true;
  esp_err_t err = gdma_new_axi_channel(&dma_cfg, &dma_chan_, nullptr);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to allocate AXI-GDMA TX channel: %s", esp_err_to_name(err));
    return false;
  }

  gdma_connect(dma_chan_, GDMA_MAKE_TRIGGER(GDMA_TRIG_PERIPH_PARLIO, 0));

  gdma_transfer_config_t xfer{};
  xfer.max_data_burst_size = DMA_BURST_BYTES;
  xfer.access_ext_mem = false;
  err = gdma_config_transfer(dma_chan_, &xfer);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to configure AXI-GDMA transfer: %s", esp_err_to_name(err));
    return false;
  }
  gdma_set_priority(dma_chan_, GDMA_LL_CHANNEL_MAX_PRIORITY);

  gdma_tx_event_callbacks_t cbs{};
  cbs.on_trans_eof = &ParlioRing::on_gdma_tx_eof;
  err = gdma_register_tx_event_callbacks(dma_chan_, &cbs, this);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to register AXI-GDMA EOF callback: %s", esp_err_to_name(err));
    return false;
  }

  size_t per_slot_cap = 0;
  for (uint8_t bit_plane = 0; bit_plane < BIT_DEPTH; ++bit_plane) {
    const size_t pad = bcm_padding_words(bit_plane);
    per_slot_cap += 1 + ((pad + PAD_CHUNK_WORDS - 1) / PAD_CHUNK_WORDS) + MAX_OE_RUNS_PER_BIT_PLANE;
  }
  const size_t ring_capacity = per_slot_cap * SCANOUT_SLOT_COUNT;

  gdma_link_list_config_t link_cfg{};
  link_cfg.item_alignment = DMA_DESC_ALIGN;
  link_cfg.num_items = ring_capacity;
  link_cfg.flags.items_in_ext_mem = false;
  err = gdma_new_link_list(&link_cfg, &dma_link_);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to allocate GDMA link list (%zu items): %s", ring_capacity, esp_err_to_name(err));
    return false;
  }

  ESP_LOGI(TAG, "AXI-GDMA ring ready: %zu descriptors", ring_capacity);
  return true;
}

// Mounts all Scanout Slots into one closed circular GDMA chain, marking EOF at each slot boundary.
bool ParlioRing::mount_ring(uint8_t brightness) {
  const size_t segs_per_slot = count_slot_segments(brightness);
  const size_t total_segs = segs_per_slot * SCANOUT_SLOT_COUNT;

  size_t idx = 0;
  for (size_t s = 0; s < SCANOUT_SLOT_COUNT; ++s) {
    const size_t slot_end_idx = (s + 1) * segs_per_slot;
    auto mount_seg = [&](void *buf, size_t bytes) -> bool {
      gdma_buffer_mount_config_t cfg{};
      cfg.buffer = buf;
      cfg.buffer_alignment = 1;
      cfg.length = bytes;
      cfg.flags.mark_eof = (idx + 1 == slot_end_idx);
      cfg.flags.mark_final = (idx + 1 == total_segs) ? GDMA_FINAL_LINK_TO_HEAD : GDMA_FINAL_LINK_TO_DEFAULT;
      const esp_err_t err = gdma_link_mount_buffers(dma_link_, static_cast<int>(idx), &cfg, 1, nullptr);
      if (err != ESP_OK) {
        ESP_LOGE(TAG, "gdma_link_mount_buffers failed at %zu/%zu: %s", idx, total_segs, esp_err_to_name(err));
        return false;
      }
      ++idx;
      return true;
    };

    auto mount_pad = [&](uint16_t *pad_buf, size_t words) -> bool {
      while (words > 0) {
        const size_t chunk = std::min(words, PAD_CHUNK_WORDS);
        if (!mount_seg(pad_buf, chunk * sizeof(uint16_t))) {
          return false;
        }
        words -= chunk;
      }
      return true;
    };

    for (uint8_t bit_plane = 0; bit_plane < BIT_DEPTH; ++bit_plane) {
      uint16_t *pixels = slots_[s].pixels_dma + static_cast<size_t>(bit_plane) * WIDTH;
      const OeWindow win = compute_oe_window(bit_plane, brightness);
      if (!mount_seg(pixels, WIDTH * sizeof(uint16_t)) || !mount_pad(slots_[s].pad_off_dma, win.leading_blank) ||
          !mount_pad(slots_[s].pad_on_dma, win.active_on) || !mount_pad(slots_[s].pad_off_dma, win.trailing_blank)) {
        return false;
      }
    }
  }
  return true;
}

bool IRAM_ATTR ParlioRing::on_gdma_tx_eof(gdma_channel_handle_t /*chan*/, gdma_event_data_t * /*event_data*/,
                                          void *user_data) {
  auto *self = static_cast<ParlioRing *>(user_data);
  self->completed_slots_.fetch_add(1, std::memory_order_release);

  BaseType_t high_prio_woken = pdFALSE;
  TaskHandle_t task = self->notify_task_.load(std::memory_order_acquire);
  if (task != nullptr) {
    vTaskNotifyGiveFromISR(task, &high_prio_woken);
  }
  return high_prio_woken == pdTRUE;
}

}  // namespace hub75_p4
