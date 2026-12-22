// =============================================================================
// row_packer.cpp — Pure-CPU Row-Pair packing, CIE-1931 LUT, and BCM OE timing
// =============================================================================
//
// Packs one 512x64 Row-Pair (512 upper + 512 lower pixels across 8 Bit Planes)
// sequentially out of PSRAM into a 16 KB internal-SRAM Scanout Slot well inside
// Core 1's ~320 us Row-Pair budget at 32 MHz (~97.7 Hz wall refresh). Applying
// the 180° panel-chain reversal and CIE-1931 gamma lookup on the fly eliminates
// both the old driver's per-pixel coordinate transforms (~57 ms/frame) and any
// intermediate transformed buffer.
//
// Key details:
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

#ifdef ESP_PLATFORM
#include <esp_attr.h>
#define HUB75_DRAM_ATTR DRAM_ATTR
#define HUB75_IRAM_ATTR IRAM_ATTR
#else
#define HUB75_DRAM_ATTR
#define HUB75_IRAM_ATTR
#endif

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

// Spreads 4 bits of a CIE-1931 byte across the 4 bytes of a native 32-bit word
// (bit (plane_offset + i) -> byte i, bit 0). Two 1 KB DRAM-resident tables (`lo` = planes 0..3,
// `hi` = planes 4..7) let RV32 compute all 8 Bit Planes for a pixel pair using only 32-bit ops.
constexpr std::array<uint32_t, 256> build_cie1931_spread_lut(size_t plane_offset) {
  std::array<uint32_t, 256> lut{};
  for (size_t i = 0; i < 256; ++i) {
    const uint8_t v = CIE1931_LUT[i];
    uint32_t packed = 0;
    for (size_t p = 0; p < 4; ++p) {
      if ((v >> (plane_offset + p)) & 1U) {
        packed |= uint32_t{1} << (p * 8);
      }
    }
    lut[i] = packed;
  }
  return lut;
}

HUB75_DRAM_ATTR constexpr std::array<uint32_t, 256> CIE1931_SPREAD_LO = build_cie1931_spread_lut(0);
HUB75_DRAM_ATTR constexpr std::array<uint32_t, 256> CIE1931_SPREAD_HI = build_cie1931_spread_lut(4);

inline uint32_t pack_half_planes(const std::array<uint32_t, 256> &lut, uint32_t upper, uint32_t lower) {
  return (lut[upper & 0xFFU] << R1_BIT_POS) | (lut[(upper >> 8) & 0xFFU] << G1_BIT_POS) |
         (lut[(upper >> 16) & 0xFFU] << B1_BIT_POS) | (lut[lower & 0xFFU] << R2_BIT_POS) |
         (lut[(lower >> 8) & 0xFFU] << G2_BIT_POS) | (lut[(lower >> 16) & 0xFFU] << B2_BIT_POS);
}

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

void HUB75_IRAM_ATTR pack_row_pair(const uint32_t *upper_framebuffer, const uint32_t *lower_framebuffer,
                                   uint8_t row_pair, const SlotWriteView &dst) {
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

  // Right-to-left 4x1 chain (HUB75 input on right edge, output on left edge, panels right-side up):
  //   HUB75 shift registers push col=0 to the far (left-most) panel and keep col=511 on the near
  //   (right-most) panel, so logical (x, y) maps 1:1 with zero rotation:
  //   physical upper half (R1/G1/B1, dma_y = row_pair)      -> logical y = row_pair
  //   physical lower half (R2/G2/B2, dma_y = row_pair + 32) -> logical y = row_pair + 32
  const uint32_t *upper_scanline = upper_framebuffer + static_cast<size_t>(row_pair) * WIDTH;
  const uint32_t *lower_scanline = lower_framebuffer + static_cast<size_t>(row_pair + ROW_PAIRS) * WIDTH;
  const uint32_t pair_base = static_cast<uint32_t>(pixel_base) | (static_cast<uint32_t>(pixel_base) << 16);

  static_assert((WIDTH & 1U) == 0, "WIDTH must be even for 32-bit pixel-pair writes");
  auto *p0_out = reinterpret_cast<uint32_t *>(dst.pixels + 0 * WIDTH);
  auto *p1_out = reinterpret_cast<uint32_t *>(dst.pixels + 1 * WIDTH);
  auto *p2_out = reinterpret_cast<uint32_t *>(dst.pixels + 2 * WIDTH);
  auto *p3_out = reinterpret_cast<uint32_t *>(dst.pixels + 3 * WIDTH);
  auto *p4_out = reinterpret_cast<uint32_t *>(dst.pixels + 4 * WIDTH);
  auto *p5_out = reinterpret_cast<uint32_t *>(dst.pixels + 5 * WIDTH);
  auto *p6_out = reinterpret_cast<uint32_t *>(dst.pixels + 6 * WIDTH);
  auto *p7_out = reinterpret_cast<uint32_t *>(dst.pixels + 7 * WIDTH);

  for (size_t col = 0; col < WIDTH; col += 2) {
    const uint32_t u0 = upper_scanline[col];
    const uint32_t l0 = lower_scanline[col];
    const uint32_t u1 = upper_scanline[col + 1];
    const uint32_t l1 = lower_scanline[col + 1];
    const uint32_t lo0 = pack_half_planes(CIE1931_SPREAD_LO, u0, l0);
    const uint32_t lo1 = pack_half_planes(CIE1931_SPREAD_LO, u1, l1);
    const uint32_t hi0 = pack_half_planes(CIE1931_SPREAD_HI, u0, l0);
    const uint32_t hi1 = pack_half_planes(CIE1931_SPREAD_HI, u1, l1);
    const size_t pair_idx = col >> 1;

    p0_out[pair_idx] = pair_base | (lo0 & 0xFFU) | ((lo1 & 0xFFU) << 16);
    p1_out[pair_idx] = pair_base | ((lo0 >> 8) & 0xFFU) | (((lo1 >> 8) & 0xFFU) << 16);
    p2_out[pair_idx] = pair_base | ((lo0 >> 16) & 0xFFU) | (((lo1 >> 16) & 0xFFU) << 16);
    p3_out[pair_idx] = pair_base | (lo0 >> 24) | ((lo1 >> 24) << 16);
    p4_out[pair_idx] = pair_base | (hi0 & 0xFFU) | ((hi1 & 0xFFU) << 16);
    p5_out[pair_idx] = pair_base | ((hi0 >> 8) & 0xFFU) | (((hi1 >> 8) & 0xFFU) << 16);
    p6_out[pair_idx] = pair_base | ((hi0 >> 16) & 0xFFU) | (((hi1 >> 16) & 0xFFU) << 16);
    p7_out[pair_idx] = pair_base | (hi0 >> 24) | ((hi1 >> 24) << 16);
  }
  for (size_t p = 0; p < BIT_DEPTH; ++p) {
    dst.pixels[p * WIDTH + (WIDTH - 1)] |= BIT_LAT;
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
