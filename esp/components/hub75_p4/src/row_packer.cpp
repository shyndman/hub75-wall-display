// =============================================================================
// row_packer.cpp — Pure-CPU Row-Pair packing, CIE-1931 LUT, and BCM OE timing
// =============================================================================
//
// How this file serves the wall display goal:
//   To stream 512x64 @ 32 MHz (~97.7 Hz) out of a 16 KB internal-SRAM ping-pong
//   ring without dropping frames or burning Core 0 CPU, Core 1 must pack one
//   Row-Pair (512 upper + 512 lower pixels x 8 Bit Planes) well inside the
//   ~320 us Row-Pair transmission budget.
//
//   Doing the 180° panel-chain reversal and CIE-1931 gamma lookup on the fly
//   while streaming sequentially out of PSRAM eliminates both the old driver's
//   per-pixel coordinate transform overhead (~57 ms/frame) and any intermediate
//   transformed buffer.
//
// Tricky parts explained inline:
//   - Binary Code Modulation (BCM) OE Windows: Bit Planes 0..4 share one base
//     padding window (511 words) with halving active_on durations, while Bit
//     Planes 5..7 double their padding windows (511, 1022, 2044 words) so all 8
//     bits preserve exact 2^n luminance weights.
//   - 180° right-to-left geometry: Panels are physically wired right-to-left
//     (ESP32 on the rightmost panel), which rotates the whole 512x64 canvas by
//     180°. Physical column `col` reads logical `x = 511 - col`, upper half
//     (R1/G1/B1) reads logical `y = 63 - row_pair`, and lower half (R2/G2/B2)
//     reads logical `y = 31 - row_pair`.
//   - Quadratic Lagrange brightness remap: Linearly scaling OE duty cycle
//     collapses low-brightness MSB ratios (4:2:1) into integer quantization
//     steps; the 3-point curve through (1, min), (128, 128), (255, 255) keeps
//     dim levels smooth and color-accurate.
// =============================================================================
#include "row_packer.h"

#include <algorithm>
#include <array>

namespace hub75_p4 {

namespace {

constexpr double cie1931_luminance(double lightness);
constexpr std::array<uint8_t, 256> build_cie1931_lut();
int remap_brightness(uint8_t brightness);

constexpr double cie1931_luminance(double lightness) {
  if (lightness <= 8.0) {
    return lightness / 902.3;
  }
  const double t = (lightness + 16.0) / 116.0;
  return t * t * t;
}

constexpr std::array<uint8_t, 256> build_cie1931_lut() {
  std::array<uint8_t, 256> lut{};
  for (int i = 0; i < 256; ++i) {
    const double lightness = (static_cast<double>(i) / 255.0) * 100.0;
    lut[i] = static_cast<uint8_t>((cie1931_luminance(lightness) * 255.0) + 0.5);
  }
  return lut;
}

constexpr std::array<uint8_t, 256> CIE1931_LUT = build_cie1931_lut();

}  // namespace

uint8_t cie1931_lut(uint8_t value) { return CIE1931_LUT[value]; }

size_t bcm_padding_words(uint8_t bit_plane) {
  constexpr size_t BASE_DISPLAY = WIDTH - LATCH_BLANKING_WORDS;
  if (bit_plane <= LSB_MSB_TRANSITION_BIT) {
    return LATCH_BLANKING_WORDS + BASE_DISPLAY;
  }
  const size_t repetitions = size_t{1} << (bit_plane - LSB_MSB_TRANSITION_BIT - 1);
  return LATCH_BLANKING_WORDS + (repetitions * BASE_DISPLAY);
}

OeWindow compute_oe_window(uint8_t bit_plane, uint8_t brightness) {
  const size_t padding_words = bcm_padding_words(bit_plane);
  if (brightness == 0) {
    return {padding_words, 0, 0};
  }

  const int effective_brightness = remap_brightness(brightness);
  const int padding_available = static_cast<int>(padding_words - LATCH_BLANKING_WORDS);
  const int rightshift = (bit_plane <= LSB_MSB_TRANSITION_BIT) ? ((LSB_MSB_TRANSITION_BIT + 1) - bit_plane) : 0;
  const int total_shift = 8 + rightshift;
  const int64_t scaled = static_cast<int64_t>(padding_available) * effective_brightness;
  const int64_t rounding = int64_t{1} << (total_shift - 1);
  int display_count = static_cast<int>((scaled + rounding) >> total_shift);

  const int min_bit_for_display = std::max(0, static_cast<int>(BIT_DEPTH) - 1 - (effective_brightness >> 4));
  if (display_count == 0 && bit_plane >= min_bit_for_display) {
    display_count = 1;
  }
  display_count = std::min(display_count, padding_available - 1);
  if (display_count == 0) {
    return {padding_words, 0, 0};
  }

  const size_t start_display = (padding_words - static_cast<size_t>(display_count)) / 2;
  const size_t end_display =
      std::min(start_display + static_cast<size_t>(display_count), padding_words - LATCH_BLANKING_WORDS);
  return {start_display, end_display - start_display, padding_words - end_display};
}

void pack_row_pair(const uint32_t *framebuffer, uint8_t row_pair, const SlotWriteView &dst) {
  static_assert((PAD_CHUNK_WORDS & 1U) == 0, "PAD_CHUNK_WORDS must be even for 32-bit fills");
  const uint16_t row_addr = static_cast<uint16_t>(row_pair & ADDR_MASK) << ADDR_SHIFT;
  const uint16_t pixel_base = BIT_CLK_GATE | BIT_OE | row_addr;
  const uint16_t pad_on_word = row_addr;
  const uint16_t pad_off_word = row_addr | BIT_OE;

  const uint32_t pad_on_pair = static_cast<uint32_t>(pad_on_word) | (static_cast<uint32_t>(pad_on_word) << 16);
  const uint32_t pad_off_pair = static_cast<uint32_t>(pad_off_word) | (static_cast<uint32_t>(pad_off_word) << 16);
  auto *pad_on32 = reinterpret_cast<uint32_t *>(dst.pad_on);
  auto *pad_off32 = reinterpret_cast<uint32_t *>(dst.pad_off);
  for (size_t i = 0; i < PAD_CHUNK_WORDS / 2; ++i) {
    pad_on32[i] = pad_on_pair;
    pad_off32[i] = pad_off_pair;
  }

  // 4x1 panels are rotated 180° (right-to-left chain):
  //   physical upper half (R1/G1/B1, dma_y = row_pair)      -> logical y = 63 - row_pair
  //   physical lower half (R2/G2/B2, dma_y = row_pair + 32) -> logical y = 31 - row_pair
  //   physical column col (0..511)                          -> logical x = 511 - col
  const uint32_t *upper_scanline = framebuffer + static_cast<size_t>((HEIGHT - 1) - row_pair) * WIDTH;
  const uint32_t *lower_scanline = framebuffer + static_cast<size_t>((ROW_PAIRS - 1) - row_pair) * WIDTH;

  for (size_t col = 0; col < WIDTH; ++col) {
    const size_t x = (WIDTH - 1) - col;
    const uint32_t upper = upper_scanline[x];
    const uint32_t lower = lower_scanline[x];

    const uint8_t r1 = CIE1931_LUT[upper & 0xFFU];
    const uint8_t g1 = CIE1931_LUT[(upper >> 8) & 0xFFU];
    const uint8_t b1 = CIE1931_LUT[(upper >> 16) & 0xFFU];
    const uint8_t r2 = CIE1931_LUT[lower & 0xFFU];
    const uint8_t g2 = CIE1931_LUT[(lower >> 8) & 0xFFU];
    const uint8_t b2 = CIE1931_LUT[(lower >> 16) & 0xFFU];

    const uint16_t base = (col == WIDTH - 1) ? static_cast<uint16_t>(pixel_base | BIT_LAT) : pixel_base;

    for (uint8_t bit_plane = 0; bit_plane < BIT_DEPTH; ++bit_plane) {
      dst.pixels[static_cast<size_t>(bit_plane) * WIDTH + col] = static_cast<uint16_t>(
          base | (((r1 >> bit_plane) & 1U) << R1_BIT_POS) | (((r2 >> bit_plane) & 1U) << R2_BIT_POS) |
          (((g1 >> bit_plane) & 1U) << G1_BIT_POS) | (((g2 >> bit_plane) & 1U) << G2_BIT_POS) |
          (((b1 >> bit_plane) & 1U) << B1_BIT_POS) | (((b2 >> bit_plane) & 1U) << B2_BIT_POS));
    }
  }
}

namespace {

// Quadratic brightness remap matching esp-hub75's Lagrange curve through (1, min), (128, 128), (255, 255)
// so low brightness preserves 4:2:1 BCM ratios on the upper Bit Planes.
int remap_brightness(uint8_t brightness) {
  if (brightness == 0) {
    return 0;
  }
  constexpr int MAX_PIXELS = static_cast<int>(WIDTH - LATCH_BLANKING_WORDS);
  constexpr int MIN_BRIGHTNESS = (4 * 256 + MAX_PIXELS - 1) / MAX_PIXELS;  // 3 for 511 pixels
  constexpr float Y1 = static_cast<float>(MIN_BRIGHTNESS);
  constexpr float Y2 = 128.0f;
  constexpr float Y3 = 255.0f;
  constexpr float DENOM = -4096258.0f;  // (1-128)*(1-255)*(128-255)
  constexpr float A = (255.0f * (Y2 - Y1) + 128.0f * (Y1 - Y3) + 1.0f * (Y3 - Y2)) / DENOM;
  constexpr float B =
      (255.0f * 255.0f * (Y1 - Y2) + 128.0f * 128.0f * (Y3 - Y1) + 1.0f * 1.0f * (Y2 - Y3)) / DENOM;
  constexpr float C =
      (128.0f * 255.0f * (128.0f - 255.0f) * Y1 + 255.0f * 1.0f * (255.0f - 1.0f) * Y2 +
       1.0f * 128.0f * (1.0f - 128.0f) * Y3) /
      DENOM;

  const float x = static_cast<float>(brightness);
  const int mapped = static_cast<int>((A * x * x) + (B * x) + C + 0.5f);
  return std::clamp(mapped, MIN_BRIGHTNESS, 255);
}

}  // namespace

}  // namespace hub75_p4
