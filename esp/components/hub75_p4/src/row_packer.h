// =============================================================================
// row_packer.h — Pure-CPU Row-Pair packing, CIE-1931 LUT, and BCM OE Window math
// =============================================================================
//
// Pure, hardware-free C++ pixel-to-bitstream conversion for Core 1's scanout
// loop (~320 us budget per Row-Pair at 32 MHz). Streaming rows straight from a
// logical PSRAM Framebuffer into a 16 KB SRAM ring eliminates per-pixel
// coordinate transforms (~57 ms/frame) while keeping the packing and timing
// math testable on the host with g++ and zero ESP-IDF dependencies.
//
// 16-bit PARLIO TX word layout:
//   Each pixel or padding clock outputs one 16-bit word across PARLIO data[15:0]:
//     bit  0: B2        bit  8: OE  (active low: 0 = lit, 1 = blanked)
//     bit  1: B1        bit  9: LAT (active high on column 511 to latch shift reg)
//     bit  2: G2        bits 10..14: A..E (5-bit Row-Pair address 0..31)
//     bit  3: G1        bit 15: CLK_GATE (1 = emit shift clock, 0 = hold clock low)
//     bit  4: R2
//     bit  5: R1
//     bits 6..7: unused (GPIO_NUM_NC)
//
//   Because PARLIO TX is configured with MSB clock-gating, pixel words set bit 15
//   so the panel shifts data in, while OE padding words clear bit 15 so the panel
//   holds the latched Bit Plane lit/blanked without advancing the shift register.
// =============================================================================
#pragma once

#include "hub75_p4/geometry.h"

#include <cstddef>
#include <cstdint>

namespace hub75_p4 {

/// Highest Bit Plane that fits inside a single base OE Window (511 words).
/// Bit Planes 0..4 share the same total duration and vary active_on by powers of 2;
/// Bit Planes 5..7 double their total padding duration (1x, 2x, 4x base) to achieve
/// full 8-bit Binary Code Modulation without dimming the lower bits.
constexpr uint8_t LSB_MSB_TRANSITION_BIT = 4;

/// Blank words reserved at the end of every Bit Plane to prevent ghosting across
/// latch and address transitions.
constexpr size_t LATCH_BLANKING_WORDS = 1;

/// Size of each reusable OE hold buffer (`pad_on` and `pad_off`) in 16-bit words.
/// Long OE Windows (>256 words) are mounted as repeated GDMA descriptors pointing
/// at this same 512-byte chunk, keeping internal SRAM usage tiny.
constexpr size_t PAD_CHUNK_WORDS = 256;

/// Bit positions of the 6 HUB75 RGB data lanes inside each 16-bit PARLIO word.
/// Matched to the GPIO routing table in `parlio_ring.cpp`.
constexpr uint8_t B2_BIT_POS = 0;  ///< Lower-half blue bit position.
constexpr uint8_t B1_BIT_POS = 1;  ///< Upper-half blue bit position.
constexpr uint8_t G2_BIT_POS = 2;  ///< Lower-half green bit position.
constexpr uint8_t G1_BIT_POS = 3;  ///< Upper-half green bit position.
constexpr uint8_t R2_BIT_POS = 4;  ///< Lower-half red bit position.
constexpr uint8_t R1_BIT_POS = 5;  ///< Upper-half red bit position.

/// Bitmasks for individual HUB75 signals inside a 16-bit PARLIO TX word.
constexpr uint16_t BIT_B2 = 1U << B2_BIT_POS;     ///< Lower-half blue mask.
constexpr uint16_t BIT_B1 = 1U << B1_BIT_POS;     ///< Upper-half blue mask.
constexpr uint16_t BIT_G2 = 1U << G2_BIT_POS;     ///< Lower-half green mask.
constexpr uint16_t BIT_G1 = 1U << G1_BIT_POS;     ///< Upper-half green mask.
constexpr uint16_t BIT_R2 = 1U << R2_BIT_POS;     ///< Lower-half red mask.
constexpr uint16_t BIT_R1 = 1U << R1_BIT_POS;     ///< Upper-half red mask.
constexpr uint16_t BIT_OE = 1U << 8;              ///< Output Enable mask (1 = blanked, 0 = lit).
constexpr uint16_t BIT_LAT = 1U << 9;             ///< Latch strobe mask (set on last pixel of a Bit Plane).
constexpr uint16_t ADDR_SHIFT = 10;               ///< Bit shift for the 5-bit Row-Pair address (A..E).
constexpr uint16_t ADDR_MASK = 0x1FU;             ///< 5-bit mask covering Row-Pairs 0..31.
constexpr uint16_t BIT_CLK_GATE = 1U << 15;       ///< PARLIO MSB clock-gate (1 = clock active, 0 = clock held).

/// Word counts partitioning one Bit Plane's OE Window into three contiguous phases:
///   1. `leading_blank`  words with OE=1 (blanked before lighting)
///   2. `active_on`      words with OE=0 (LEDs illuminated)
///   3. `trailing_blank` words with OE=1 (blanked after lighting, >= LATCH_BLANKING_WORDS)
/// Always satisfies: `leading_blank + active_on + trailing_blank == bcm_padding_words(bit_plane)`.
struct OeWindow {
  size_t leading_blank;   ///< Blanked words before OE goes low.
  size_t active_on;       ///< Illuminated words while OE is low.
  size_t trailing_blank;  ///< Blanked words after OE goes high.
};

/// Non-owning view into one Scanout Slot's writable memory buffers.
/// On hardware, these point to the non-cacheable L2MEM mirrors in ParlioRing so
/// Core 1 writes bypass the L2 cache directly to AXI-GDMA memory; in host tests,
/// they point to plain `std::vector<uint16_t>` buffers.
struct SlotWriteView {
  uint16_t *pixels;   ///< `BIT_DEPTH * WIDTH` (4,096) words: 8 contiguous Bit Planes of 512 pixels.
  uint16_t *pad_on;   ///< `PAD_CHUNK_WORDS` (256) words filled with `row_addr` (OE=0, CLK_GATE=0).
  uint16_t *pad_off;  ///< `PAD_CHUNK_WORDS` (256) words filled with `row_addr | BIT_OE` (OE=1, CLK_GATE=0).
};

/// Maps a linear 8-bit color channel (0..255) through a compile-time CIE-1931
/// lightness-to-luminance lookup table for perceptually uniform LED brightness.
uint8_t cie1931_lut(uint8_t value);

/// Returns the total OE hold duration (in 16-bit PARLIO words) for `bit_plane` (0..7).
/// At 32 MHz, each word lasts 31.25 ns; summing across all 8 Bit Planes plus pixel
/// shifts gives 10,236 words (~320 us) per Row-Pair (~10.2 ms / 97.7 Hz per frame).
size_t bcm_padding_words(uint8_t bit_plane);

/// Computes the centered OE Window for `bit_plane` (0..7) at global `brightness` (0..255).
/// Centering the active pulse inside the padding window keeps power-rail current
/// transitions symmetric and guarantees at least `LATCH_BLANKING_WORDS` of blanking
/// before the next Bit Plane's data shifts in.
OeWindow compute_oe_window(uint8_t bit_plane, uint8_t brightness);

/// Packs one 512x64 Row-Pair (`row_pair` in 0..31) from separate upper (`y = row_pair`) and
/// lower (`y = row_pair + 32`) RGBX8888 framebuffers into `dst` (8 Bit Planes + row-addressed
/// `pad_on`/`pad_off`). Passing distinct buffers lets Core 1 defer the lower half by one refresh.
void pack_row_pair(const uint32_t *upper_framebuffer, const uint32_t *lower_framebuffer, uint8_t row_pair,
                   const SlotWriteView &dst);

/// Convenience overload packing both halves from the same logical `framebuffer`.
///
/// Example:
///   hub75_p4::pack_row_pair(front_fb, row_pair, ring.slot_write_view(slot_idx));
inline void pack_row_pair(const uint32_t *framebuffer, uint8_t row_pair, const SlotWriteView &dst) {
  pack_row_pair(framebuffer, framebuffer, row_pair, dst);
}

}  // namespace hub75_p4
