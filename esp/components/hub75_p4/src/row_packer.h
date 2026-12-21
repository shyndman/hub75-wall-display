// Pure CPU Row-Pair packer and BCM OE window math (no hardware dependencies).
#pragma once

#include "hub75_p4/geometry.h"

#include <cstddef>
#include <cstdint>

namespace hub75_p4 {

constexpr uint8_t LSB_MSB_TRANSITION_BIT = 4;
constexpr size_t LATCH_BLANKING_WORDS = 1;
constexpr size_t PAD_CHUNK_WORDS = 256;

// 16-bit PARLIO TX word bit positions matching the ESP32-P4 pin routing.
constexpr uint8_t B2_BIT_POS = 0;
constexpr uint8_t B1_BIT_POS = 1;
constexpr uint8_t G2_BIT_POS = 2;
constexpr uint8_t G1_BIT_POS = 3;
constexpr uint8_t R2_BIT_POS = 4;
constexpr uint8_t R1_BIT_POS = 5;
constexpr uint16_t BIT_B2 = 1U << B2_BIT_POS;
constexpr uint16_t BIT_B1 = 1U << B1_BIT_POS;
constexpr uint16_t BIT_G2 = 1U << G2_BIT_POS;
constexpr uint16_t BIT_G1 = 1U << G1_BIT_POS;
constexpr uint16_t BIT_R2 = 1U << R2_BIT_POS;
constexpr uint16_t BIT_R1 = 1U << R1_BIT_POS;
constexpr uint16_t BIT_OE = 1U << 8;
constexpr uint16_t BIT_LAT = 1U << 9;
constexpr uint16_t ADDR_SHIFT = 10;
constexpr uint16_t ADDR_MASK = 0x1FU;
constexpr uint16_t BIT_CLK_GATE = 1U << 15;

struct OeWindow {
  size_t leading_blank;
  size_t active_on;
  size_t trailing_blank;
};

struct SlotWriteView {
  uint16_t *pixels;
  uint16_t *pad_on;
  uint16_t *pad_off;
};

// CIE-1931 gamma-corrected 8-bit value for a linear 8-bit channel.
uint8_t cie1931_lut(uint8_t value);

// BCM OE padding word count for a Bit Plane (0..7).
size_t bcm_padding_words(uint8_t bit_plane);

// Leading blank, active OE-low, and trailing blank word counts for a Bit Plane and brightness.
OeWindow compute_oe_window(uint8_t bit_plane, uint8_t brightness);

// Pack one 180°-rotated 512x64 Row-Pair (0..31) from an RGBX8888 Framebuffer into a Scanout Slot.
void pack_row_pair(const uint32_t *framebuffer, uint8_t row_pair, const SlotWriteView &dst);

}  // namespace hub75_p4
