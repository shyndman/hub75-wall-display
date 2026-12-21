// SPDX-FileCopyrightText: 2025 Stuart Parmenter
// SPDX-License-Identifier: MIT
//
// @file parlio_dma.cpp
// @brief PARLIO implementation for HUB75 (ESP32-P4/S31/C6)
//
// Uses PARLIO TX peripheral with optional clock gating (MSB bit controls PCLK on P4)
// to embed BCM timing directly in buffer data, eliminating descriptor repetition.

#include <sdkconfig.h>
#include <esp_idf_version.h>
#include <soc/soc_caps.h>  // For SOC_PARLIO_SUPPORTED and SOC_PARLIO_TX_CLK_SUPPORT_GATING

// Only compile for chips with PARLIO peripheral (ESP32-P4, ESP32-C6, etc.)
#ifdef SOC_PARLIO_SUPPORTED

#include "parlio_dma.h"
#include "../../color/color_convert.h"  // For RGB565 scaling utilities
#include "../../panels/scan_patterns.h"
#include "../../panels/panel_layout.h"
#include <cassert>
#include <cinttypes>
#include <cstring>
#include <algorithm>
#include <esp_log.h>
#include <driver/gpio.h>
#include <esp_heap_caps.h>
#include <esp_cache.h>
#include <esp_attr.h>
#include <esp_rom_sys.h>

#if defined(CONFIG_IDF_TARGET_ESP32P4)
#include <esp_clk_tree.h>
#include <esp_intr_alloc.h>
#include <esp_private/esp_clk_tree_common.h>
#include <esp_private/gdma.h>
#include <esp_private/gdma_link.h>
#include <esp_private/gpio.h>
#include <esp_private/periph_ctrl.h>
#include <esp_rom_gpio.h>
#include <hal/cache_ll.h>
#include <hal/gdma_ll.h>
#include <hal/hal_utils.h>
#include <hal/parlio_ll.h>
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
#include <hal/gdma_channel.h>
#include <hal/parlio_periph.h>
#else
#include <soc/gdma_channel.h>
#include <soc/parlio_periph.h>
#endif
#include <soc/io_mux_reg.h>
#include <soc/parl_io_struct.h>
#endif

#if defined(CONFIG_IDF_TARGET_ESP32S31)
// ESP32-S31: a software reset (esp_restart, panic, task WDT) does not stop the AXI-DMA channel
// that feeds PARLIO in loop mode. IDF then resets the AXI-DMA group mid-transfer on the next boot,
// which wedges the channel (parlio_tx_unit_transmit() spins forever waiting for tx_ready).
// ESP32-P4 aborts AXI-DMA channels in esp_system_reset_modules_on_exit(); S31 does not (yet),
// so do it here.
#include <esp_system.h>
#include <esp_rom_sys.h>
#include <hal/axi_dma_ll.h>
#include <hal/gdma_ll.h>  // GDMA_LL_AXI_PAIRS_PER_GROUP (no longer pulled in by axi_dma_ll.h on IDF master)
#include <hal/gdma_channel.h>
#include <soc/hp_sys_clkrst_struct.h>
#define HUB75_S31_AXI_DMA_WORKAROUND 1
#endif

static const char *const TAG = "ParlioDma";

namespace hub75 {

#if defined(HUB75_S31_AXI_DMA_WORKAROUND)
// Abort any AXI-DMA TX channel still connected to PARLIO (left running by a previous boot or about
// to be left running by a restart). Safe to call when the channels are idle.
static void s31_abort_parlio_axi_dma(bool log) {
  if (!HP_SYS_CLKRST.axi_pdma_ctrl0.reg_axi_pdma_sys_clk_en) {
    return;  // AXI-DMA clock off: nothing can be running
  }
  axi_dma_dev_t *dev = AXI_DMA_LL_GET_HW(0);
  for (uint32_t ch = 0; ch < GDMA_LL_AXI_PAIRS_PER_GROUP; ch++) {
    if (dev->out[ch].conf.out_peri_sel.peri_out_sel_chn != SOC_GDMA_TRIG_PERIPH_PARLIO0) {
      continue;
    }
    axi_dma_ll_tx_abort(dev, ch, true);
    uint32_t wait_us = 0;
    while (!axi_dma_ll_tx_is_reset_avail(dev, ch) && wait_us < 10000) {
      esp_rom_delay_us(10);
      wait_us += 10;
    }
    axi_dma_ll_tx_reset_channel(dev, ch);
    axi_dma_ll_tx_abort(dev, ch, false);
    axi_dma_ll_tx_connect_to_periph(dev, ch, 63);  // back to reset default (unconnected)
    if (log) {
      ESP_LOGW(TAG, "Stopped stale AXI-DMA channel %u left running by previous boot (%s after %u us)", (unsigned) ch,
               wait_us < 10000 ? "idle" : "timeout", (unsigned) wait_us);
    }
  }
}

static void s31_shutdown_handler() { s31_abort_parlio_axi_dma(false); }
#endif

// HUB75 16-bit word layout for PARLIO peripheral
// Bit layout: [CLK|ADDR(5-bit)|LAT|OE|--|--|R1|R2|G1|G2|B1|B2]
enum HUB75WordBits : uint16_t {
  B2_BIT = 0,  // Lower half blue (data_pins[0])
  B1_BIT = 1,  // Upper half blue (data_pins[1])
  G2_BIT = 2,  // Lower half green (data_pins[2])
  G1_BIT = 3,  // Upper half green (data_pins[3])
  R2_BIT = 4,  // Lower half red (data_pins[4])
  R1_BIT = 5,  // Upper half red (data_pins[5])
  // Bits 6-7: Unused
  OE_BIT = 8,
  LAT_BIT = 9,
  // Bits 10-14: Row address (5-bit field, shifted << 10)
  CLK_GATE_BIT =
      15,  // MSB: clock gate control (1=enabled, 0=disabled) - only on chips with SOC_PARLIO_TX_CLK_SUPPORT_GATING
};

// Address field (not individual bits)
constexpr int ADDR_SHIFT = 10;
constexpr uint16_t ADDR_MASK = 0x1F;  // 5-bit address (0-31)

// Combined RGB masks (used for clearing RGB bits in buffers)
constexpr uint16_t RGB_UPPER_MASK = (1 << R1_BIT) | (1 << G1_BIT) | (1 << B1_BIT);
constexpr uint16_t RGB_LOWER_MASK = (1 << R2_BIT) | (1 << G2_BIT) | (1 << B2_BIT);
constexpr uint16_t RGB_MASK = RGB_UPPER_MASK | RGB_LOWER_MASK;  // 0x003F

// Bit clear masks
constexpr uint16_t OE_CLEAR_MASK = ~(1 << OE_BIT);
constexpr uint16_t RGB_CLEAR_MASK = ~RGB_MASK;  // Clear RGB bits 0-5

ParlioDma::ParlioDma(const Hub75Config &config)
    : PlatformDma(config),
      tx_unit_(nullptr),
      bit_depth_(HUB75_BIT_DEPTH),
      lsbMsbTransitionBit_(0),
      actual_clock_hz_(resolve_actual_clock_speed(config.output_clock_speed)),
      panel_width_(config.panel_width),
      panel_height_(config.panel_height),
      layout_rows_(config.layout_rows),
      layout_cols_(config.layout_cols),
      virtual_width_(config.panel_width * config.layout_cols),
      virtual_height_(config.panel_height * config.layout_rows),
      // Use helper function to compute DMA width (doubles for four-scan panels)
      dma_width_(
          get_effective_dma_width(config.scan_wiring, config.panel_width, config.layout_rows, config.layout_cols)),
      scan_wiring_(config.scan_wiring),
      layout_(config.layout),
      needs_scan_remap_(config.scan_wiring != Hub75ScanWiring::STANDARD_TWO_SCAN),
      needs_layout_remap_(config.layout != Hub75PanelLayout::HORIZONTAL),
      rotation_(config.rotation),
      // Use helper function to compute num_rows (halves for four-scan panels)
      num_rows_(get_effective_num_rows(config.scan_wiring, config.panel_height)),
      dma_buffers_{nullptr, nullptr},
      row_buffers_{nullptr, nullptr},
      front_idx_(0),
      active_idx_(0),
      is_double_buffered_(false),
      basis_brightness_(config.brightness),
      intensity_(1.0f),
      transfer_started_(false) {
  // Initialize transmit config
  // Note: For four-scan panels, dma_width_ is doubled and num_rows_ is halved
  // to match the physical shift register layout
  transmit_config_.idle_value = 1 << OE_BIT;  // make sure nothing lights up when in idle
  transmit_config_.bitscrambler_program = nullptr;
  transmit_config_.flags.queue_nonblocking = 0;
  transmit_config_.flags.loop_transmission = 1;  // Continuous refresh
}

ParlioDma::~ParlioDma() { ParlioDma::shutdown(); }

bool ParlioDma::init() {
  ESP_LOGI(TAG, "Initializing PARLIO TX peripheral%s...",
#if HUB75_PARLIO_CLK_GATING
           " with clock gating"
#else
           ""
#endif
  );
  ESP_LOGI(TAG, "Panel: %dx%d, Layout: %dx%d, Virtual: %dx%d", panel_width_, panel_height_, layout_cols_, layout_rows_,
           virtual_width_, virtual_height_);
  ESP_LOGI(TAG, "DMA config: %dx%d (width x rows), four-scan: %s", dma_width_, num_rows_,
           is_four_scan_wiring(scan_wiring_) ? "yes" : "no");
  ESP_LOGI(TAG, "Bit depth: %d", bit_depth_);

  if (config_.row_decoder != Hub75RowDecoder::BINARY) {
    ESP_LOGE(TAG, "Row decoder mode is not supported on PARLIO backend yet");
    return false;
  }

#if defined(HUB75_S31_AXI_DMA_WORKAROUND)
  // Must run before parlio_new_tx_unit(): allocating the AXI-DMA channel resets the whole group.
  s31_abort_parlio_axi_dma(true);
  static bool shutdown_handler_registered = false;
  if (!shutdown_handler_registered) {
    shutdown_handler_registered = esp_register_shutdown_handler(s31_shutdown_handler) == ESP_OK;
  }
#endif

  // Calculate BCM timings first
  calculate_bcm_timings();

  // Initialize quadratic brightness remapping coefficients
  init_brightness_coeffs(dma_width_, config_.latch_blanking);

  // PARLIO achieves true binary BCM weights across all bit planes by right-shifting
  // the OE window on LSB planes (bit <= lsbMsbTransitionBit_), unlike GDMA's flat
  // weight-1 repetitions. Running adjust_lut_for_bcm() here would corrupt the gamma LUT.
  ESP_LOGI(TAG, "Preserving gamma LUT intact (PARLIO true-binary OE scaling, lsbMsbTransitionBit=%d)",
           lsbMsbTransitionBit_);

  // Configure GPIO
  configure_gpio();

#if defined(CONFIG_IDF_TARGET_ESP32P4) && HUB75_PARLIO_CLK_GATING
  if (init_p4_sram_scatter_gather()) {
    return true;
  }
  ESP_LOGW(TAG, "Internal-SRAM scatter-gather init failed; falling back to default PSRAM PARLIO path");
  shutdown_p4_sram_scatter_gather();
#endif

  // Configure PARLIO peripheral
  configure_parlio();

  if (!tx_unit_) {
    ESP_LOGE(TAG, "Failed to create PARLIO TX unit");
    return false;
  }

  ESP_LOGI(TAG, "PARLIO TX unit created, setting up DMA buffers...");

  // Allocate row buffers with BCM padding
  if (!allocate_row_buffers()) {
    ESP_LOGE(TAG, "Failed to allocate row buffers");
    return false;
  }

  // Initialize buffers with blank data
  initialize_blank_buffers();
  // Set OE bits for BCM control and brightness
  set_brightness_oe();

  // Enable unit BEFORE queuing transactions (required by PARLIO API!)
  ESP_LOGI(TAG, "Enabling PARLIO TX unit...");
  esp_err_t err = parlio_tx_unit_enable(tx_unit_);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to enable PARLIO TX unit: %s", esp_err_to_name(err));
    return false;
  }
  ESP_LOGI(TAG, "PARLIO TX unit enabled");

  // Build transaction queue
  if (!build_transaction_queue()) {
    ESP_LOGE(TAG, "Failed to build transaction queue");
    return false;
  }

  ESP_LOGI(TAG, "PARLIO TX initialized successfully with circular DMA");

  return true;
}

void ParlioDma::shutdown() {
#if defined(CONFIG_IDF_TARGET_ESP32P4)
  if (use_p4_sram_sg_) {
    shutdown_p4_sram_scatter_gather();
    ESP_LOGI(TAG, "Shutdown complete (P4 internal-SRAM scatter-gather)");
    return;
  }
#endif

  if (transfer_started_) {
    ParlioDma::stop_transfer();
  }

  if (tx_unit_) {
    parlio_tx_unit_disable(tx_unit_);
    parlio_del_tx_unit(tx_unit_);
    tx_unit_ = nullptr;
  }

  if (buffer_switched_sem_) {
    vSemaphoreDelete(buffer_switched_sem_);
    buffer_switched_sem_ = nullptr;
  }
  switch_cb_registered_ = false;

  // Free all allocated resources (using array structure)
  for (int i = 0; i < 2; i++) {
    // Free raw DMA buffers (single allocation per buffer, PSRAM)
    if (dma_buffers_[i]) {
      heap_caps_free(dma_buffers_[i]);
      dma_buffers_[i] = nullptr;
    }

    // Free metadata arrays
    if (row_buffers_[i]) {
      delete[] row_buffers_[i];
      row_buffers_[i] = nullptr;
    }
  }

  ESP_LOGI(TAG, "Shutdown complete");
}

void ParlioDma::configure_parlio() {
  ESP_LOGI(TAG, "Configuring PARLIO TX unit...");

  // Calculate TOTAL buffer size (all rows × all bits) for single-buffer transmission
  // Buffer structure: [pixels (LAT on last pixel)][padding]
  size_t max_buffer_size = 0;
  for (int row = 0; row < num_rows_; row++) {
    for (int bit = 0; bit < bit_depth_; bit++) {
      max_buffer_size += dma_width_ + calculate_bcm_padding(bit);
    }
  }

  // Configure PARLIO TX unit
  // Pin layout: [CLK_GATE(15)|ADDR(14-10)|LAT(9)|OE(8)|--|--|R2(4)|R1(5)|G2(2)|G1(3)|B2(0)|B1(1)]
  // Clock already resolved to nearest 160MHz/N in constructor (no jitter)
  uint32_t requested_hz = static_cast<uint32_t>(config_.output_clock_speed);
  if (actual_clock_hz_ != requested_hz) {
    ESP_LOGI(TAG, "Clock speed %u Hz rounded to %u Hz (160MHz / %u)", (unsigned int) requested_hz,
             (unsigned int) actual_clock_hz_, (unsigned int) (160000000 / actual_clock_hz_));
  }

  constexpr size_t PARLIO_DMA_BURST_BYTES = 32;  // Keep 32B burst; 128B regressed underrun rate on P4 rev1.0

  parlio_tx_unit_config_t config = {
      .clk_src = PARLIO_CLK_SRC_DEFAULT,
      .clk_in_gpio_num = GPIO_NUM_NC,  // Use internal clock
      .input_clk_src_freq_hz = 0,
      .output_clk_freq_hz = actual_clock_hz_,
      .data_width = 16,  // Full 16-bit width
      .data_gpio_nums =
          {
              (gpio_num_t) config_.pins.b2,   // 0: B2 (lower half blue)
              (gpio_num_t) config_.pins.b1,   // 1: B1 (upper half blue)
              (gpio_num_t) config_.pins.g2,   // 2: G2 (lower half green)
              (gpio_num_t) config_.pins.g1,   // 3: G1 (upper half green)
              (gpio_num_t) config_.pins.r2,   // 4: R2 (lower half red)
              (gpio_num_t) config_.pins.r1,   // 5: R1 (upper half red)
              GPIO_NUM_NC,                    // 6: Unused
              GPIO_NUM_NC,                    // 7: Unused
              (gpio_num_t) config_.pins.oe,   // 8: OE (output enable)
              (gpio_num_t) config_.pins.lat,  // 9: LAT (latch)
              (gpio_num_t) config_.pins.a,    // 10: ADDR_A
              (gpio_num_t) config_.pins.b,    // 11: ADDR_B
              (gpio_num_t) config_.pins.c,    // 12: ADDR_C
              (gpio_num_t) config_.pins.d,    // 13: ADDR_D
              (gpio_num_t) config_.pins.e,    // 14: ADDR_E (5th address bit for 64px tall panels)
              GPIO_NUM_NC                     // 15: CLK_GATE (MSB, data-controlled)
          },
      .clk_out_gpio_num = (gpio_num_t) config_.pins.clk,
      .valid_gpio_num = GPIO_NUM_NC,  // Not using valid signal
      .valid_start_delay = 0,
      .valid_stop_delay = 0,
      .trans_queue_depth = 4,  // Match ESP-IDF example (was: num_rows_ * bit_depth_)
      .max_transfer_size = max_buffer_size * sizeof(uint16_t),
      .dma_burst_size = PARLIO_DMA_BURST_BYTES,
      .sample_edge = config_.clk_phase_inverted ? PARLIO_SAMPLE_EDGE_NEG : PARLIO_SAMPLE_EDGE_POS,
      .bit_pack_order = PARLIO_BIT_PACK_ORDER_LSB,  // Explicit LSB to match ESP-IDF example
      .flags = {
#if HUB75_PARLIO_CLK_GATING
          .clk_gate_en = 1,  // Clock gating enabled (MSB controls PCLK)
#else
          .clk_gate_en = 0,  // Clock gating not supported on this chip
#endif
#if ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(6, 0, 0)
          .io_loop_back = 0,
#endif
          .allow_pd = 0,
          .invert_valid_out = 0}};

  esp_err_t err = parlio_new_tx_unit(&config, &tx_unit_);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to create PARLIO TX unit: %s", esp_err_to_name(err));
    tx_unit_ = nullptr;
    return;
  }

  ESP_LOGI(TAG, "PARLIO TX unit created successfully");
  ESP_LOGI(TAG, "  Data width: 16 bits, Clock: %.2f MHz (requested %u MHz)", actual_clock_hz_ / 1000000.0f,
           (unsigned int) (requested_hz / 1000000));
#if HUB75_PARLIO_CLK_GATING
  ESP_LOGI(TAG, "  Clock gating: ENABLED (MSB bit controls PCLK)");
#else
  ESP_LOGI(TAG, "  Clock gating: DISABLED");
#endif
  ESP_LOGI(TAG, "  Transaction queue depth: %zu, DMA burst size: %zu bytes", config.trans_queue_depth,
           config.dma_burst_size);
}

HUB75_CONST uint32_t ParlioDma::resolve_actual_clock_speed(Hub75ClockSpeed clock_speed) const {
  // ESP32-P4/S31/C6 PARLIO clock derivation:
  //   Output = PLL_F160M / divider
  //   Constraint: divider >= 2
  //
  // We use integer dividers only - no fractional dividers. Fractional dividers
  // cause clock jitter because the hardware alternates between two integer
  // dividers to approximate the fractional value. With pure integer division
  // from the stable 160 MHz PLL, every clock cycle is identical.
  //
  // The resulting frequencies may not be round numbers (e.g., 160/7 = 22.86 MHz),
  // but this is fine - what matters for signal integrity is that each clock
  // period is exactly the same, not that the frequency is a nice decimal.
  //
  // Available speeds: 32 MHz (div=5), 26.67 MHz (div=6), 22.86 MHz (div=7),
  //                   20 MHz (div=8), 17.78 MHz (div=9), 16 MHz (div=10), ...
  uint32_t requested_hz = static_cast<uint32_t>(clock_speed);
  uint32_t divider = (160000000 + requested_hz / 2) / requested_hz;  // Round to nearest
  return 160000000 / std::max(divider, uint32_t{2});
}

void ParlioDma::configure_gpio() {
  // PARLIO handles GPIO routing internally based on data_gpio_nums
  // We only need to set drive strength for better signal integrity

  gpio_num_t all_pins[] = {(gpio_num_t) config_.pins.r1, (gpio_num_t) config_.pins.g1,  (gpio_num_t) config_.pins.b1,
                           (gpio_num_t) config_.pins.r2, (gpio_num_t) config_.pins.g2,  (gpio_num_t) config_.pins.b2,
                           (gpio_num_t) config_.pins.a,  (gpio_num_t) config_.pins.b,   (gpio_num_t) config_.pins.c,
                           (gpio_num_t) config_.pins.d,  (gpio_num_t) config_.pins.lat, (gpio_num_t) config_.pins.oe,
                           (gpio_num_t) config_.pins.clk};

  for (auto pin : all_pins) {
    if (pin >= 0) {
      gpio_set_drive_capability(pin, GPIO_DRIVE_CAP_3);  // Maximum drive strength
    }
  }

  ESP_LOGI(TAG, "GPIO drive strength configured (max)");
}
void ParlioDma::calculate_bcm_timings() {
  // Calculate base buffer transmission time
  const float buffer_time_us = (dma_width_ * 1000000.0f) / actual_clock_hz_;

  ESP_LOGI(TAG, "Buffer transmission time: %.2f µs (%u pixels @ %lu Hz)", buffer_time_us, dma_width_,
           (unsigned long) actual_clock_hz_);

  // Target refresh rate
  const uint32_t target_hz = config_.min_refresh_rate;

  // Calculate optimal lsbMsbTransitionBit (same algorithm as GDMA)
  lsbMsbTransitionBit_ = 0;
  int actual_hz = 0;

  while (true) {
    // Calculate transmissions per row with current transition bit
    int transmissions = bit_depth_;  // Base: all bits shown once

    // Add BCM repetitions for bits above transition
    for (int i = lsbMsbTransitionBit_ + 1; i < bit_depth_; i++) {
      transmissions += (1 << (i - lsbMsbTransitionBit_ - 1));
    }

    // Calculate refresh rate
    const float time_per_row_us = transmissions * buffer_time_us;
    const float time_per_frame_us = time_per_row_us * num_rows_;
    actual_hz = (int) (1000000.0f / time_per_frame_us);

    ESP_LOGD(TAG, "Testing lsbMsbTransitionBit=%d: %d transmissions/row, %d Hz", lsbMsbTransitionBit_, transmissions,
             actual_hz);

    if (actual_hz >= target_hz)
      break;

    if (lsbMsbTransitionBit_ < bit_depth_ - 1) {
      lsbMsbTransitionBit_++;
    } else {
      ESP_LOGW(TAG, "Cannot achieve target %lu Hz, max is %d Hz", (unsigned long) target_hz, actual_hz);
      break;
    }
  }

  ESP_LOGI(TAG, "lsbMsbTransitionBit=%d achieves %d Hz (target %lu Hz)", lsbMsbTransitionBit_, actual_hz,
           (unsigned long) target_hz);

  if (lsbMsbTransitionBit_ > 0) {
    ESP_LOGW(TAG, "Using lsbMsbTransitionBit=%d, lower %d bits show once (reduced color depth for speed)",
             lsbMsbTransitionBit_, lsbMsbTransitionBit_ + 1);
  }
}

size_t ParlioDma::calculate_bcm_padding(uint8_t bit_plane) {
  // Calculate padding words to achieve BCM timing
  // On chips with clock gating: padding words have MSB=0 (clock disabled), panel displays during this time
  // On chips without clock gating: padding still needed, BCM timing via buffer length

  const size_t base_padding = config_.latch_blanking;

  if (bit_plane <= lsbMsbTransitionBit_) {
    // LSB bits: give them same padding as first MSB bit (repetitions=1)
    // This provides enough room for smooth brightness control on dark colors
    // Without this, LSB bits have only 2-3 words available, causing severe banding
    const size_t base_display = dma_width_ - base_padding;
    return base_padding + base_display;
  } else {
    // MSB bits: exponential BCM scaling
    // Repetition count from GDMA: (1 << (bit - lsbMsbTransitionBit - 1))
    // We add padding words proportional to the repetition count
    const size_t repetitions = (1 << (bit_plane - lsbMsbTransitionBit_ - 1));

    // Padding = base_padding + (repetitions × base_display)
    // Match GDMA's calculation: scale (dma_width - latch_blanking), not dma_width
    const size_t base_display = dma_width_ - base_padding;
    return base_padding + (repetitions * base_display);
  }
}

bool ParlioDma::allocate_row_buffers() {
  // Allocate flat array for all row/bit metadata (num_rows × bit_depth entries)
  size_t buffer_count = num_rows_ * bit_depth_;
  row_buffers_[0] = new BitPlaneBuffer[buffer_count];

  // First pass: calculate sizes for each bit plane and total memory needed
  size_t total_words = 0;
  for (int row = 0; row < num_rows_; row++) {
    for (int bit = 0; bit < bit_depth_; bit++) {
      int idx = (row * bit_depth_) + bit;
      BitPlaneBuffer &bp = row_buffers_[0][idx];

      bp.pixel_words = dma_width_;
      bp.padding_words = calculate_bcm_padding(bit);
      bp.total_words = bp.pixel_words + bp.padding_words;

      total_words += bp.total_words;

      // Log once per bit plane (sizes are identical across all rows)
      if (row == 0) {
        ESP_LOGD(TAG, "Bit %d: %zu pixel words + %zu padding = %zu total (all %d rows)", bit, bp.pixel_words,
                 bp.padding_words, bp.total_words, num_rows_);
      }
    }
  }

  size_t total_bytes = total_words * sizeof(uint16_t);
  total_buffer_bytes_ = total_bytes;  // Cache for flush_cache_to_dma() and build_transaction_queue()

  // Always allocate first buffer (buffer 0)
#if HUB75_EXTERNAL_FRAMEBUFFERS == 1
  static constexpr uint32_t DMA_MEM_CAPS = MALLOC_CAP_DMA | MALLOC_CAP_SPIRAM;
  ESP_LOGI(TAG, "Allocating buffer [0]: %zu bytes for %d rows × %d bits (PSRAM)", total_bytes, num_rows_, bit_depth_);
#else
  // Internal mode is also available on ESP32-P4.
  static constexpr uint32_t DMA_MEM_CAPS = MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL;
  ESP_LOGI(TAG, "Allocating buffer [0]: %zu bytes for %d rows × %d bits (internal RAM)", total_bytes, num_rows_,
           bit_depth_);
#endif
  dma_buffers_[0] = (uint16_t *) heap_caps_calloc(total_words, sizeof(uint16_t), DMA_MEM_CAPS);

  if (!dma_buffers_[0]) {
    ESP_LOGE(TAG, "Failed to allocate %zu bytes of DMA memory for buffer [0]", total_bytes);
    delete[] row_buffers_[0];
    row_buffers_[0] = nullptr;
    return false;
  }

  // Assign pointers within buffer allocation
  uint16_t *current_ptr = dma_buffers_[0];
  for (int row = 0; row < num_rows_; row++) {
    for (int bit = 0; bit < bit_depth_; bit++) {
      int idx = (row * bit_depth_) + bit;
      BitPlaneBuffer &bp = row_buffers_[0][idx];
      bp.data = current_ptr;
      current_ptr += bp.total_words;
    }
  }

  // Set indices for single-buffer mode (both point to buffer 0)
  front_idx_ = 0;
  active_idx_ = 0;

  // Conditionally allocate second buffer for double buffering (buffer 1)
  if (config_.double_buffer) {
    ESP_LOGI(TAG, "Allocating buffer [1]: %zu bytes (double buffering enabled)", total_bytes);
    row_buffers_[1] = new BitPlaneBuffer[buffer_count];
    dma_buffers_[1] = (uint16_t *) heap_caps_calloc(total_words, sizeof(uint16_t), DMA_MEM_CAPS);

    if (!dma_buffers_[1]) {
      ESP_LOGE(TAG, "Failed to allocate %zu bytes of DMA memory for buffer [1]", total_bytes);
      delete[] row_buffers_[1];
      row_buffers_[1] = nullptr;
      // Continue with single buffer mode
      ESP_LOGW(TAG, "Continuing in single-buffer mode");
    } else {
      // Assign pointers within buffer allocation
      current_ptr = dma_buffers_[1];
      for (int row = 0; row < num_rows_; row++) {
        for (int bit = 0; bit < bit_depth_; bit++) {
          int idx = (row * bit_depth_) + bit;
          BitPlaneBuffer &bp = row_buffers_[1][idx];
          bp.pixel_words = dma_width_;
          bp.padding_words = calculate_bcm_padding(bit);
          bp.total_words = bp.pixel_words + bp.padding_words;
          bp.data = current_ptr;
          current_ptr += bp.total_words;
        }
      }
      // Set indices for double-buffer mode (front=0, active=1)
      active_idx_ = 1;
      ESP_LOGI(TAG, "Double buffering: 2 × %zu KB = %zu KB total %s", total_bytes / 1024, (total_bytes * 2) / 1024,
               HUB75_EXTERNAL_FRAMEBUFFERS ? "PSRAM" : "internal RAM");
    }
  }

  // Set double buffer flag based on actual allocation result
  is_double_buffered_ = (dma_buffers_[1] != nullptr);
  if (is_double_buffered_) {
    setup_buffer_switch_sync();
  }

  ESP_LOGI(TAG, "Successfully allocated row buffers");
  return true;
}

void ParlioDma::start_transfer() {
#if defined(CONFIG_IDF_TARGET_ESP32P4)
  if (use_p4_sram_sg_) {
    if (!transfer_started_) {
      start_p4_sram_transfer();
    }
    return;
  }
#endif

  if (!tx_unit_ || transfer_started_) {
    return;
  }

  // Unit already enabled in init(), just mark as started
  transfer_started_ = true;
  ESP_LOGI(TAG, "PARLIO transfer marked as started (unit enabled in init)");
}

void ParlioDma::stop_transfer() {
#if defined(CONFIG_IDF_TARGET_ESP32P4)
  if (use_p4_sram_sg_) {
    if (transfer_started_) {
      stop_p4_sram_transfer();
    }
    return;
  }
#endif

  if (!tx_unit_ || !transfer_started_) {
    return;
  }

  ESP_LOGI(TAG, "Stopping PARLIO transfer");
  parlio_tx_unit_disable(tx_unit_);
  transfer_started_ = false;
}

void ParlioDma::initialize_buffer_internal(BitPlaneBuffer *buffers) {
  for (int row = 0; row < num_rows_; row++) {
    uint16_t row_addr = row & ADDR_MASK;  // 5-bit address for PARLIO

    for (int bit = 0; bit < bit_depth_; bit++) {
      int idx = (row * bit_depth_) + bit;
      BitPlaneBuffer &bp = buffers[idx];

      // Row addressing: All bit planes use current row address (no wrap-around)
      //
      // PARLIO's buffer padding provides natural LAT settling time between rows.
      // When transitioning from row 31 → row 0, row 31's final bit plane has
      // ~3,000 padding words (at 20MHz = ~150µs) where address stays at 31,
      // giving the panel's LAT circuit time to settle before row 0 begins.
      //
      // This differs from GDMA/I2S which need row 0, bit 0 to wrap around and
      // use row 31's address because descriptor chains have no padding period.

      // Initialize pixel section (LAT on last pixel)
      for (size_t x = 0; x < bp.pixel_words; x++) {
        uint16_t word = 0;
#if HUB75_PARLIO_CLK_GATING
        word |= (1 << CLK_GATE_BIT);  // MSB=1: enable clock during pixel shift (clock gating)
#endif
        word |= (row_addr << ADDR_SHIFT);  // Row address
        word |= (1 << OE_BIT);             // OE=1 (blanked during shift)

        // LAT pulse on last pixel
        if (x == bp.pixel_words - 1) {
          word |= (1 << LAT_BIT);
        }

        // RGB data = 0 (will be set by draw_pixels)
        bp.data[x] = word;
      }

      // Initialize padding section (BCM display time)
      // When clock gating supported: MSB=0 disables clock, panel displays latched data
      // When clock gating NOT supported: padding still needed for BCM timing via buffer length
      for (size_t i = 0; i < bp.padding_words; i++) {
        uint16_t word = 0;                 // MSB=0 always (clock disabled if gating supported, unused otherwise)
        word |= (row_addr << ADDR_SHIFT);  // Row address
        word |= (1 << OE_BIT);             // Default: blanked (will be adjusted by brightness)

        bp.data[bp.pixel_words + i] = word;
      }
    }
  }
}

void ParlioDma::initialize_blank_buffers() {
  if (!row_buffers_[0]) {
    ESP_LOGE(TAG, "Row buffers not allocated");
    return;
  }

  ESP_LOGI(TAG, "Initializing blank DMA buffers%s...",
#if HUB75_PARLIO_CLK_GATING
           " with clock gating"
#else
           ""
#endif
  );

  // Initialize all allocated buffers
  for (auto &row_buffer : row_buffers_) {
    if (row_buffer) {
      initialize_buffer_internal(row_buffer);
    }
  }

  ESP_LOGI(TAG, "Blank buffers initialized%s",
#if HUB75_PARLIO_CLK_GATING
           " (clock gating via MSB)"
#else
           ""
#endif
  );
}

void ParlioDma::set_brightness_oe_internal(BitPlaneBuffer *buffers, uint8_t brightness) {
  // Special case: brightness=0 means fully blanked (display off)
  if (brightness == 0) {
    for (int row = 0; row < num_rows_; row++) {
      for (int bit = 0; bit < bit_depth_; bit++) {
        BitPlaneBuffer &bp = buffers[(row * bit_depth_) + bit];
        // Blank all pixels in padding section: set OE bit HIGH
        for (size_t i = 0; i < bp.padding_words; i++) {
          bp.data[bp.pixel_words + i] |= (1 << OE_BIT);
        }
      }
    }
    return;
  }

  // Quadratic brightness remapping
  //
  // Maps user brightness through a curve anchored at three points:
  //   (1, min_brightness) - floor to preserve BCM color ratios at low brightness
  //   (128, 128) - midpoint preserved so brightness 128 feels like the perceptual midpoint
  //   (255, 255) - maximum unchanged
  //
  // See init_brightness_coeffs() for coefficient calculation.
  const int effective_brightness = remap_brightness(brightness);

  for (int row = 0; row < num_rows_; row++) {
    for (int bit = 0; bit < bit_depth_; bit++) {
      BitPlaneBuffer &bp = buffers[(row * bit_depth_) + bit];

      // For PARLIO with clock gating, brightness is controlled by OE duty cycle
      // in the padding section (where MSB=0 and panel displays)

      if (bp.padding_words == 0) {
        continue;  // No padding, skip
      }

      // CRITICAL: PARLIO Brightness Timing
      //
      // Unlike GDMA (which transmits constant-width buffer with repetitions),
      // PARLIO transmits variable-width padding with NO repetitions.
      //
      // Example bit 7 with 50% brightness:
      //   GDMA: 30 pixels enabled × 32 reps = 960 pixel-clocks (duty cycle 30/61 per transmission)
      //   PARLIO: Must enable 960 words over 1952-word padding (duty cycle 960/1952 = 49.2%)
      //
      // Key insight: Duty cycle must match to achieve same total display time
      // Formula: Scale padding by duty cycle factor (adjusted_base_pixels / base_pixels)

      const int padding_available = bp.padding_words - config_.latch_blanking;

      // PARLIO Hybrid BCM Approach
      //
      // PARLIO differs from GDMA/I2S: BCM timing comes from PADDING SIZE, not descriptor
      // repetitions. Each bit plane has different padding (bit 7 has 32x more than bit 2).
      //
      // This creates a TWO-TIER system:
      //
      // MSB bits (> lsbMsbTransitionBit): Padding size provides BCM weighting
      //   - Bit 7 has 32x more padding than bit 2 → inherently 32x longer display time
      //   - Using rightshift here would DOUBLE-WEIGHT them (padding ratio × OE ratio)
      //   - Solution: Use full padding_available, let padding size control BCM
      //
      // LSB bits (≤ lsbMsbTransitionBit): All have IDENTICAL padding (base_padding)
      //   - Without differentiation, bits 0 and 1 would contribute equally → wrong colors
      //   - Solution: Apply rightshift to reduce max_display for lower bits
      //   - Same formula as GDMA/I2S for these bits
      if (padding_available < 2) {
        for (size_t i = 0; i < bp.padding_words; i++) {
          bp.data[bp.pixel_words + i] |= (1 << OE_BIT);
        }
        continue;
      }

      // LSB bits (<= lsbMsbTransitionBit_) share the same padding_available as bit
      // (lsbMsbTransitionBit_ + 1), so right-shifting by ((lsbMsbTransitionBit_ + 1) - bit)
      // produces exact 1/2, 1/4, 1/8, ... binary weights below the first MSB plane.
      const int rightshift = (bit <= lsbMsbTransitionBit_) ? ((lsbMsbTransitionBit_ + 1) - bit) : 0;
      const int total_shift = 8 + rightshift;
      const int64_t scaled = static_cast<int64_t>(padding_available) * effective_brightness;
      const int64_t rounding = int64_t{1} << (total_shift - 1);
      int display_count = static_cast<int>((scaled + rounding) >> total_shift);

      const int min_bit_for_display = std::max(0, bit_depth_ - 1 - (effective_brightness >> 4));
      if (effective_brightness > 0 && display_count == 0 && bit >= min_bit_for_display) {
        display_count = 1;
      }

      // Safety margin: prevent ghosting by keeping at least 1 word blanked
      display_count = std::min(display_count, padding_available - 1);

      // Center the display window in padding section
      const size_t start_display = (bp.padding_words - display_count) / 2;
      const size_t end_display = start_display + display_count;

      // Set OE bits in padding section
      for (size_t i = 0; i < bp.padding_words; i++) {
        uint16_t &word = bp.data[bp.pixel_words + i];

        if (i >= start_display && i < end_display) {
          // Display enabled: OE=0
          word &= OE_CLEAR_MASK;
        } else {
          // Blanked: OE=1
          word |= (1 << OE_BIT);
        }
      }

      // CRITICAL: Latch blanking at end of padding
      // Blank last N words to prevent ghosting during row transition
      for (size_t i = 0; i < config_.latch_blanking && i < bp.padding_words; i++) {
        bp.data[bp.pixel_words + bp.padding_words - 1 - i] |= (1 << OE_BIT);
      }
    }
  }
}

void ParlioDma::set_brightness_oe() {
  if (!row_buffers_[0]) {
    ESP_LOGE(TAG, "Row buffers not allocated");
    return;
  }

  // Calculate effective brightness (0-255)
  const uint8_t brightness = (uint8_t) ((float) basis_brightness_ * intensity_);

  ESP_LOGD(TAG, "Setting brightness OE: brightness=%u (basis=%u × intensity=%.2f)", brightness, basis_brightness_,
           intensity_);

#if defined(CONFIG_IDF_TARGET_ESP32P4)
  if (use_p4_sram_sg_) {
    const bool was_running = transfer_started_;
    if (was_running) {
      stop_p4_sram_transfer();
    }
    mount_p4_scatter_gather_ring(brightness);
    if (was_running) {
      start_p4_sram_transfer();
    }
    ESP_LOGD(TAG, "Brightness OE updated (P4 internal-SRAM scatter-gather)");
    return;
  }
#endif

  // Update all allocated buffers
  for (int i = 0; i < 2; i++) {
    if (row_buffers_[i]) {
      set_brightness_oe_internal(row_buffers_[i], brightness);
      flush_cache_to_dma(i);
    }
  }

  ESP_LOGD(TAG, "Brightness OE updated");
}

void ParlioDma::flush_cache_to_dma(int buffer_idx) {
#if defined(CONFIG_IDF_TARGET_ESP32P4)
  if (use_p4_sram_sg_) {
    return;  // Non-cacheable internal L2MEM writes are immediately visible to AXI-GDMA
  }
#endif
#if SOC_CACHE_WRITEBACK_SUPPORTED
  // P4 internal SRAM is cached too; both memory choices need synchronization.
  if (!dma_buffers_[buffer_idx]) {
    return;
  }
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
  // On other chips (e.g. ESP32-S31) internal SRAM is not behind the cache, so skip it there.
  // esp_cache_get_line_size_by_addr() exists since ESP-IDF 6.0; S31 needs 6.1+ anyway.
  if (esp_cache_get_line_size_by_addr(dma_buffers_[buffer_idx]) == 0) {
    return;
  }
#endif
  esp_err_t err = esp_cache_msync(dma_buffers_[buffer_idx], total_buffer_bytes_,
                                  ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "Cache sync failed: %s", esp_err_to_name(err));
  }
#endif
}

bool ParlioDma::build_transaction_queue() {
  if (!tx_unit_) {
    ESP_LOGE(TAG, "PARLIO TX unit not initialized");
    return false;
  }

  ESP_LOGD(TAG, "Starting loop transmission...");

  // Use cached buffer size (computed once in allocate_row_buffers)
  size_t total_words = total_buffer_bytes_ / sizeof(uint16_t);
  size_t total_bits = total_buffer_bytes_ * 8;  // Convert bytes to bits

  ESP_LOGD(TAG, "Transmitting entire buffer: %zu words (%zu bytes, %zu bits)", total_words, total_buffer_bytes_,
           total_bits);
  ESP_LOGD(TAG, "Buffer start address: %p (front buffer [%d])", dma_buffers_[front_idx_], front_idx_);

  // Start loop transmission with front buffer (ESP-IDF example calls transmit ONCE with loop_transmission=true)
  esp_err_t err = parlio_tx_unit_transmit(tx_unit_, dma_buffers_[front_idx_], total_bits, &transmit_config_);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to start loop transmission: %s", esp_err_to_name(err));
    ESP_LOGE(TAG, "  Buffer: %p, bits: %zu", dma_buffers_[front_idx_], total_bits);
    return false;
  }

  ESP_LOGI(TAG, "Loop transmission started successfully");

  return true;
}

void ParlioDma::set_basis_brightness(uint8_t brightness) {
  if (brightness != basis_brightness_) {
    basis_brightness_ = brightness;

    if (brightness == 0) {
      ESP_LOGI(TAG, "Brightness set to 0 (display off)");
    } else {
      ESP_LOGD(TAG, "Basis brightness set to %u", (unsigned) brightness);
    }

    set_brightness_oe();
  }
}

void ParlioDma::set_intensity(float intensity) {
  intensity = std::clamp(intensity, 0.0f, 1.0f);
  if (intensity != intensity_) {
    intensity_ = intensity;
    ESP_LOGD(TAG, "Intensity set to %.2f", intensity);
    set_brightness_oe();
  }
}

void ParlioDma::set_rotation(Hub75Rotation rotation) { rotation_ = rotation; }

HUB75_IRAM void ParlioDma::draw_pixels(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint8_t *buffer,
                                       Hub75PixelFormat format, Hub75ColorOrder color_order, bool big_endian) {
  // Always write to active buffer (CPU drawing buffer)
  BitPlaneBuffer *target_buffers = row_buffers_[active_idx_];

  if (!target_buffers || !buffer) [[unlikely]] {
    return;
  }

  // Calculate rotated dimensions (user-facing coordinates)
  const uint16_t rotated_width = RotationTransform::get_rotated_width(virtual_width_, virtual_height_, rotation_);
  const uint16_t rotated_height = RotationTransform::get_rotated_height(virtual_width_, virtual_height_, rotation_);

  // Bounds check against rotated (user-facing) display size
  if (x >= rotated_width || y >= rotated_height) [[unlikely]] {
    return;
  }

  // Clip to display bounds
  if (x + w > rotated_width) [[unlikely]] {
    w = rotated_width - x;
  }
  if (y + h > rotated_height) [[unlikely]] {
    h = rotated_height - y;
  }

  // Pre-compute pixel stride for pointer arithmetic (avoids multiply per pixel)
  const size_t pixel_stride = (format == Hub75PixelFormat::RGB888)   ? 3
                              : (format == Hub75PixelFormat::RGB565) ? 2
                                                                     : /* RGB888_32 */ 4;

  // Check if we can use identity fast path (no coordinate transforms needed)
  const bool identity_transform = (rotation_ == Hub75Rotation::ROTATE_0) && !needs_layout_remap_ && !needs_scan_remap_;

  // Stage pixels in 32-word (64-byte = 1 L2 cache line) chunks and update one bit plane at a time,
  // pausing briefly between cache lines so PARLIO AXI-GDMA never starves on PSRAM reads.
  constexpr uint16_t PIXEL_CHUNK_WORDS = 32;
  constexpr uint32_t PARLIO_PSRAM_PACE_US = 5;

  uint16_t chunk_px[PIXEL_CHUNK_WORDS];
  uint16_t chunk_row_base[PIXEL_CHUNK_WORDS];
  uint16_t chunk_r[PIXEL_CHUNK_WORDS];
  uint16_t chunk_g[PIXEL_CHUNK_WORDS];
  uint16_t chunk_b[PIXEL_CHUNK_WORDS];
  bool chunk_is_lower[PIXEL_CHUNK_WORDS];

  const uint8_t *pixel_ptr = buffer;
  for (uint16_t dy = 0; dy < h; dy++) {
    for (uint16_t dx_base = 0; dx_base < w; dx_base += PIXEL_CHUNK_WORDS) {
      const uint16_t chunk_len = std::min<uint16_t>(PIXEL_CHUNK_WORDS, w - dx_base);

      for (uint16_t i = 0; i < chunk_len; i++) {
        uint16_t px = x + dx_base + i;
        uint16_t py = y + dy;
        uint16_t row;
        bool is_lower;

        if (identity_transform) {
          if (py < num_rows_) {
            row = py;
            is_lower = false;
          } else {
            row = py - num_rows_;
            is_lower = true;
          }
        } else {
          auto transformed = transform_coordinate(px, py, rotation_, needs_layout_remap_, needs_scan_remap_, layout_,
                                                  scan_wiring_, panel_width_, panel_height_, layout_rows_, layout_cols_,
                                                  virtual_width_, virtual_height_, dma_width_, num_rows_);
          px = transformed.x;
          row = transformed.row;
          is_lower = transformed.is_lower;
        }

        uint8_t r8 = 0, g8 = 0, b8 = 0;
        extract_rgb888_from_format(pixel_ptr, 0, format, color_order, big_endian, r8, g8, b8);
        pixel_ptr += pixel_stride;

        chunk_px[i] = px;
        chunk_row_base[i] = row * bit_depth_;
        chunk_is_lower[i] = is_lower;
        chunk_r[i] = lut_[r8];
        chunk_g[i] = lut_[g8];
        chunk_b[i] = lut_[b8];
      }

      for (int bit = 0; bit < bit_depth_; bit++) {
        for (uint16_t i = 0; i < chunk_len; i++) {
          BitPlaneBuffer &bp = target_buffers[chunk_row_base[i] + bit];
          const uint16_t r_bit = (chunk_r[i] >> bit) & 1;
          const uint16_t g_bit = (chunk_g[i] >> bit) & 1;
          const uint16_t b_bit = (chunk_b[i] >> bit) & 1;

          uint16_t word = bp.data[chunk_px[i]];
          if (chunk_is_lower[i]) {
            word = (word & ~RGB_LOWER_MASK) | (r_bit << R2_BIT) | (g_bit << G2_BIT) | (b_bit << B2_BIT);
          } else {
            word = (word & ~RGB_UPPER_MASK) | (r_bit << R1_BIT) | (g_bit << G1_BIT) | (b_bit << B1_BIT);
          }
          bp.data[chunk_px[i]] = word;
        }
        if (!use_p4_sram_sg_) {
          esp_rom_delay_us(PARLIO_PSRAM_PACE_US);
        }
      }
    }
  }

  // Flush cache for DMA visibility (if not in double buffer mode)
  // In double buffer mode, flush happens on flip_buffer()
  if (!is_double_buffered_) {
    flush_cache_to_dma(active_idx_);
  }
}

void ParlioDma::clear() {
  // Always write to active buffer (CPU drawing buffer)
  BitPlaneBuffer *target_buffers = row_buffers_[active_idx_];

  if (!target_buffers) {
    return;
  }

  // Clear RGB bits in target buffer (keep control bits)
  // RGB bits are 0-5 in PARLIO layout
  for (int row = 0; row < num_rows_; row++) {
    for (int bit = 0; bit < bit_depth_; bit++) {
      int idx = (row * bit_depth_) + bit;
      BitPlaneBuffer &bp = target_buffers[idx];

      // Clear pixel section only (padding has no RGB data)
      for (size_t x = 0; x < bp.pixel_words; x++) {
        bp.data[x] &= RGB_CLEAR_MASK;
      }
    }
  }

  // Flush cache for DMA visibility (if not in double buffer mode)
  // In double buffer mode, flush happens on flip_buffer()
  if (!is_double_buffered_) {
    flush_cache_to_dma(active_idx_);
  }
}

HUB75_IRAM void ParlioDma::fill(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t r, uint8_t g, uint8_t b) {
  // Always write to active buffer (CPU drawing buffer)
  BitPlaneBuffer *target_buffers = row_buffers_[active_idx_];

  if (!target_buffers) [[unlikely]] {
    return;
  }

  // Calculate rotated dimensions (user-facing coordinates)
  const uint16_t rotated_width = RotationTransform::get_rotated_width(virtual_width_, virtual_height_, rotation_);
  const uint16_t rotated_height = RotationTransform::get_rotated_height(virtual_width_, virtual_height_, rotation_);

  // Bounds check against rotated (user-facing) display size
  if (x >= rotated_width || y >= rotated_height) [[unlikely]] {
    return;
  }

  // Clip to display bounds
  if (x + w > rotated_width) [[unlikely]] {
    w = rotated_width - x;
  }
  if (y + h > rotated_height) [[unlikely]] {
    h = rotated_height - y;
  }

  // Pre-compute LUT-corrected color values (ONCE for entire fill)
  const uint16_t r_corrected = lut_[r];
  const uint16_t g_corrected = lut_[g];
  const uint16_t b_corrected = lut_[b];

  // Pre-compute bit patterns for all bit planes (ONCE for entire fill)
  // PARLIO bit layout: R1=5, R2=4, G1=3, G2=2, B1=1, B2=0
  uint16_t upper_patterns[HUB75_BIT_DEPTH];
  uint16_t lower_patterns[HUB75_BIT_DEPTH];
  for (int bit = 0; bit < bit_depth_; bit++) {
    const uint16_t mask = (1 << bit);
    upper_patterns[bit] = ((r_corrected & mask) ? (1 << R1_BIT) : 0) | ((g_corrected & mask) ? (1 << G1_BIT) : 0) |
                          ((b_corrected & mask) ? (1 << B1_BIT) : 0);
    lower_patterns[bit] = ((r_corrected & mask) ? (1 << R2_BIT) : 0) | ((g_corrected & mask) ? (1 << G2_BIT) : 0) |
                          ((b_corrected & mask) ? (1 << B2_BIT) : 0);
  }

  // Check if we can use identity fast path (no coordinate transforms needed)
  const bool identity_transform = (rotation_ == Hub75Rotation::ROTATE_0) && !needs_layout_remap_ && !needs_scan_remap_;

  // Fill loop
  for (uint16_t dy = 0; dy < h; dy++) {
    for (uint16_t dx = 0; dx < w; dx++) {
      uint16_t px = x + dx;
      uint16_t py = y + dy;
      uint16_t row;
      bool is_lower;

      // Fast path: identity transform (no rotation, standard layout, standard scan)
      if (identity_transform) {
        if (py < num_rows_) {
          row = py;
          is_lower = false;
        } else {
          row = py - num_rows_;
          is_lower = true;
        }
      } else {
        // Full coordinate transformation pipeline
        auto transformed = transform_coordinate(px, py, rotation_, needs_layout_remap_, needs_scan_remap_, layout_,
                                                scan_wiring_, panel_width_, panel_height_, layout_rows_, layout_cols_,
                                                virtual_width_, virtual_height_, dma_width_, num_rows_);
        px = transformed.x;
        row = transformed.row;
        is_lower = transformed.is_lower;
      }

      // Update all bit planes using pre-computed patterns
      const int row_base_idx = row * bit_depth_;
      for (int bit = 0; bit < bit_depth_; bit++) {
        BitPlaneBuffer &bp = target_buffers[row_base_idx + bit];
        uint16_t word = bp.data[px];  // Read existing word (preserves control bits)

        if (is_lower) {
          word = (word & ~RGB_LOWER_MASK) | lower_patterns[bit];
        } else {
          word = (word & ~RGB_UPPER_MASK) | upper_patterns[bit];
        }

        bp.data[px] = word;
      }
    }
  }

  // Flush cache for DMA visibility (if not in double buffer mode)
  // In double buffer mode, flush happens on flip_buffer()
  if (!is_double_buffered_) {
    flush_cache_to_dma(active_idx_);
  }
}

// ISR context (GDMA). user_ctx = semaphore handle (internal RAM, cache-safe).
static bool IRAM_ATTR parlio_buffer_switched_cb(parlio_tx_unit_handle_t, const parlio_tx_buffer_switched_event_data_t *,
                                                void *user_ctx) {
  BaseType_t woken = pdFALSE;
  xSemaphoreGiveFromISR(static_cast<SemaphoreHandle_t>(user_ctx), &woken);
  return woken == pdTRUE;
}

void ParlioDma::setup_buffer_switch_sync() {
  // Duration of one full buffer round: 16-bit words clocked out at actual_clock_hz_
  frame_time_us_ = (uint32_t) (((uint64_t) (total_buffer_bytes_ / 2) * 1000000ULL) / actual_clock_hz_);

  if (!tx_unit_ || buffer_switched_sem_) {
    return;
  }
  buffer_switched_sem_ = xSemaphoreCreateBinary();
  if (!buffer_switched_sem_) {
    ESP_LOGW(TAG, "Buffer switch sync: semaphore alloc failed, using %u us delay", (unsigned) frame_time_us_);
    return;
  }

  parlio_tx_event_callbacks_t cbs = {};
  cbs.on_buffer_switched = parlio_buffer_switched_cb;
  esp_err_t err = parlio_tx_unit_register_event_callbacks(tx_unit_, &cbs, buffer_switched_sem_);
  if (err == ESP_OK) {
    switch_cb_registered_ = true;
    ESP_LOGI(TAG, "Buffer switch sync: on_buffer_switched (frame %u us)", (unsigned) frame_time_us_);
  } else {
    ESP_LOGW(TAG, "Buffer switch sync: on_buffer_switched not available (%s), using %u us delay", esp_err_to_name(err),
             (unsigned) frame_time_us_);
  }
}

void ParlioDma::flip_buffer() {
  // Single buffer mode: no-op (both indices point to buffer 0)
  if (!row_buffers_[1] || !dma_buffers_[1]) {
    return;
  }

  // Swap indices (front <-> active).
  // parlio_tx_unit_transmit() performs the C2M esp_cache_msync() before mounting the buffer,
  // so calling flush_cache_to_dma() here would flush the entire PSRAM buffer twice back-to-back.
  std::swap(front_idx_, active_idx_);

  if (switch_cb_registered_) {
    xSemaphoreTake(buffer_switched_sem_, 0);  // drop a stale signal
  }

  // Queue new front buffer (hardware switches after the current round finishes)
  size_t total_bits = total_buffer_bytes_ * 8;
  esp_err_t err = parlio_tx_unit_transmit(tx_unit_, dma_buffers_[front_idx_], total_bits, &transmit_config_);
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "flip_buffer: Failed to queue buffer: %s", esp_err_to_name(err));
    return;
  }

  // Wait until hardware really scans the new front buffer. Until then it still reads
  // the old one (now active_idx_) - drawing into it would tear / show black stripes.
  const uint32_t frame_ms = frame_time_us_ / 1000 + 1;
  if (switch_cb_registered_) {
    // worst case: one full round + margin
    if (xSemaphoreTake(buffer_switched_sem_, pdMS_TO_TICKS(2 * frame_ms + 10)) != pdTRUE) {
      ESP_LOGW(TAG, "flip_buffer: buffer switch not confirmed (timeout)");
    }
  } else if (frame_time_us_ > 0) {
    vTaskDelay(pdMS_TO_TICKS(frame_ms) + 1);  // fallback: wait one full round
  }
}

#if defined(CONFIG_IDF_TARGET_ESP32P4)
namespace {

constexpr size_t PARLIO_P4_PAD_CHUNK_WORDS = 256;
constexpr size_t PARLIO_P4_CACHE_ALIGN = 64;
constexpr size_t PARLIO_P4_DESC_ALIGN = 8;
constexpr size_t PARLIO_P4_DMA_BURST_BYTES = 64;
constexpr uint32_t PARLIO_P4_PLL_HZ = 160000000;

void IRAM_ATTR parlio_p4_tx_isr(void * /*arg*/) {
  const uint32_t status = parlio_ll_tx_get_interrupt_status(&PARL_IO);
  if (status & PARLIO_LL_EVENT_TX_FIFO_EMPTY) {
    parlio_ll_clear_interrupt_status(&PARL_IO, PARLIO_LL_EVENT_TX_FIFO_EMPTY);
    ESP_EARLY_LOGE(TAG, "FIFO empty interrupt triggered unexpectedly");
  }
  if (status & PARLIO_LL_EVENT_TX_EOF) {
    parlio_ll_clear_interrupt_status(&PARL_IO, PARLIO_LL_EVENT_TX_EOF);
  }
}

}  // namespace

size_t ParlioDma::count_p4_ring_descriptors() {
  size_t max_descs_per_row = 0;
  for (int bit = 0; bit < bit_depth_; bit++) {
    const size_t pad = calculate_bcm_padding(static_cast<uint8_t>(bit));
    // 1 pixel desc + worst-case split into 3 padding runs (lead off, active on, trail off)
    const size_t pad_descs = ((pad + PARLIO_P4_PAD_CHUNK_WORDS - 1) / PARLIO_P4_PAD_CHUNK_WORDS) + 3;
    max_descs_per_row += 1 + pad_descs;
  }
  return max_descs_per_row * num_rows_;
}

void ParlioDma::compute_bcm_oe_window(uint8_t bit, size_t padding_words, uint8_t brightness, size_t &leading_blank,
                                      size_t &active_on, size_t &trailing_blank) const {
  if (brightness == 0 || padding_words == 0) {
    leading_blank = padding_words;
    active_on = 0;
    trailing_blank = 0;
    return;
  }

  const int effective_brightness = remap_brightness(brightness);
  const int padding_available = static_cast<int>(padding_words) - static_cast<int>(config_.latch_blanking);
  if (padding_available < 2) {
    leading_blank = padding_words;
    active_on = 0;
    trailing_blank = 0;
    return;
  }

  // LSB bits (<= lsbMsbTransitionBit_) share the same padding_available as bit
  // (lsbMsbTransitionBit_ + 1), so shifting by ((lsbMsbTransitionBit_ + 1) - bit)
  // gives exact binary 1/2, 1/4, 1/8, ... weights below the first MSB plane.
  const int rightshift = (bit <= lsbMsbTransitionBit_) ? ((lsbMsbTransitionBit_ + 1) - bit) : 0;
  const int total_shift = 8 + rightshift;
  const int64_t scaled = static_cast<int64_t>(padding_available) * effective_brightness;
  const int64_t rounding = int64_t{1} << (total_shift - 1);
  int display_count = static_cast<int>((scaled + rounding) >> total_shift);

  const int min_bit_for_display = std::max(0, bit_depth_ - 1 - (effective_brightness >> 4));
  if (effective_brightness > 0 && display_count == 0 && bit >= min_bit_for_display) {
    display_count = 1;
  }
  display_count = std::min(display_count, padding_available - 1);

  const size_t start_display = (padding_words - static_cast<size_t>(display_count)) / 2;
  size_t end_display = start_display + static_cast<size_t>(display_count);
  const size_t max_end = (padding_words > config_.latch_blanking) ? (padding_words - config_.latch_blanking) : 0;
  if (end_display > max_end) {
    end_display = max_end;
  }

  if (end_display <= start_display) {
    leading_blank = padding_words;
    active_on = 0;
    trailing_blank = 0;
    return;
  }

  leading_blank = start_display;
  active_on = end_display - start_display;
  trailing_blank = padding_words - end_display;
}

bool ParlioDma::allocate_p4_sram_buffers() {
  const uint32_t sram_caps = MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL;
  const size_t row_pixel_words = static_cast<size_t>(bit_depth_) * dma_width_;
  const size_t row_pixel_bytes = row_pixel_words * sizeof(uint16_t);
  const size_t pad_bytes = PARLIO_P4_PAD_CHUNK_WORDS * sizeof(uint16_t);

  row_buffers_[0] = new BitPlaneBuffer[num_rows_ * bit_depth_];
  p4_row_pixel_blocks_ = new uint16_t *[num_rows_]();
  p4_pad_on_ = new uint16_t *[num_rows_]();
  p4_pad_off_ = new uint16_t *[num_rows_]();

  for (int row = 0; row < num_rows_; row++) {
    p4_row_pixel_blocks_[row] =
        static_cast<uint16_t *>(heap_caps_aligned_calloc(PARLIO_P4_CACHE_ALIGN, 1, row_pixel_bytes, sram_caps));
    p4_pad_on_[row] = static_cast<uint16_t *>(heap_caps_aligned_calloc(PARLIO_P4_CACHE_ALIGN, 1, pad_bytes, sram_caps));
    p4_pad_off_[row] = static_cast<uint16_t *>(heap_caps_aligned_calloc(PARLIO_P4_CACHE_ALIGN, 1, pad_bytes, sram_caps));
    if (!p4_row_pixel_blocks_[row] || !p4_pad_on_[row] || !p4_pad_off_[row]) {
      ESP_LOGE(TAG, "Internal SRAM alloc failed at row %d (free_internal=%zu B)", row,
               heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
      return false;
    }

    const uint16_t row_addr = static_cast<uint16_t>(row) & ADDR_MASK;
    const uint16_t pad_on_word = static_cast<uint16_t>(row_addr << ADDR_SHIFT);
    const uint16_t pad_off_word = static_cast<uint16_t>((row_addr << ADDR_SHIFT) | (1U << OE_BIT));

    for (size_t i = 0; i < PARLIO_P4_PAD_CHUNK_WORDS; i++) {
      p4_pad_on_[row][i] = pad_on_word;
      p4_pad_off_[row][i] = pad_off_word;
    }

    for (int bit = 0; bit < bit_depth_; bit++) {
      uint16_t *plane_cached = p4_row_pixel_blocks_[row] + static_cast<size_t>(bit) * dma_width_;
      for (size_t x = 0; x < dma_width_; x++) {
        uint16_t word = static_cast<uint16_t>((1U << CLK_GATE_BIT) | (row_addr << ADDR_SHIFT) | (1U << OE_BIT));
        if (x == static_cast<size_t>(dma_width_) - 1) {
          word |= static_cast<uint16_t>(1U << LAT_BIT);
        }
        plane_cached[x] = word;
      }

      BitPlaneBuffer &bp = row_buffers_[0][(row * bit_depth_) + bit];
      bp.data = reinterpret_cast<uint16_t *>(CACHE_LL_L2MEM_NON_CACHE_ADDR(plane_cached));
      bp.pixel_words = dma_width_;
      bp.padding_words = calculate_bcm_padding(static_cast<uint8_t>(bit));
      bp.total_words = bp.pixel_words + bp.padding_words;
    }

    // Write back and invalidate L2MEM cache lines once; CPU writes via non-cacheable mirror afterward.
    esp_cache_msync(p4_row_pixel_blocks_[row], row_pixel_bytes,
                    ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE);
    esp_cache_msync(p4_pad_on_[row], pad_bytes, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE);
    esp_cache_msync(p4_pad_off_[row], pad_bytes, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE);
  }

  front_idx_ = 0;
  active_idx_ = 0;
  is_double_buffered_ = false;

  const size_t pixel_kb = (row_pixel_bytes * num_rows_) / 1024;
  const size_t pad_kb = (pad_bytes * 2 * num_rows_) / 1024;
  ESP_LOGI(TAG, "P4 internal-SRAM buffers ready: %zu KB pixels + %zu KB shared padding (0 KB PSRAM)", pixel_kb, pad_kb);
  return true;
}

bool ParlioDma::configure_p4_parlio_ll() {
  PERIPH_RCC_ATOMIC() {
    parlio_ll_enable_bus_clock(0, true);
    parlio_ll_reset_register(0);
  }

  esp_err_t err = esp_clk_tree_enable_src(static_cast<soc_module_clk_t>(PARLIO_CLK_SRC_DEFAULT), true);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to enable PARLIO clock source: %s", esp_err_to_name(err));
    return false;
  }

  hal_utils_clk_div_t clk_div = {};
  clk_div.integer = PARLIO_P4_PLL_HZ / actual_clock_hz_;
  clk_div.numerator = 0;
  clk_div.denominator = 0;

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
  // Match parlio_tx_unit_config_t union: PARLIO_SAMPLE_EDGE_POS (1) == PARLIO_SHIFT_EDGE_NEG (1)
  parlio_ll_tx_set_shift_clock_edge(&PARL_IO,
                                    config_.clk_phase_inverted ? PARLIO_SHIFT_EDGE_POS : PARLIO_SHIFT_EDGE_NEG);
  parlio_ll_clear_interrupt_status(&PARL_IO, PARLIO_LL_EVENT_TX_MASK);

  const int isr_flags = ESP_INTR_FLAG_LOWMED | ESP_INTR_FLAG_IRAM;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
  const auto &parlio_group = soc_parlio_signals[0];
#else
  const auto &parlio_group = parlio_periph_signals.groups[0];
#endif
  err = esp_intr_alloc_intrstatus(parlio_group.tx_irq_id, isr_flags,
                                  reinterpret_cast<uint32_t>(parlio_ll_get_interrupt_status_reg(&PARL_IO)),
                                  PARLIO_LL_EVENT_TX_MASK, parlio_p4_tx_isr, nullptr, &p4_parlio_intr_);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to install PARLIO TX ISR: %s", esp_err_to_name(err));
    return false;
  }

  const int data_pins[16] = {
      config_.pins.b2,  config_.pins.b1,  config_.pins.g2,  config_.pins.g1, config_.pins.r2, config_.pins.r1,
      GPIO_NUM_NC,      GPIO_NUM_NC,      config_.pins.oe,  config_.pins.lat, config_.pins.a,  config_.pins.b,
      config_.pins.c,   config_.pins.d,   config_.pins.e,   GPIO_NUM_NC,
  };
  for (size_t i = 0; i < 16; i++) {
    if (data_pins[i] >= 0) {
      gpio_func_sel(static_cast<gpio_num_t>(data_pins[i]), PIN_FUNC_GPIO);
      esp_rom_gpio_connect_out_signal(data_pins[i], parlio_group.tx_units[0].data_sigs[i], false,
                                      false);
    }
  }
  gpio_func_sel(static_cast<gpio_num_t>(config_.pins.clk), PIN_FUNC_GPIO);
  esp_rom_gpio_connect_out_signal(config_.pins.clk, parlio_group.tx_units[0].clk_out_sig, false,
                                  false);

  gdma_channel_alloc_config_t dma_cfg = {};
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
  err = gdma_new_axi_channel(&dma_cfg, &p4_dma_chan_, nullptr);
#else
  dma_cfg.direction = GDMA_CHANNEL_DIRECTION_TX;
  err = gdma_new_axi_channel(&dma_cfg, &p4_dma_chan_);
#endif
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to allocate AXI-GDMA TX channel: %s", esp_err_to_name(err));
    return false;
  }
  gdma_connect(p4_dma_chan_, GDMA_MAKE_TRIGGER(GDMA_TRIG_PERIPH_PARLIO, 0));
  gdma_strategy_config_t strat = {};
  strat.owner_check = false;
  strat.auto_update_desc = false;
  strat.eof_till_data_popped = true;
  gdma_apply_strategy(p4_dma_chan_, &strat);

  gdma_transfer_config_t xfer = {};
  xfer.max_data_burst_size = PARLIO_P4_DMA_BURST_BYTES;
  xfer.access_ext_mem = false;
  err = gdma_config_transfer(p4_dma_chan_, &xfer);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to configure AXI-GDMA transfer: %s", esp_err_to_name(err));
    return false;
  }
  gdma_set_priority(p4_dma_chan_, GDMA_LL_CHANNEL_MAX_PRIORITY);

  p4_ring_capacity_ = count_p4_ring_descriptors();
  gdma_link_list_config_t link_cfg = {};
  link_cfg.num_items = p4_ring_capacity_;
  link_cfg.item_alignment = PARLIO_P4_DESC_ALIGN;
  err = gdma_new_link_list(&link_cfg, &p4_dma_link_);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to allocate GDMA link list (%zu items): %s", p4_ring_capacity_, esp_err_to_name(err));
    return false;
  }

  ESP_LOGI(TAG, "P4 PARLIO LL + AXI-GDMA ready: clk=%.2f MHz (div=%" PRIu32 "), ring_cap=%zu (%zu KB), burst=%zuB",
           actual_clock_hz_ / 1000000.0f, clk_div.integer, p4_ring_capacity_, (p4_ring_capacity_ * 16) / 1024,
           PARLIO_P4_DMA_BURST_BYTES);
  return true;
}

bool ParlioDma::mount_p4_scatter_gather_ring(uint8_t brightness) {
  size_t total_segs = 0;
  for (int row = 0; row < num_rows_; row++) {
    for (int bit = 0; bit < bit_depth_; bit++) {
      const size_t pad = row_buffers_[0][(row * bit_depth_) + bit].padding_words;
      size_t lead = 0, active = 0, trail = 0;
      compute_bcm_oe_window(static_cast<uint8_t>(bit), pad, brightness, lead, active, trail);
      total_segs += 1;
      total_segs += (lead + PARLIO_P4_PAD_CHUNK_WORDS - 1) / PARLIO_P4_PAD_CHUNK_WORDS;
      total_segs += (active + PARLIO_P4_PAD_CHUNK_WORDS - 1) / PARLIO_P4_PAD_CHUNK_WORDS;
      total_segs += (trail + PARLIO_P4_PAD_CHUNK_WORDS - 1) / PARLIO_P4_PAD_CHUNK_WORDS;
    }
  }
  if (total_segs > p4_ring_capacity_) {
    ESP_LOGE(TAG, "Scatter-gather ring overflow: need %zu > cap %zu", total_segs, p4_ring_capacity_);
    return false;
  }

  size_t idx = 0;
  auto mount_seg = [&](void *buf, size_t bytes) -> bool {
    const bool is_last = (idx + 1 == total_segs);
    gdma_buffer_mount_config_t cfg = {};
    cfg.buffer = buf;
    cfg.buffer_alignment = 1;
    cfg.length = bytes;
    cfg.flags.mark_eof = is_last;
    cfg.flags.mark_final = is_last ? GDMA_FINAL_LINK_TO_HEAD : GDMA_FINAL_LINK_TO_NULL;
    esp_err_t err = gdma_link_mount_buffers(p4_dma_link_, static_cast<int>(idx), &cfg, 1, nullptr);
    if (err != ESP_OK) {
      ESP_LOGE(TAG, "gdma_link_mount_buffers failed at seg %zu/%zu: %s", idx, total_segs, esp_err_to_name(err));
      return false;
    }
    idx++;
    return true;
  };

  auto mount_pad = [&](uint16_t *pad_buf, size_t words) -> bool {
    while (words > 0) {
      const size_t chunk = std::min(words, PARLIO_P4_PAD_CHUNK_WORDS);
      if (!mount_seg(pad_buf, chunk * sizeof(uint16_t))) {
        return false;
      }
      words -= chunk;
    }
    return true;
  };

  for (int row = 0; row < num_rows_; row++) {
    for (int bit = 0; bit < bit_depth_; bit++) {
      uint16_t *pixels = p4_row_pixel_blocks_[row] + static_cast<size_t>(bit) * dma_width_;
      if (!mount_seg(pixels, static_cast<size_t>(dma_width_) * sizeof(uint16_t))) {
        return false;
      }
      const size_t pad = row_buffers_[0][(row * bit_depth_) + bit].padding_words;
      size_t lead = 0, active = 0, trail = 0;
      compute_bcm_oe_window(static_cast<uint8_t>(bit), pad, brightness, lead, active, trail);
      if (!mount_pad(p4_pad_off_[row], lead) || !mount_pad(p4_pad_on_[row], active) ||
          !mount_pad(p4_pad_off_[row], trail)) {
        return false;
      }
    }
  }

  p4_ring_descriptors_ = idx;
  if (bit_depth_ == 8) {
    size_t oe_words[8] = {};
    for (int bit = 0; bit < 8; bit++) {
      const size_t pad = row_buffers_[0][bit].padding_words;
      size_t lead = 0, active = 0, trail = 0;
      compute_bcm_oe_window(static_cast<uint8_t>(bit), pad, brightness, lead, active, trail);
      oe_words[bit] = active;
    }
    ESP_LOGI(TAG, "Mounted %zu internal-SRAM SG descriptors (brightness=%u, OE words [0..7]=%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu)",
             p4_ring_descriptors_, brightness, oe_words[0], oe_words[1], oe_words[2], oe_words[3], oe_words[4],
             oe_words[5], oe_words[6], oe_words[7]);
  } else {
    ESP_LOGI(TAG, "Mounted %zu internal-SRAM scatter-gather descriptors (brightness=%u)", p4_ring_descriptors_,
             brightness);
  }
  return true;
}

bool ParlioDma::start_p4_sram_transfer() {
  parlio_ll_clear_interrupt_status(&PARL_IO, PARLIO_LL_EVENT_TX_MASK);
  parlio_ll_enable_interrupt(&PARL_IO, PARLIO_LL_EVENT_TX_MASK, true);

  PERIPH_RCC_ATOMIC() { parlio_ll_tx_reset_clock(&PARL_IO); }
  PERIPH_RCC_ATOMIC() { parlio_ll_tx_enable_clock(&PARL_IO, false); }
  parlio_ll_tx_reset_fifo(&PARL_IO);
  parlio_ll_tx_set_idle_data_value(&PARL_IO, 1U << OE_BIT);
  parlio_ll_tx_set_eof_condition(&PARL_IO, PARLIO_LL_TX_EOF_COND_DATA_LEN);
  parlio_ll_tx_set_trans_bit_len(&PARL_IO, 0x01);

  gdma_start(p4_dma_chan_, gdma_link_get_head_addr(p4_dma_link_));
  while (!parlio_ll_tx_is_ready(&PARL_IO)) {
  }
  parlio_ll_tx_start(&PARL_IO, true);
  PERIPH_RCC_ATOMIC() { parlio_ll_tx_enable_clock(&PARL_IO, true); }

  transfer_started_ = true;
  ESP_LOGI(TAG, "P4 internal-SRAM circular scatter-gather PARLIO transfer started (free_internal=%zu B)",
           heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  return true;
}

void ParlioDma::stop_p4_sram_transfer() {
  PERIPH_RCC_ATOMIC() {
    parlio_ll_tx_enable_clock(&PARL_IO, false);
    parlio_ll_tx_reset_clock(&PARL_IO);
  }
  if (p4_dma_chan_) {
    gdma_stop(p4_dma_chan_);
    gdma_reset(p4_dma_chan_);
  }
  parlio_ll_tx_reset_fifo(&PARL_IO);
  parlio_ll_tx_start(&PARL_IO, false);
  parlio_ll_enable_interrupt(&PARL_IO, PARLIO_LL_EVENT_TX_MASK, false);
  transfer_started_ = false;
}

bool ParlioDma::init_p4_sram_scatter_gather() {
  ESP_LOGI(TAG, "Initializing P4 zero-PSRAM internal-SRAM scatter-gather PARLIO path...");
  if (!allocate_p4_sram_buffers()) {
    return false;
  }
  if (!configure_p4_parlio_ll()) {
    return false;
  }
  const uint8_t brightness = static_cast<uint8_t>(static_cast<float>(basis_brightness_) * intensity_);
  if (!mount_p4_scatter_gather_ring(brightness)) {
    return false;
  }
  use_p4_sram_sg_ = true;
  return start_p4_sram_transfer();
}

void ParlioDma::shutdown_p4_sram_scatter_gather() {
  if (transfer_started_) {
    stop_p4_sram_transfer();
  }
  if (p4_parlio_intr_) {
    esp_intr_free(p4_parlio_intr_);
    p4_parlio_intr_ = nullptr;
  }
  if (p4_dma_chan_) {
    gdma_disconnect(p4_dma_chan_);
    gdma_del_channel(p4_dma_chan_);
    p4_dma_chan_ = nullptr;
  }
  if (p4_dma_link_) {
    gdma_del_link_list(p4_dma_link_);
    p4_dma_link_ = nullptr;
  }
  for (int row = 0; row < num_rows_; row++) {
    if (p4_row_pixel_blocks_ && p4_row_pixel_blocks_[row]) {
      heap_caps_free(p4_row_pixel_blocks_[row]);
    }
    if (p4_pad_on_ && p4_pad_on_[row]) {
      heap_caps_free(p4_pad_on_[row]);
    }
    if (p4_pad_off_ && p4_pad_off_[row]) {
      heap_caps_free(p4_pad_off_[row]);
    }
  }
  delete[] p4_row_pixel_blocks_;
  delete[] p4_pad_on_;
  delete[] p4_pad_off_;
  p4_row_pixel_blocks_ = nullptr;
  p4_pad_on_ = nullptr;
  p4_pad_off_ = nullptr;
  delete[] row_buffers_[0];
  row_buffers_[0] = nullptr;
  use_p4_sram_sg_ = false;
}
#endif  // CONFIG_IDF_TARGET_ESP32P4

}  // namespace hub75

#endif  // SOC_PARLIO_SUPPORTED
