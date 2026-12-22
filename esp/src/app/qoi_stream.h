// =============================================================================
// qoi_stream.h — Frame envelope protocol and streaming QOI-to-RGBX8888 decoder
// =============================================================================
//
// Defines the 8-byte TCP frame envelope (`MTX1` + big-endian payload length)
// and a zero-allocation streaming QOI decoder that decodes arbitrary TCP recv()
// chunks directly into an internal-SRAM RGBX8888 Framebuffer without staging
// the full compressed QOI payload. Zero ESP-IDF dependencies so the exact same
// code runs under host unit tests and on the ESP32-P4.
// =============================================================================
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "hub75_p4/geometry.h"

namespace display_app {

/// Default TCP port on which the ESP listens for a single Scene connection.
constexpr uint16_t DEFAULT_FRAME_PORT = 7755;

/// Fixed 4-byte ASCII magic prefix for each TCP frame envelope.
constexpr std::array<uint8_t, 4> FRAME_MAGIC{'M', 'T', 'X', '1'};

/// Fixed TCP frame envelope size: 4-byte magic + 4-byte big-endian payload length.
constexpr size_t FRAME_HEADER_BYTES = 8;

/// Size in bytes of the standard QOI file header (`qoif` + w + h + channels + colorspace).
constexpr size_t QOI_HEADER_BYTES = 14;

/// Size in bytes of the standard QOI end-of-stream marker (`00*7, 01`).
constexpr size_t QOI_END_BYTES = 8;

/// Worst-case encoded size of one QOI RGB pixel (`QOI_OP_RGB` tag + 3 channel bytes).
constexpr size_t QOI_MAX_RGB_PIXEL_BYTES = 4;

/// Worst-case QOI payload size for 512x64 RGB888 (header + 4B/px + end marker).
constexpr uint32_t MAX_QOI_PAYLOAD_BYTES = static_cast<uint32_t>(
    QOI_HEADER_BYTES + hub75_p4::FRAMEBUFFER_PIXELS * QOI_MAX_RGB_PIXEL_BYTES + QOI_END_BYTES);

/// Validates an 8-byte TCP frame envelope (`MTX1` + big-endian length in
/// `1..=MAX_QOI_PAYLOAD_BYTES`) and writes the decoded length to `payload_len`.
bool parse_frame_header(const uint8_t hdr[FRAME_HEADER_BYTES], uint32_t &payload_len);

/// Incremental QOI decoder writing 512x64 RGB frames straight into RGBX8888.
///
/// Typical usage per frame:
///   decoder.reset(driver.back_buffer());
///   while (remaining > 0) {
///     if (!decoder.feed(chunk, n)) { ... }
///   }
///   if (decoder.is_done()) { driver.present(); }
class QoiStreamDecoder {
 public:
  /// Resets decoder state to stream a fresh 512x64 RGB QOI frame into `dst`.
  void reset(uint32_t *dst);

  /// Feeds the next chunk of compressed QOI bytes into the state machine.
  /// Returns `false` on any header mismatch, pixel overflow, corrupted end
  /// marker, or trailing bytes after the end marker.
  bool feed(const uint8_t *data, size_t len);

  /// Returns true once all 32,768 pixels and the 8-byte end marker have been validated.
  bool is_done() const { return stage_ == Stage::Done; }

 private:
  struct Pixel {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
  };

  enum class Stage : uint8_t {
    Header,
    Pixels,
    EndMarker,
    Done,
    Error,
  };

  bool take_pending(const uint8_t *&p, size_t &rem, size_t target);
  bool decode_op(const uint8_t *op);
  bool fail();
  static uint8_t hash(Pixel px);
  static size_t opcode_size(uint8_t tag);

  uint32_t *dst_{nullptr};
  size_t pixels_written_{0};
  Stage stage_{Stage::Error};
  Pixel prev_{0, 0, 0, 255};
  std::array<Pixel, 64> index_{};
  std::array<uint8_t, QOI_HEADER_BYTES> pending_{};
  size_t pending_len_{0};
};

}  // namespace display_app
