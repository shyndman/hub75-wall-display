// Host unit tests for row_packer: 180° 4x1 mapping, CIE-1931 LUT, control bits, and BCM OE windows.
#include "row_packer.h"

#include <cassert>
#include <cstdio>
#include <vector>

namespace {

using namespace hub75_p4;

constexpr uint32_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8) | (static_cast<uint32_t>(b) << 16);
}

void test_cie1931_lut() {
  assert(cie1931_lut(0) == 0);
  assert(cie1931_lut(255) == 255);
  assert(cie1931_lut(128) < 64);  // Perceptual curve stays dark in lower half
  for (int i = 1; i < 256; ++i) {
    assert(cie1931_lut(static_cast<uint8_t>(i)) >= cie1931_lut(static_cast<uint8_t>(i - 1)));
  }
}

void test_oe_windows() {
  // At default brightness 220, MSB planes double roughly 1:2:4.
  const OeWindow w5 = compute_oe_window(5, 220);
  const OeWindow w6 = compute_oe_window(6, 220);
  const OeWindow w7 = compute_oe_window(7, 220);
  assert(w5.active_on > 0);
  assert(w6.active_on >= w5.active_on * 2 - 2 && w6.active_on <= w5.active_on * 2 + 2);
  assert(w7.active_on >= w6.active_on * 2 - 2 && w7.active_on <= w6.active_on * 2 + 2);

  for (uint8_t b : {uint8_t{0}, uint8_t{1}, uint8_t{64}, uint8_t{128}, uint8_t{220}, uint8_t{255}}) {
    for (uint8_t bit = 0; bit < PACKER_BIT_DEPTH; ++bit) {
      const OeWindow w = compute_oe_window(bit, b);
      assert(w.leading_blank + w.active_on + w.trailing_blank == bcm_padding_words(bit));
      if (b == 0) {
        assert(w.active_on == 0);
      } else {
        assert(w.trailing_blank >= LATCH_BLANKING_WORDS || w.active_on == 0);
      }
    }
  }
}

void test_pack_row_pair_180_rotation_and_bits() {
  std::vector<uint32_t> fb(PACKER_WIDTH * PACKER_HEIGHT, 0);
  std::vector<uint16_t> pixels(PACKER_BIT_DEPTH * PACKER_WIDTH, 0);
  std::vector<uint16_t> pad_on(PAD_CHUNK_WORDS, 0);
  std::vector<uint16_t> pad_off(PAD_CHUNK_WORDS, 0);

  // Place distinct colors at logical (0, 0) [top-left] and (511, 63) [bottom-right].
  // Under 180° rotation:
  //   (511, 63) -> row_pair=0, upper half (R1/G1/B1), col=0
  //   (0, 0)    -> row_pair=31, lower half (R2/G2/B2), col=511
  fb[63 * PACKER_WIDTH + 511] = rgb(255, 0, 0);  // Red
  fb[0 * PACKER_WIDTH + 0] = rgb(0, 0, 255);     // Blue

  // Row-pair 0: (511, 63) should appear on R1 at col=0 across all 8 bit planes.
  pack_row_pair(fb.data(), 0, pixels.data(), pad_on.data(), pad_off.data());
  for (size_t i = 0; i < PAD_CHUNK_WORDS; ++i) {
    assert(pad_on[i] == 0);
    assert(pad_off[i] == BIT_OE);
  }
  for (size_t bit = 0; bit < PACKER_BIT_DEPTH; ++bit) {
    const uint16_t *plane = pixels.data() + bit * PACKER_WIDTH;
    assert(plane[0] == static_cast<uint16_t>(BIT_CLK_GATE | BIT_OE | BIT_R1));
    assert(plane[1] == static_cast<uint16_t>(BIT_CLK_GATE | BIT_OE));
    assert(plane[PACKER_WIDTH - 1] == static_cast<uint16_t>(BIT_CLK_GATE | BIT_OE | BIT_LAT));
  }

  // Row-pair 31: (0, 0) should appear on B2 at col=511 (which also carries LAT=1 and addr=31).
  pack_row_pair(fb.data(), 31, pixels.data(), pad_on.data(), pad_off.data());
  const uint16_t addr31 = static_cast<uint16_t>(31U << ADDR_SHIFT);
  for (size_t i = 0; i < PAD_CHUNK_WORDS; ++i) {
    assert(pad_on[i] == addr31);
    assert(pad_off[i] == static_cast<uint16_t>(addr31 | BIT_OE));
  }
  for (size_t bit = 0; bit < PACKER_BIT_DEPTH; ++bit) {
    const uint16_t *plane = pixels.data() + bit * PACKER_WIDTH;
    assert(plane[PACKER_WIDTH - 1] == static_cast<uint16_t>(BIT_CLK_GATE | BIT_OE | BIT_LAT | addr31 | BIT_B2));
    assert(plane[0] == static_cast<uint16_t>(BIT_CLK_GATE | BIT_OE | addr31));
  }
}

}  // namespace

int main() {
  test_cie1931_lut();
  test_oe_windows();
  test_pack_row_pair_180_rotation_and_bits();
  std::puts("row_packer tests passed");
  return 0;
}
