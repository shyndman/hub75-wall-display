// =============================================================================
// parlio_diag.cpp — Passive PARLIO/AXI-GDMA register and PCNT pulse diagnostics
// =============================================================================
//
// How this file serves the wall display goal:
//   Gives us continuous ground-truth observability into the 32 MHz PARLIO TX
//   output and circular AXI-GDMA ring during bringup and long-running soak
//   tests. If output ever stalls or Core 1 suffers a Scanout Slot Underrun,
//   `ParlioDiag` logs the exact hardware register state and real pin edge
//   counts and preserves the first-fault snapshot until output recovers.
//
// Tricky hardware details:
//   - Non-invasive PCNT attachment: `pcnt_new_channel()` connects the GPIO
//     input path to the Pulse Counter matrix without touching the output signal
//     routed from PARLIO TX, so probing has zero effect on the HUB75 bus.
//   - 500 us sample window: ESP32-P4 PCNT uses a signed 16-bit counter (max
//     32,767). Even if CLK ran ungated at 32 MHz, 500 us produces at most
//     16,000 rising edges — safely below overflow while still capturing
//     multiple LAT and OE transitions (~1.5 Row-Pairs per window).
// =============================================================================
#include "app/parlio_diag.h"

#include <cinttypes>

#include <driver/gpio.h>
#include <esp_check.h>
#include <soc/axi_dma_struct.h>
#include <soc/parl_io_struct.h>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace parlio_diag {

namespace {

constexpr const char *DIAG_TAG = "matrix_diag";
constexpr const char *PULSE_TAG = "matrix_pulses";
constexpr uint32_t PARLIO_SAMPLE_WINDOW_US = 50;
constexpr size_t PARLIO_DMA_CHANNEL = 0;

}  // namespace

void ParlioDiag::setup(const hub75_p4::Pins &pins) {
  constexpr int COUNTER_LIMIT = 32767;
  probe_pins_ = {pins.clk, pins.lat, pins.oe};

  for (size_t i = 0; i < probe_pins_.size(); ++i) {
    pcnt_unit_config_t unit_config{};
    unit_config.low_limit = -COUNTER_LIMIT;
    unit_config.high_limit = COUNTER_LIMIT;
    ESP_ERROR_CHECK(pcnt_new_unit(&unit_config, &units_[i]));

    pcnt_chan_config_t channel_config{};
    channel_config.edge_gpio_num = probe_pins_[i];
    channel_config.level_gpio_num = -1;
    pcnt_channel_handle_t channel = nullptr;
    ESP_ERROR_CHECK(pcnt_new_channel(units_[i], &channel_config, &channel));

    ESP_ERROR_CHECK(gpio_pullup_dis(static_cast<gpio_num_t>(probe_pins_[i])));
    ESP_ERROR_CHECK(pcnt_channel_set_edge_action(channel, PCNT_CHANNEL_EDGE_ACTION_INCREASE,
                                                 PCNT_CHANNEL_EDGE_ACTION_HOLD));
    ESP_ERROR_CHECK(pcnt_channel_set_level_action(channel, PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                                  PCNT_CHANNEL_LEVEL_ACTION_KEEP));
    ESP_ERROR_CHECK(pcnt_unit_enable(units_[i]));
  }

  ESP_LOGI(PULSE_TAG, "Observing CLK=%d LAT=%d OE=%d using PCNT; output routing unchanged", probe_pins_[0],
           probe_pins_[1], probe_pins_[2]);
}

void ParlioDiag::sample_and_log(uint32_t underrun_count) {
  const ParlioStatus status = read_and_log_parlio(underrun_count);
  const PulseSnapshot pulses = measure_pulses();
  ESP_LOGI(PULSE_TAG, "window=%" PRIu32 "us rising_edges CLK=%d LAT=%d OE=%d levels=%d/%d/%d", pulses.window_us,
           pulses.clock_edges, pulses.latch_edges, pulses.oe_edges, pulses.clock_level, pulses.latch_level,
           pulses.oe_level);
  update_fault_state(status, pulses);
}

ParlioStatus ParlioDiag::read_and_log_parlio(uint32_t underrun_count) const {
  const uint32_t int_raw = PARL_IO.int_raw.val;
  const uint32_t fifo_empty_raw = PARL_IO.int_raw.tx_fifo_rempty_int_raw;
  const uint32_t tx_eof_raw = PARL_IO.int_raw.tx_eof_int_raw;
  const uint32_t tx_ready = PARL_IO.st.tx_ready;

  const uint32_t rd_bit_cnt_0 = PARL_IO.tx_st0.tx_fifo_rd_bit_cnt;
  const uint32_t tx_cnt_0 = PARL_IO.tx_st0.tx_cnt;
  esphome::delayMicroseconds(PARLIO_SAMPLE_WINDOW_US);
  const uint32_t rd_bit_cnt_1 = PARL_IO.tx_st0.tx_fifo_rd_bit_cnt;
  const uint32_t tx_cnt_1 = PARL_IO.tx_st0.tx_cnt;

  const auto &dma_out = AXI_DMA.out[PARLIO_DMA_CHANNEL];
  const uint32_t dma_park = dma_out.conf.out_link1.outlink_park_chn;
  const uint32_t dma_state = dma_out.conf.out_state.out_state_chn;
  const uint32_t dma_dscr_state = dma_out.conf.out_state.out_dscr_state_chn;
  const uint32_t dma_dscr = dma_out.conf.out_dscr.val;
  const uint32_t dma_int_raw = dma_out.intr.raw.val;
  const uint32_t dma_fifo = dma_out.conf.outfifo_status.val;

  ESP_LOGI(DIAG_TAG,
           "PARLIO: int=0x%08" PRIx32 " (rempty=%" PRIu32 " eof=%" PRIu32 ") rdy=%" PRIu32
           " bit=%" PRIu32 "->%" PRIu32 " cnt=%" PRIu32 "->%" PRIu32
           " | dma0 park=%" PRIu32 " st=%" PRIu32 "/%" PRIu32
           " dscr=0x%08" PRIx32 " fifo=0x%08" PRIx32 " int=0x%08" PRIx32 " underruns=%" PRIu32,
           int_raw, fifo_empty_raw, tx_eof_raw, tx_ready, rd_bit_cnt_0, rd_bit_cnt_1, tx_cnt_0, tx_cnt_1, dma_park,
           dma_state, dma_dscr_state, dma_dscr, dma_fifo, dma_int_raw, underrun_count);

  return {
      .tx_ready = tx_ready != 0,
      .dma_parked = dma_park != 0,
      .advancing = (rd_bit_cnt_0 != rd_bit_cnt_1) || (tx_cnt_0 != tx_cnt_1),
      .dma_dscr = dma_dscr,
      .dma_fifo = dma_fifo,
  };
}

PulseSnapshot ParlioDiag::measure_pulses() const {
  // Continuous 32 MHz clock produces 16,000 edges in 500 us, below PCNT's 32,767 limit.
  constexpr uint32_t SAMPLE_US = 500;

  for (auto unit : units_) {
    ESP_ERROR_CHECK(pcnt_unit_clear_count(unit));
    ESP_ERROR_CHECK(pcnt_unit_start(unit));
  }

  const uint32_t start = esphome::micros();
  esphome::delayMicroseconds(SAMPLE_US);

  for (auto unit : units_) {
    ESP_ERROR_CHECK(pcnt_unit_stop(unit));
  }
  const uint32_t elapsed = esphome::micros() - start;

  std::array<int, 3> counts{};
  for (size_t i = 0; i < units_.size(); ++i) {
    ESP_ERROR_CHECK(pcnt_unit_get_count(units_[i], &counts[i]));
  }

  return {elapsed,
          counts[0],
          counts[1],
          counts[2],
          gpio_get_level(static_cast<gpio_num_t>(probe_pins_[0])),
          gpio_get_level(static_cast<gpio_num_t>(probe_pins_[1])),
          gpio_get_level(static_cast<gpio_num_t>(probe_pins_[2]))};
}

// Tracks fault entry, ongoing persistence, and recovery while preserving the first fault snapshot.
void ParlioDiag::update_fault_state(const ParlioStatus &status, const PulseSnapshot &pulses) {
  const bool faulted = !status.tx_ready || status.dma_parked || !status.advancing || pulses.latch_edges == 0 ||
                       pulses.oe_edges == 0;
  if (!faulted) {
    if (fault_recorded_) {
      ESP_LOGI(PULSE_TAG, "Output recovered at uptime_ms=%" PRIu32 " (fault started at uptime_ms=%" PRIu32 ")",
               esphome::millis(), fault_uptime_ms_);
      fault_recorded_ = false;
    }
    return;
  }

  if (!fault_recorded_) {
    fault_recorded_ = true;
    fault_uptime_ms_ = esphome::millis();
    fault_status_ = status;
    fault_pulses_ = pulses;

    ESP_LOGW(PULSE_TAG,
             "Output fault entered at uptime_ms=%" PRIu32 ": rdy=%d park=%d adv=%d "
             "dscr=0x%08" PRIx32 " fifo=0x%08" PRIx32 " edges CLK=%d LAT=%d OE=%d levels=%d/%d/%d",
             fault_uptime_ms_, fault_status_.tx_ready, fault_status_.dma_parked, fault_status_.advancing,
             fault_status_.dma_dscr, fault_status_.dma_fifo, fault_pulses_.clock_edges, fault_pulses_.latch_edges,
             fault_pulses_.oe_edges, fault_pulses_.clock_level, fault_pulses_.latch_level, fault_pulses_.oe_level);
    return;
  }

  ESP_LOGW(PULSE_TAG,
           "Output fault ongoing (since uptime_ms=%" PRIu32 "): cur rdy=%d park=%d adv=%d "
           "cur_dscr=0x%08" PRIx32 " cur_fifo=0x%08" PRIx32 " | first_dscr=0x%08" PRIx32
           " first_fifo=0x%08" PRIx32 " first_edges CLK=%d LAT=%d OE=%d first_levels=%d/%d/%d",
           fault_uptime_ms_, status.tx_ready, status.dma_parked, status.advancing, status.dma_dscr, status.dma_fifo,
           fault_status_.dma_dscr, fault_status_.dma_fifo, fault_pulses_.clock_edges, fault_pulses_.latch_edges,
           fault_pulses_.oe_edges, fault_pulses_.clock_level, fault_pulses_.latch_level, fault_pulses_.oe_level);
}

}  // namespace parlio_diag
