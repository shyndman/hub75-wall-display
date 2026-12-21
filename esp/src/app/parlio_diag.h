// Application-scoped PARLIO/AXI-GDMA register sampling and PCNT CLK/LAT/OE pulse diagnostics.
#pragma once

#include <array>
#include <cstdint>

#include <driver/pulse_cnt.h>

#include "hub75_p4/geometry.h"

namespace parlio_diag {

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

class ParlioDiag {
 public:
  void setup(const hub75_p4::Pins &pins);
  void sample_and_log(uint32_t underrun_count);

 private:
  ParlioStatus read_and_log_parlio(uint32_t underrun_count) const;
  PulseSnapshot measure_pulses() const;
  void update_fault_state(const ParlioStatus &status, const PulseSnapshot &pulses);

  std::array<int, 3> probe_pins_{};
  std::array<pcnt_unit_handle_t, 3> units_{};
  bool fault_recorded_{false};
  uint32_t fault_uptime_ms_{0};
  ParlioStatus fault_status_{};
  PulseSnapshot fault_pulses_{};
};

}  // namespace parlio_diag
