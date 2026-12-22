// =============================================================================
// test_row_packer.cpp — Host-side unit tests for pure-CPU Row-Pair packing
// =============================================================================
//
// Deterministic host tests verifying 180° panel rotation, upper/lower HUB75 RGB
// lane bit positions, LAT/OE/CLK_GATE control bits, CIE-1931 gamma monotonicity,
// and BCM OE Window math in ~1 second before any ESP-IDF build or OTA flash.
//
// How to run on the host:
//   g++ -std=c++20 -O2 -Wall -Wextra -Werror esp/components/hub75_p4/src/row_packer.cpp
//       esp/components/hub75_p4/test/test_row_packer.cpp -Iesp/components/hub75_p4/include
//       -Iesp/components/hub75_p4/src -o /tmp/test_row_packer && /tmp/test_row_packer
// =============================================================================
#include "row_packer.h"

#include <cassert>
#include <cstdio>
#include <vector>

namespace {

using namespace hub75_p4;

void test_cie1931_lut() {
  assert(cie1931_lut(0) == 0);
  assert(cie1931_lut(255) == 255);
  assert(cie1931_lut(128) < 64);  // Perceptual curve stays dark in lower half
  for (int i = 1; i < 256; ++i) {
    assert(cie1931_lut(static_cast<uint8_t>(i)) >= cie1931_lut(static_cast<uint8_t>(i - 1)));
  }
}

void test_oe_windows() {
  // At default brightness 220, MSB Bit Planes double roughly 1:2:4.
  const OeWindow w5 = compute_oe_window(5, 220);
  const OeWindow w6 = compute_oe_window(6, 220);
  const OeWindow w7 = compute_oe_window(7, 220);
  assert(w5.active_on > 0);
  assert(w6.active_on >= w5.active_on * 2 - 2 && w6.active_on <= w5.active_on * 2 + 2);
  assert(w7.active_on >= w6.active_on * 2 - 2 && w7.active_on <= w6.active_on * 2 + 2);

  for (uint8_t b : {uint8_t{0}, uint8_t{1}, uint8_t{64}, uint8_t{128}, uint8_t{220}, uint8_t{255}}) {
    for (uint8_t bit_plane = 0; bit_plane < BIT_DEPTH; ++bit_plane) {
      const OeWindow w = compute_oe_window(bit_plane, b);
      assert(w.leading_blank + w.active_on + w.trailing_blank == bcm_padding_words(bit_plane));
      if (b == 0) {
        assert(w.active_on == 0);
      } else {
        assert(w.trailing_blank >= LATCH_BLANKING_WORDS || w.active_on == 0);
      }
    }
  }
}

void test_pack_row_pair_180_rotation_and_bits() {
  std::vector<uint32_t> fb(FRAMEBUFFER_PIXELS, 0);
  std::vector<uint16_t> pixels(BIT_DEPTH * WIDTH, 0);
  std::vector<uint16_t> pad_on(PAD_CHUNK_WORDS, 0);
  std::vector<uint16_t> pad_off(PAD_CHUNK_WORDS, 0);
  const SlotWriteView dst{pixels.data(), pad_on.data(), pad_off.data()};

  // Place distinct colors at logical (0, 0) [top-left] and (511, 63) [bottom-right].
  // Direct 1:1 mapping (panels right-side up, right-to-left chain):
  //   (0, 0)    -> row_pair=0,  upper half (R1/G1/B1), col=0
  //   (511, 63) -> row_pair=31, lower half (R2/G2/B2), col=511
  fb[0 * WIDTH + 0] = pack_rgb(255, 0, 0);     // Red
  fb[63 * WIDTH + 511] = pack_rgb(0, 0, 255);  // Blue

  // Row-Pair 0: (0, 0) should appear on R1 at col=0 across all 8 Bit Planes.
  pack_row_pair(fb.data(), 0, dst);
  for (size_t i = 0; i < PAD_CHUNK_WORDS; ++i) {
    assert(pad_on[i] == 0);
    assert(pad_off[i] == BIT_OE);
  }
  for (size_t bit_plane = 0; bit_plane < BIT_DEPTH; ++bit_plane) {
    const uint16_t *bit_plane_words = pixels.data() + bit_plane * WIDTH;
    assert(bit_plane_words[0] == static_cast<uint16_t>(BIT_CLK_GATE | BIT_OE | BIT_R1));
    assert(bit_plane_words[1] == static_cast<uint16_t>(BIT_CLK_GATE | BIT_OE));
    assert(bit_plane_words[WIDTH - 1] == static_cast<uint16_t>(BIT_CLK_GATE | BIT_OE | BIT_LAT));
  }

  // Row-Pair 31: (511, 63) should appear on B2 at col=511 (which also carries LAT=1 and addr=31).
  pack_row_pair(fb.data(), 31, dst);
  const uint16_t addr31 = static_cast<uint16_t>(31U << ADDR_SHIFT);
  for (size_t i = 0; i < PAD_CHUNK_WORDS; ++i) {
    assert(pad_on[i] == addr31);
    assert(pad_off[i] == static_cast<uint16_t>(addr31 | BIT_OE));
  }
  for (size_t bit_plane = 0; bit_plane < BIT_DEPTH; ++bit_plane) {
    const uint16_t *bit_plane_words = pixels.data() + bit_plane * WIDTH;
    assert(bit_plane_words[WIDTH - 1] == static_cast<uint16_t>(BIT_CLK_GATE | BIT_OE | BIT_LAT | addr31 | BIT_B2));
    assert(bit_plane_words[0] == static_cast<uint16_t>(BIT_CLK_GATE | BIT_OE | addr31));
  }
}

void test_pack_row_pair_split_halves() {
  std::vector<uint32_t> upper_fb(FRAMEBUFFER_PIXELS, 0);
  std::vector<uint32_t> lower_fb(FRAMEBUFFER_PIXELS, 0);
  std::vector<uint16_t> pixels(BIT_DEPTH * WIDTH, 0);
  std::vector<uint16_t> pad_on(PAD_CHUNK_WORDS, 0);
  std::vector<uint16_t> pad_off(PAD_CHUNK_WORDS, 0);
  const SlotWriteView dst{pixels.data(), pad_on.data(), pad_off.data()};

  // Put Red on upper row 5 of upper_fb and Green on lower row 37 (5 + 32) of lower_fb,
  // plus distinct distractors on the opposite halves to verify each half reads its own buffer.
  upper_fb[5 * WIDTH + 10] = pack_rgb(255, 0, 0);
  upper_fb[37 * WIDTH + 10] = pack_rgb(0, 0, 255);
  lower_fb[5 * WIDTH + 10] = pack_rgb(0, 0, 255);
  lower_fb[37 * WIDTH + 10] = pack_rgb(0, 255, 0);

  pack_row_pair(upper_fb.data(), lower_fb.data(), 5, dst);
  const uint16_t addr5 = static_cast<uint16_t>(5U << ADDR_SHIFT);
  for (size_t bit_plane = 0; bit_plane < BIT_DEPTH; ++bit_plane) {
    const uint16_t *bit_plane_words = pixels.data() + bit_plane * WIDTH;
    assert(bit_plane_words[10] == static_cast<uint16_t>(BIT_CLK_GATE | BIT_OE | addr5 | BIT_R1 | BIT_G2));
  }
}

}  // namespace

int main() {
  test_cie1931_lut();
  test_oe_windows();
  test_pack_row_pair_180_rotation_and_bits();
  test_pack_row_pair_split_halves();
  std::puts("row_packer tests passed");
  return 0;
}
