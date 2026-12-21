// Pure CPU Row-Pair packer and BCM OE window math (no hardware dependencies).
#pragma once

#include <cstddef>
#include <cstdint>

namespace hub75_p4 {

constexpr size_t PACKER_WIDTH = 512;
constexpr size_t PACKER_HEIGHT = 64;
constexpr size_t PACKER_ROW_PAIRS = PACKER_HEIGHT / 2;
constexpr size_t PACKER_BIT_DEPTH = 8;
constexpr uint8_t LSB_MSB_TRANSITION_BIT = 4;
constexpr size_t LATCH_BLANKING_WORDS = 1;
constexpr size_t PAD_CHUNK_WORDS = 256;

// 16-bit PARLIO TX word bit assignments matching the ESP32-P4 pin routing.
constexpr uint16_t BIT_B2 = 1U << 0;
constexpr uint16_t BIT_B1 = 1U << 1;
constexpr uint16_t BIT_G2 = 1U << 2;
constexpr uint16_t BIT_G1 = 1U << 3;
constexpr uint16_t BIT_R2 = 1U << 4;
constexpr uint16_t BIT_R1 = 1U << 5;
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

// CIE-1931 gamma-corrected 8-bit value for a linear 8-bit channel.
uint8_t cie1931_lut(uint8_t value);

// BCM OE padding word count for a Bit Plane (0..7).
size_t bcm_padding_words(uint8_t bit_plane);

// Leading blank, active OE-low, and trailing blank word counts for a Bit Plane and brightness.
OeWindow compute_oe_window(uint8_t bit_plane, uint8_t brightness);

// Pack one 180°-rotated 512x64 Row-Pair (0..31) from an RGBX8888 Framebuffer into a Scanout Slot.
// slot_pixels must hold PACKER_BIT_DEPTH * PACKER_WIDTH words; pad_on/pad_off hold PAD_CHUNK_WORDS each.
void pack_row_pair(const uint32_t *framebuffer, uint8_t row_pair, uint16_t *slot_pixels, uint16_t *pad_on,
                   uint16_t *pad_off);

}  // namespace hub75_p4
