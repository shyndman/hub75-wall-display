// =============================================================================
// parlio_diag.h — Non-invasive PARLIO/AXI-GDMA health and PCNT pulse diagnostics
// =============================================================================
//
// Why this file exists:
//   Because the new streaming driver runs AXI-GDMA in a continuous circular ring
//   at 32 MHz, silent stalls, FIFO underruns, or missed Core 1 Scanout Slots would
//   otherwise look like a frozen or blank wall with no obvious clue why.
//
//   ParlioDiag passively samples the PARLIO TX and AXI-GDMA hardware registers and
//   counts real rising edges on CLK, LAT, and OE via the ESP32-P4 Pulse Counter
//   (PCNT) peripheral — without altering GPIO output routing — so we can verify
//   32 MHz output health and catch the exact first-fault snapshot in device logs.
//
// Example (as wired in esp/src/main.cpp):
//   g_parlio_diag.setup(display_app::MATRIX_PINS);
//   // Periodically (e.g. every 10 s):
//   g_parlio_diag.sample_and_log(g_display_app.underrun_count());
// =============================================================================
#pragma once

#include <array>
#include <cstdint>

#include <driver/pulse_cnt.h>

#include "hub75_p4/geometry.h"

namespace parlio_diag {

/// Point-in-time health snapshot of the PARLIO TX peripheral and AXI-GDMA channel 0.
struct ParlioStatus {
  bool tx_ready;       ///< PARL_IO.st.tx_ready (true while PARLIO TX is active).
  bool dma_parked;     ///< AXI_DMA outlink_park_chn (true means DMA stopped/parked).
  bool advancing;      ///< True if PARLIO bit/tx counters moved across the 50 us sample window.
  uint32_t dma_dscr;   ///< Current AXI-GDMA TX descriptor address (`out_dscr`).
  uint32_t dma_fifo;   ///< Raw AXI-GDMA TX FIFO status register (`outfifo_status`).
};

/// Rising-edge counts and pin levels observed on CLK, LAT, and OE over one PCNT window.
struct PulseSnapshot {
  uint32_t window_us;  ///< Actual elapsed measurement window in microseconds (~500 us).
  int clock_edges;     ///< Rising edges counted on HUB75 CLK during `window_us`.
  int latch_edges;     ///< Rising edges counted on HUB75 LAT during `window_us`.
  int oe_edges;        ///< Rising edges counted on HUB75 OE during `window_us`.
  int clock_level;     ///< Instantaneous GPIO level of CLK after the window.
  int latch_level;     ///< Instantaneous GPIO level of LAT after the window.
  int oe_level;        ///< Instantaneous GPIO level of OE after the window.
};

/// Passively monitors PARLIO/AXI-GDMA registers and HUB75 CLK/LAT/OE pulse activity,
/// latching the first fault state until healthy output resumes.
class ParlioDiag {
 public:
  /// Attaches three ESP32-P4 PCNT units to the CLK, LAT, and OE pins for passive
  /// rising-edge counting without disturbing PARLIO TX output routing.
  void setup(const hub75_p4::Pins &pins);

  /// Samples PARLIO/AXI-GDMA registers and a 500 us PCNT pulse window, logs the
  /// readings alongside `underrun_count`, and tracks fault entry/persistence/recovery.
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
