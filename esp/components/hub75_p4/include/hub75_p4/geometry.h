// Hardware-independent geometry, pinout, and RGBX8888 packing definitions for hub75_p4.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hub75_p4 {

constexpr size_t WIDTH = 512;
constexpr size_t HEIGHT = 64;
constexpr size_t ROW_PAIRS = HEIGHT / 2;
constexpr size_t BIT_DEPTH = 8;
constexpr size_t SCANOUT_SLOT_COUNT = 2;
constexpr size_t FRAMEBUFFER_PIXELS = WIDTH * HEIGHT;
constexpr uint32_t DEFAULT_CLOCK_HZ = 32'000'000;
constexpr uint8_t DEFAULT_BRIGHTNESS = 220;

struct Pins {
  int8_t r1;
  int8_t g1;
  int8_t b1;
  int8_t r2;
  int8_t g2;
  int8_t b2;
  int8_t a;
  int8_t b;
  int8_t c;
  int8_t d;
  int8_t e;
  int8_t lat;
  int8_t oe;
  int8_t clk;
};

// Pack 8-bit RGB into little-endian RGBX8888 (byte 0 = R, byte 1 = G, byte 2 = B).
constexpr uint32_t pack_rgb(uint8_t r, uint8_t g, uint8_t b) {
  return static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8) | (static_cast<uint32_t>(b) << 16);
}

}  // namespace hub75_p4
