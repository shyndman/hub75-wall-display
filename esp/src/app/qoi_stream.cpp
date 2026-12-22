// =============================================================================
// qoi_stream.cpp — Streaming QOI-to-RGBX8888 state machine and envelope parser
// =============================================================================
//
// Decodes incoming QOI chunks directly into `hub75_p4::pack_rgb()` Framebuffer
// words with ~300 bytes of state and zero heap allocations, carrying at most 4
// leftover opcode bytes across recv() chunk boundaries.
// =============================================================================
#include "app/qoi_stream.h"

#include <algorithm>
#include <cstring>

namespace display_app {

namespace {

constexpr uint8_t QOI_OP_MASK = 0xC0U;
constexpr uint8_t QOI_OP_INDEX = 0x00U;
constexpr uint8_t QOI_OP_DIFF = 0x40U;
constexpr uint8_t QOI_OP_LUMA = 0x80U;
constexpr uint8_t QOI_OP_RUN = 0xC0U;
constexpr uint8_t QOI_OP_RGB = 0xFEU;
constexpr uint8_t QOI_OP_RGBA = 0xFFU;

constexpr size_t QOI_OFFSET_WIDTH = 4;
constexpr size_t QOI_OFFSET_HEIGHT = 8;
constexpr size_t QOI_OFFSET_CHANNELS = 12;
constexpr size_t QOI_OFFSET_COLORSPACE = 13;
constexpr uint8_t QOI_CHANNELS_RGB = 3;
constexpr uint8_t QOI_MAX_COLORSPACE = 1;

constexpr std::array<uint8_t, 4> QOI_MAGIC{'q', 'o', 'i', 'f'};
constexpr std::array<uint8_t, QOI_END_BYTES> QOI_END_MARKER{0, 0, 0, 0, 0, 0, 0, 1};

uint32_t read_be32(const uint8_t *p);

}  // namespace

bool parse_frame_header(const uint8_t hdr[FRAME_HEADER_BYTES], uint32_t &payload_len) {
  if (std::memcmp(hdr, FRAME_MAGIC.data(), FRAME_MAGIC.size()) != 0) {
    return false;
  }
  const uint32_t len = read_be32(hdr + FRAME_MAGIC.size());
  if (len == 0 || len > MAX_QOI_PAYLOAD_BYTES) {
    return false;
  }
  payload_len = len;
  return true;
}

void QoiStreamDecoder::reset(uint32_t *dst) {
  dst_ = dst;
  pixels_written_ = 0;
  stage_ = dst ? Stage::Header : Stage::Error;
  prev_ = Pixel{0, 0, 0, 255};
  index_.fill(Pixel{0, 0, 0, 0});
  pending_len_ = 0;
}

bool QoiStreamDecoder::feed(const uint8_t *data, size_t len) {
  if (stage_ == Stage::Error) {
    return false;
  }
  if (len == 0) {
    return true;
  }
  if (stage_ == Stage::Done) {
    return fail();
  }

  const uint8_t *p = data;
  size_t rem = len;

  if (stage_ == Stage::Header) {
    if (!take_pending(p, rem, QOI_HEADER_BYTES)) {
      return true;
    }
    const bool valid = std::memcmp(pending_.data(), QOI_MAGIC.data(), QOI_MAGIC.size()) == 0 &&
                       read_be32(pending_.data() + QOI_OFFSET_WIDTH) == hub75_p4::WIDTH &&
                       read_be32(pending_.data() + QOI_OFFSET_HEIGHT) == hub75_p4::HEIGHT &&
                       pending_[QOI_OFFSET_CHANNELS] == QOI_CHANNELS_RGB &&
                       pending_[QOI_OFFSET_COLORSPACE] <= QOI_MAX_COLORSPACE;
    if (!valid) {
      return fail();
    }
    stage_ = Stage::Pixels;
  }

  if (stage_ == Stage::Pixels) {
    if (pending_len_ > 0 && rem > 0) {
      if (!take_pending(p, rem, opcode_size(pending_[0]))) {
        return true;
      }
      if (!decode_op(pending_.data())) {
        return fail();
      }
    }

    while (pixels_written_ < hub75_p4::FRAMEBUFFER_PIXELS && rem > 0) {
      const size_t need = opcode_size(p[0]);
      if (rem < need) {
        std::memcpy(pending_.data(), p, rem);
        pending_len_ = rem;
        return true;
      }
      if (!decode_op(p)) {
        return fail();
      }
      p += need;
      rem -= need;
    }

    if (pixels_written_ == hub75_p4::FRAMEBUFFER_PIXELS) {
      stage_ = Stage::EndMarker;
    }
  }

  if (stage_ == Stage::EndMarker && rem > 0) {
    if (!take_pending(p, rem, QOI_END_BYTES)) {
      return true;
    }
    if (std::memcmp(pending_.data(), QOI_END_MARKER.data(), QOI_END_BYTES) != 0 || rem > 0) {
      return fail();
    }
    stage_ = Stage::Done;
  }

  return true;
}

/// Appends bytes from `[p, p + rem)` into `pending_` until `target` bytes are
/// buffered; resets `pending_len_` and returns true once complete.
bool QoiStreamDecoder::take_pending(const uint8_t *&p, size_t &rem, size_t target) {
  const size_t take = std::min(rem, target - pending_len_);
  std::memcpy(pending_.data() + pending_len_, p, take);
  pending_len_ += take;
  p += take;
  rem -= take;
  if (pending_len_ < target) {
    return false;
  }
  pending_len_ = 0;
  return true;
}

/// Decodes one complete QOI opcode (1-5 bytes) at `op`, updating `prev_`,
/// `index_`, and `dst_`; returns false only if a `QOI_OP_RUN` overflows the Framebuffer.
bool QoiStreamDecoder::decode_op(const uint8_t *op) {
  const uint8_t b0 = op[0];
  if (b0 == QOI_OP_RGB) {
    prev_.r = op[1];
    prev_.g = op[2];
    prev_.b = op[3];
  } else if (b0 == QOI_OP_RGBA) {
    prev_.r = op[1];
    prev_.g = op[2];
    prev_.b = op[3];
    prev_.a = op[4];
  } else {
    switch (b0 & QOI_OP_MASK) {
      case QOI_OP_INDEX:
        prev_ = index_[b0 & 0x3FU];
        dst_[pixels_written_++] = hub75_p4::pack_rgb(prev_.r, prev_.g, prev_.b);
        return true;

      case QOI_OP_DIFF:
        prev_.r = static_cast<uint8_t>(prev_.r + ((b0 >> 4) & 0x03U) - 2U);
        prev_.g = static_cast<uint8_t>(prev_.g + ((b0 >> 2) & 0x03U) - 2U);
        prev_.b = static_cast<uint8_t>(prev_.b + (b0 & 0x03U) - 2U);
        break;

      case QOI_OP_LUMA: {
        const int dg = static_cast<int>(b0 & 0x3FU) - 32;
        const int dr_dg = static_cast<int>((op[1] >> 4) & 0x0FU) - 8;
        const int db_dg = static_cast<int>(op[1] & 0x0FU) - 8;
        prev_.r = static_cast<uint8_t>(static_cast<int>(prev_.r) + dg + dr_dg);
        prev_.g = static_cast<uint8_t>(static_cast<int>(prev_.g) + dg);
        prev_.b = static_cast<uint8_t>(static_cast<int>(prev_.b) + dg + db_dg);
        break;
      }

      case QOI_OP_RUN: {
        const size_t run = static_cast<size_t>(b0 & 0x3FU) + 1U;
        if (pixels_written_ + run > hub75_p4::FRAMEBUFFER_PIXELS) {
          return false;
        }
        index_[hash(prev_)] = prev_;
        std::fill_n(dst_ + pixels_written_, run, hub75_p4::pack_rgb(prev_.r, prev_.g, prev_.b));
        pixels_written_ += run;
        return true;
      }
    }
  }

  index_[hash(prev_)] = prev_;
  dst_[pixels_written_++] = hub75_p4::pack_rgb(prev_.r, prev_.g, prev_.b);
  return true;
}

bool QoiStreamDecoder::fail() {
  stage_ = Stage::Error;
  return false;
}

uint8_t QoiStreamDecoder::hash(Pixel px) {
  return static_cast<uint8_t>((px.r * 3U + px.g * 5U + px.b * 7U + px.a * 11U) & 63U);
}

size_t QoiStreamDecoder::opcode_size(uint8_t tag) {
  if (tag == QOI_OP_RGB) {
    return 4;
  }
  if (tag == QOI_OP_RGBA) {
    return 5;
  }
  return ((tag & QOI_OP_MASK) == QOI_OP_LUMA) ? 2 : 1;
}

namespace {

uint32_t read_be32(const uint8_t *p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

}  // namespace

}  // namespace display_app
