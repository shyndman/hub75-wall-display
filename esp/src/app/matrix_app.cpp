// HUB75 matrix display callbacks, test-pattern renderer, and PARLIO/DMA diagnostic sampling.
#include "app/matrix_app.h"

#include <cinttypes>
#include <cmath>
#include <iterator>
#include <soc/axi_dma_struct.h>
#include <soc/parl_io_struct.h>

#include "esphome.h"
#include "office-matrix-diag.h"

namespace matrix_app {

namespace {

constexpr uint32_t PARLIO_SAMPLE_WINDOW_US = 50;
constexpr size_t PARLIO_DMA_CHANNEL = 0;

}  // namespace

void on_boot(esphome::hub75::HUB75Display &display) {
  if (display.is_ready()) {
    display.update();
  }
  office_matrix_diag::pulse_probe.setup();
  ESP_LOGI("matrix_app", "2x2 TOP_LEFT_DOWN (256x128) @ 32MHz ready");
}

void render(esphome::display::Display &it) {
  static constexpr esphome::Color BAR_COLORS[] = {
      esphome::Color(255, 0, 0),
      esphome::Color(0, 255, 0),
      esphome::Color(0, 0, 255),
      esphome::Color(255, 255, 255),
  };
  constexpr int BAR_COUNT = static_cast<int>(std::size(BAR_COLORS));
  const int w = it.get_width();
  const int h = it.get_height();
  const int bar_w = w / BAR_COUNT;
  for (int i = 0; i < BAR_COUNT; ++i) {
    const int x = i * bar_w;
    const int width = (i == BAR_COUNT - 1) ? (w - x) : bar_w;
    it.filled_rectangle(x, 0, width, h, BAR_COLORS[i]);
  }
}

void on_render_tick(esphome::hub75::HUB75Display &display) {
  const uint32_t t0 = esphome::millis();
  display.update();
  const uint32_t elapsed_ms = esphome::millis() - t0;

  ESP_LOGI("matrix_app", "frame update took %" PRIu32 "ms (rdy=%" PRIu32 ")",
           elapsed_ms, static_cast<uint32_t>(PARL_IO.st.tx_ready));
}

void on_brightness_change(esphome::hub75::HUB75Display &display, float percent) {
  constexpr float MAX_BRIGHTNESS = 255.0f;
  constexpr float PERCENT_SCALE = 100.0f;
  const uint8_t raw = static_cast<uint8_t>(std::lround((percent / PERCENT_SCALE) * MAX_BRIGHTNESS));

  ESP_LOGI("matrix_brightness", "setting brightness to %.0f%% (raw=%" PRIu8 "/255)", percent, raw);
  display.set_brightness(raw);
}

void sample_and_log_diagnostics() {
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

  ESP_LOGI("matrix_diag",
           "PARLIO: int=0x%08" PRIx32 " (rempty=%" PRIu32 " eof=%" PRIu32 ") rdy=%" PRIu32
           " bit=%" PRIu32 "->%" PRIu32 " cnt=%" PRIu32 "->%" PRIu32
           " | dma0 park=%" PRIu32 " st=%" PRIu32 "/%" PRIu32
           " dscr=0x%08" PRIx32 " fifo=0x%08" PRIx32 " int=0x%08" PRIx32,
           int_raw, fifo_empty_raw, tx_eof_raw, tx_ready,
           rd_bit_cnt_0, rd_bit_cnt_1, tx_cnt_0, tx_cnt_1,
           dma_park, dma_state, dma_dscr_state, dma_dscr, dma_fifo, dma_int_raw);

  const office_matrix_diag::ParlioStatus status{
      .tx_ready = tx_ready != 0,
      .dma_parked = dma_park != 0,
      .advancing = (rd_bit_cnt_0 != rd_bit_cnt_1) || (tx_cnt_0 != tx_cnt_1),
      .dma_dscr = dma_dscr,
      .dma_fifo = dma_fifo,
  };
  office_matrix_diag::pulse_probe.sample(status);
}

}  // namespace matrix_app
