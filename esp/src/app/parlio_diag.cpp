// PARLIO/AXI-GDMA register dump and PCNT CLK/LAT/OE pulse probe (no output routing changes).
#include "app/parlio_diag.h"

#include <array>
#include <cinttypes>

#include <driver/gpio.h>
#include <driver/pulse_cnt.h>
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

// CLK=47, LAT=46, OE=48
constexpr std::array<int, 3> PROBE_PINS{47, 46, 48};

struct ParlioStatus {
  bool tx_ready;
  bool dma_parked;
  bool advancing;
  uint32_t dma_dscr;
  uint32_t dma_fifo;
};

struct PulseSnapshot {
  uint32_t window_us;
  int clock_edges;
  int latch_edges;
  int oe_edges;
  int clock_level;
  int latch_level;
  int oe_level;
};

std::array<pcnt_unit_handle_t, PROBE_PINS.size()> units{};
bool fault_recorded = false;
uint32_t fault_uptime_ms = 0;
ParlioStatus fault_status{};
PulseSnapshot fault_pulses{};

PulseSnapshot measure_pulses() {
  // Continuous 32 MHz clock produces 16,000 edges in 500 us, below PCNT's 32,767 limit.
  constexpr uint32_t SAMPLE_US = 500;

  for (auto unit : units) {
    ESP_ERROR_CHECK(pcnt_unit_clear_count(unit));
    ESP_ERROR_CHECK(pcnt_unit_start(unit));
  }

  const uint32_t start = esphome::micros();
  esphome::delayMicroseconds(SAMPLE_US);

  for (auto unit : units) {
    ESP_ERROR_CHECK(pcnt_unit_stop(unit));
  }
  const uint32_t elapsed = esphome::micros() - start;

  std::array<int, PROBE_PINS.size()> counts{};
  for (size_t i = 0; i < units.size(); ++i) {
    ESP_ERROR_CHECK(pcnt_unit_get_count(units[i], &counts[i]));
  }

  return {elapsed,
          counts[0],
          counts[1],
          counts[2],
          gpio_get_level(static_cast<gpio_num_t>(PROBE_PINS[0])),
          gpio_get_level(static_cast<gpio_num_t>(PROBE_PINS[1])),
          gpio_get_level(static_cast<gpio_num_t>(PROBE_PINS[2]))};
}

}  // namespace

void setup() {
  constexpr int COUNTER_LIMIT = 32767;

  for (size_t i = 0; i < PROBE_PINS.size(); ++i) {
    pcnt_unit_config_t unit_config{};
    unit_config.low_limit = -COUNTER_LIMIT;
    unit_config.high_limit = COUNTER_LIMIT;
    ESP_ERROR_CHECK(pcnt_new_unit(&unit_config, &units[i]));

    pcnt_chan_config_t channel_config{};
    channel_config.edge_gpio_num = PROBE_PINS[i];
    channel_config.level_gpio_num = -1;
    pcnt_channel_handle_t channel = nullptr;
    ESP_ERROR_CHECK(pcnt_new_channel(units[i], &channel_config, &channel));

    ESP_ERROR_CHECK(gpio_pullup_dis(static_cast<gpio_num_t>(PROBE_PINS[i])));
    ESP_ERROR_CHECK(pcnt_channel_set_edge_action(channel, PCNT_CHANNEL_EDGE_ACTION_INCREASE,
                                                 PCNT_CHANNEL_EDGE_ACTION_HOLD));
    ESP_ERROR_CHECK(pcnt_channel_set_level_action(channel, PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                                  PCNT_CHANNEL_LEVEL_ACTION_KEEP));
    ESP_ERROR_CHECK(pcnt_unit_enable(units[i]));
  }

  ESP_LOGI(PULSE_TAG, "Observing CLK=%d LAT=%d OE=%d using PCNT; output routing unchanged", PROBE_PINS[0],
           PROBE_PINS[1], PROBE_PINS[2]);
}

void sample_and_log(uint32_t underrun_count) {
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

  const ParlioStatus status{
      .tx_ready = tx_ready != 0,
      .dma_parked = dma_park != 0,
      .advancing = (rd_bit_cnt_0 != rd_bit_cnt_1) || (tx_cnt_0 != tx_cnt_1),
      .dma_dscr = dma_dscr,
      .dma_fifo = dma_fifo,
  };

  const PulseSnapshot pulses = measure_pulses();
  ESP_LOGI(PULSE_TAG, "window=%" PRIu32 "us rising_edges CLK=%d LAT=%d OE=%d levels=%d/%d/%d", pulses.window_us,
           pulses.clock_edges, pulses.latch_edges, pulses.oe_edges, pulses.clock_level, pulses.latch_level,
           pulses.oe_level);

  const bool faulted = !status.tx_ready || status.dma_parked || !status.advancing || pulses.latch_edges == 0 ||
                       pulses.oe_edges == 0;
  if (!faulted) {
    if (fault_recorded) {
      ESP_LOGI(PULSE_TAG, "Output recovered at uptime_ms=%" PRIu32 " (fault started at uptime_ms=%" PRIu32 ")",
               esphome::millis(), fault_uptime_ms);
      fault_recorded = false;
    }
    return;
  }

  if (!fault_recorded) {
    fault_recorded = true;
    fault_uptime_ms = esphome::millis();
    fault_status = status;
    fault_pulses = pulses;

    ESP_LOGW(PULSE_TAG,
             "Output fault entered at uptime_ms=%" PRIu32 ": rdy=%d park=%d adv=%d "
             "dscr=0x%08" PRIx32 " fifo=0x%08" PRIx32 " edges CLK=%d LAT=%d OE=%d levels=%d/%d/%d",
             fault_uptime_ms, fault_status.tx_ready, fault_status.dma_parked, fault_status.advancing,
             fault_status.dma_dscr, fault_status.dma_fifo, fault_pulses.clock_edges, fault_pulses.latch_edges,
             fault_pulses.oe_edges, fault_pulses.clock_level, fault_pulses.latch_level, fault_pulses.oe_level);
    return;
  }

  ESP_LOGW(PULSE_TAG,
           "Output fault ongoing (since uptime_ms=%" PRIu32 "): cur rdy=%d park=%d adv=%d "
           "cur_dscr=0x%08" PRIx32 " cur_fifo=0x%08" PRIx32 " | first_dscr=0x%08" PRIx32
           " first_fifo=0x%08" PRIx32 " first_edges CLK=%d LAT=%d OE=%d first_levels=%d/%d/%d",
           fault_uptime_ms, status.tx_ready, status.dma_parked, status.advancing, status.dma_dscr, status.dma_fifo,
           fault_status.dma_dscr, fault_status.dma_fifo, fault_pulses.clock_edges, fault_pulses.latch_edges,
           fault_pulses.oe_edges, fault_pulses.clock_level, fault_pulses.latch_level, fault_pulses.oe_level);
}

}  // namespace parlio_diag
