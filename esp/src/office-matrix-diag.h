#pragma once

#include <array>
#include <cinttypes>
#include "driver/gpio.h"
#include "driver/pulse_cnt.h"
#include "esp_check.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace office_matrix_diag {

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

// Observe CLK/LAT/OE pads without replacing their PARLIO output routing.
// PCNT enables input sensing; disable its automatic pull-up immediately.
class PulseProbe {
 public:
  void setup() {
    constexpr int COUNTER_LIMIT = 32767;

    for (size_t i = 0; i < PINS.size(); ++i) {
      pcnt_unit_config_t unit_config{};
      unit_config.low_limit = -COUNTER_LIMIT;
      unit_config.high_limit = COUNTER_LIMIT;
      ESP_ERROR_CHECK(pcnt_new_unit(&unit_config, &units_[i]));

      pcnt_chan_config_t channel_config{};
      channel_config.edge_gpio_num = PINS[i];
      channel_config.level_gpio_num = -1;
      ESP_ERROR_CHECK(pcnt_new_channel(units_[i], &channel_config, &channels_[i]));

      ESP_ERROR_CHECK(gpio_pullup_dis(static_cast<gpio_num_t>(PINS[i])));
      ESP_ERROR_CHECK(pcnt_channel_set_edge_action(channels_[i], PCNT_CHANNEL_EDGE_ACTION_INCREASE,
                                                   PCNT_CHANNEL_EDGE_ACTION_HOLD));
      ESP_ERROR_CHECK(pcnt_channel_set_level_action(channels_[i], PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                                    PCNT_CHANNEL_LEVEL_ACTION_KEEP));
      ESP_ERROR_CHECK(pcnt_unit_enable(units_[i]));
    }

    ESP_LOGI("matrix_pulses", "Observing CLK=%d LAT=%d OE=%d using PCNT; output routing unchanged",
             PINS[0], PINS[1], PINS[2]);
  }

  void sample(const ParlioStatus &status) {
    const PulseSnapshot pulses = measure_();
    log_pulses_(pulses);

    const bool faulted = !status.tx_ready || status.dma_parked || !status.advancing ||
                         pulses.latch_edges == 0 || pulses.oe_edges == 0;
    if (!faulted) {
      if (fault_recorded_) {
        ESP_LOGI("matrix_pulses", "Output recovered at uptime_ms=%" PRIu32 " (fault started at uptime_ms=%" PRIu32 ")",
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

      ESP_LOGW("matrix_pulses",
               "Output fault entered at uptime_ms=%" PRIu32 ": rdy=%d park=%d adv=%d "
               "dscr=0x%08" PRIx32 " fifo=0x%08" PRIx32 " edges CLK=%d LAT=%d OE=%d levels=%d/%d/%d",
               fault_uptime_ms_, fault_status_.tx_ready, fault_status_.dma_parked, fault_status_.advancing,
               fault_status_.dma_dscr, fault_status_.dma_fifo,
               fault_pulses_.clock_edges, fault_pulses_.latch_edges, fault_pulses_.oe_edges,
               fault_pulses_.clock_level, fault_pulses_.latch_level, fault_pulses_.oe_level);
      return;
    }

    ESP_LOGW("matrix_pulses",
             "Output fault ongoing (since uptime_ms=%" PRIu32 "): cur rdy=%d park=%d adv=%d "
             "cur_dscr=0x%08" PRIx32 " cur_fifo=0x%08" PRIx32 " | first_dscr=0x%08" PRIx32
             " first_fifo=0x%08" PRIx32 " first_edges CLK=%d LAT=%d OE=%d first_levels=%d/%d/%d",
             fault_uptime_ms_, status.tx_ready, status.dma_parked, status.advancing,
             status.dma_dscr, status.dma_fifo, fault_status_.dma_dscr, fault_status_.dma_fifo,
             fault_pulses_.clock_edges, fault_pulses_.latch_edges, fault_pulses_.oe_edges,
             fault_pulses_.clock_level, fault_pulses_.latch_level, fault_pulses_.oe_level);
  }

 private:
  static constexpr std::array<int, 3> PINS{47, 46, 48};

  PulseSnapshot measure_() {
    // A continuous 32MHz clock produces 16000 edges in 500us, below PCNT's 32767 limit.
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

    std::array<int, PINS.size()> counts{};
    for (size_t i = 0; i < units_.size(); ++i) {
      ESP_ERROR_CHECK(pcnt_unit_get_count(units_[i], &counts[i]));
    }

    return {elapsed, counts[0], counts[1], counts[2], gpio_get_level(GPIO_NUM_47),
            gpio_get_level(GPIO_NUM_46), gpio_get_level(GPIO_NUM_48)};
  }

  static void log_pulses_(const PulseSnapshot &pulses) {
    ESP_LOGI("matrix_pulses", "window=%" PRIu32 "us rising_edges CLK=%d LAT=%d OE=%d levels=%d/%d/%d",
             pulses.window_us, pulses.clock_edges, pulses.latch_edges, pulses.oe_edges,
             pulses.clock_level, pulses.latch_level, pulses.oe_level);
  }

  std::array<pcnt_unit_handle_t, PINS.size()> units_{};
  std::array<pcnt_channel_handle_t, PINS.size()> channels_{};
  bool fault_recorded_{false};
  uint32_t fault_uptime_ms_{0};
  ParlioStatus fault_status_{};
  PulseSnapshot fault_pulses_{};
};

inline PulseProbe pulse_probe;

}  // namespace office_matrix_diag
