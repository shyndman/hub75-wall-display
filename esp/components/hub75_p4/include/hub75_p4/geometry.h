// =============================================================================
// geometry.h — Panel geometry, pinout, and pixel format for the 4x1 512x64 wall
// =============================================================================
//
// Why this file exists:
//   This work replaces a general-purpose, single-buffered HUB75 driver (which
//   spent ~57 ms/frame doing per-pixel coordinate transforms and ~272 KB of
//   internal SRAM) with a streaming driver built specifically for our 4x1
//   right-to-left (180°-rotated) 512x64 LED wall.
//
//   By fixing the wall's geometry and RGBX8888 pixel layout in one lightweight,
//   hardware-independent header, both the ESP32-P4 firmware and host-side unit
//   tests share a single source of truth with zero ESP-IDF dependencies.
//
// Example:
//   uint32_t *fb = driver.back_buffer();
//   fb[y * hub75_p4::WIDTH + x] = hub75_p4::pack_rgb(255, 128, 0);
// =============================================================================
#pragma once

#include <cstddef>
#include <cstdint>

namespace hub75_p4 {

/// Total horizontal resolution of the 4x1 chain of 128x64 HUB75 panels (pixels).
constexpr size_t WIDTH = 512;

/// Total vertical resolution of the 1/32-scan HUB75 panels (pixels).
constexpr size_t HEIGHT = 64;

/// Number of multiplexed HUB75 Row-Pairs (scan addresses 0..31).
/// Each Row-Pair drives scanline `r` (upper half) and `r + 32` (lower half) simultaneously.
constexpr size_t ROW_PAIRS = HEIGHT / 2;

/// Binary Code Modulation (BCM) color depth per channel (Bit Planes 0..7).
constexpr size_t BIT_DEPTH = 8;

/// Number of Scanout Slots in the internal-SRAM ping-pong ring.
/// Two slots (~16 KB total) let AXI-GDMA transmit one Row-Pair while Core 1 packs the next.
constexpr size_t SCANOUT_SLOT_COUNT = 2;

/// Total pixel count in one 512x64 Framebuffer (32,768 pixels = 128 KB in RGBX8888).
constexpr size_t FRAMEBUFFER_PIXELS = WIDTH * HEIGHT;

/// Default PARLIO shift clock (32 MHz = 160 MHz PLL / 5, ~97.7 Hz wall refresh at tBit=4).
/// Keeping this at or above 27 MHz prevents visible camera/eye flicker.
constexpr uint32_t DEFAULT_CLOCK_HZ = 32'000'000;

/// Default global brightness (0 = blank, 255 = full duty cycle).
constexpr uint8_t DEFAULT_BRIGHTNESS = 220;

/// GPIO mapping for all 14 HUB75 signals routed through ESP32-P4 PARLIO TX.
/// All values are ESP32-P4 GPIO numbers (negative values are left unconnected).
struct Pins {
  int8_t r1;   ///< Upper-half red data (R1).
  int8_t g1;   ///< Upper-half green data (G1).
  int8_t b1;   ///< Upper-half blue data (B1).
  int8_t r2;   ///< Lower-half red data (R2).
  int8_t g2;   ///< Lower-half green data (G2).
  int8_t b2;   ///< Lower-half blue data (B2).
  int8_t a;    ///< Row-Pair address bit 0 (A).
  int8_t b;    ///< Row-Pair address bit 1 (B).
  int8_t c;    ///< Row-Pair address bit 2 (C).
  int8_t d;    ///< Row-Pair address bit 3 (D).
  int8_t e;    ///< Row-Pair address bit 4 (E, required for 1/32 scan).
  int8_t lat;  ///< Shift-register latch strobe (active high at end of each Bit Plane).
  int8_t oe;   ///< Output Enable (active low: 0 = LEDs lit, 1 = LEDs blanked).
  int8_t clk;  ///< Pixel shift clock (gated by PARLIO TX MSB during OE hold padding).
};

/// Pack 8-bit linear RGB channels into a little-endian RGBX8888 Framebuffer pixel.
/// Byte 0 = R, byte 1 = G, byte 2 = B, byte 3 = 0 (unused).
///
/// Example:
///   constexpr uint32_t cyan = hub75_p4::pack_rgb(0, 255, 255);
constexpr uint32_t pack_rgb(uint8_t r, uint8_t g, uint8_t b) {
  return static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8) | (static_cast<uint32_t>(b) << 16);
}

}  // namespace hub75_p4
