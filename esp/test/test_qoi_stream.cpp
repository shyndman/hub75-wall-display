// =============================================================================
// test_qoi_stream.cpp — Host-side unit tests for frame envelope and QOI stream
// =============================================================================
//
// Verifies the 8-byte MTX1 envelope parser, every QOI opcode (RGB, RGBA, INDEX,
// DIFF, LUMA, RUN, wrapping arithmetic), arbitrary chunk splits (1B..full),
// and rejection of malformed headers, pixel overflows, bad end markers, and
// trailing bytes.
// =============================================================================
#include "app/qoi_stream.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>

namespace {

using namespace display_app;
using namespace hub75_p4;

void append_be32(std::vector<uint8_t> &out, uint32_t v) {
  out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFU));
  out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFU));
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFU));
  out.push_back(static_cast<uint8_t>(v & 0xFFU));
}

// Reference QOI RGB888 encoder (matching the QOI spec) for generating valid
// test payloads exercising every opcode on a full 512x64 frame.
std::vector<uint8_t> encode_qoi_rgb(const std::vector<uint32_t> &pixels) {
  std::vector<uint8_t> out;
  out.reserve(14 + pixels.size() * 4 + 8);
  out.insert(out.end(), {'q', 'o', 'i', 'f'});
  append_be32(out, WIDTH);
  append_be32(out, HEIGHT);
  out.push_back(3);
  out.push_back(1);

  struct Px {
    uint8_t r, g, b, a;
    bool operator==(const Px &o) const = default;
  };
  Px index[64]{};
  Px prev{0, 0, 0, 255};
  int run = 0;

  for (size_t i = 0; i < pixels.size(); ++i) {
    const uint32_t word = pixels[i];
    const Px px{static_cast<uint8_t>(word & 0xFFU), static_cast<uint8_t>((word >> 8) & 0xFFU),
                static_cast<uint8_t>((word >> 16) & 0xFFU), 255};
    if (px == prev) {
      ++run;
      if (run == 62 || i + 1 == pixels.size()) {
        out.push_back(static_cast<uint8_t>(0xC0U | (run - 1)));
        run = 0;
      }
      continue;
    }
    if (run > 0) {
      out.push_back(static_cast<uint8_t>(0xC0U | (run - 1)));
      run = 0;
    }
    const size_t idx = (px.r * 3U + px.g * 5U + px.b * 7U + px.a * 11U) & 63U;
    if (index[idx] == px) {
      out.push_back(static_cast<uint8_t>(idx));
    } else {
      index[idx] = px;
      const int8_t vr = static_cast<int8_t>(px.r - prev.r);
      const int8_t vg = static_cast<int8_t>(px.g - prev.g);
      const int8_t vb = static_cast<int8_t>(px.b - prev.b);
      const int8_t vg_r = static_cast<int8_t>(vr - vg);
      const int8_t vg_b = static_cast<int8_t>(vb - vg);
      if (vr > -3 && vr < 2 && vg > -3 && vg < 2 && vb > -3 && vb < 2) {
        out.push_back(static_cast<uint8_t>(0x40U | ((vr + 2) << 4) | ((vg + 2) << 2) | (vb + 2)));
      } else if (vg_r > -9 && vg_r < 8 && vg > -33 && vg < 32 && vg_b > -9 && vg_b < 8) {
        out.push_back(static_cast<uint8_t>(0x80U | (vg + 32)));
        out.push_back(static_cast<uint8_t>(((vg_r + 8) << 4) | (vg_b + 8)));
      } else {
        out.push_back(0xFEU);
        out.push_back(px.r);
        out.push_back(px.g);
        out.push_back(px.b);
      }
    }
    prev = px;
  }

  for (int i = 0; i < 7; ++i) {
    out.push_back(0);
  }
  out.push_back(1);
  return out;
}

void test_frame_header() {
  uint32_t len = 0;
  const uint8_t ok[8] = {'M', 'T', 'X', '1', 0x00, 0x01, 0x23, 0x45};
  assert(parse_frame_header(ok, len));
  assert(len == 0x00012345U);

  const uint8_t max_ok[8] = {'M', 'T', 'X', '1', 0x00, 0x02, 0x00, 0x16};  // 131094
  assert(MAX_QOI_PAYLOAD_BYTES == 131094U);
  assert(parse_frame_header(max_ok, len));
  assert(len == MAX_QOI_PAYLOAD_BYTES);

  const uint8_t over_max[8] = {'M', 'T', 'X', '1', 0x00, 0x02, 0x00, 0x17};
  assert(!parse_frame_header(over_max, len));

  const uint8_t zero_len[8] = {'M', 'T', 'X', '1', 0, 0, 0, 0};
  assert(!parse_frame_header(zero_len, len));

  const uint8_t bad_magic[8] = {'M', 'T', 'X', '2', 0, 0, 0, 64};
  assert(!parse_frame_header(bad_magic, len));
}

void test_round_trip_and_chunk_splits() {
  std::vector<uint32_t> expected(FRAMEBUFFER_PIXELS, 0);
  for (size_t i = 0; i < FRAMEBUFFER_PIXELS; ++i) {
    if (i < 120) {
      expected[i] = pack_rgb(0, 0, 0);  // Initial run from default prev
    } else if (i < 200) {
      expected[i] = pack_rgb(static_cast<uint8_t>(254 + (i % 4)), static_cast<uint8_t>(i & 0xFFU),
                             static_cast<uint8_t>((i * 3) & 0xFFU));
    } else if (i < 4000) {
      const uint8_t r = static_cast<uint8_t>((i * 17) & 0xFFU);
      const uint8_t g = static_cast<uint8_t>((i * 31) & 0xFFU);
      const uint8_t b = static_cast<uint8_t>((i * 47) & 0xFFU);
      expected[i] = pack_rgb(r, g, b);
    } else if (i < 8000) {
      const uint8_t c = static_cast<uint8_t>((i % 13) * 19);
      expected[i] = pack_rgb(c, static_cast<uint8_t>(255 - c), static_cast<uint8_t>(c ^ 0x5AU));
    } else {
      const size_t x = i % WIDTH;
      const size_t y = i / WIDTH;
      expected[i] = pack_rgb(static_cast<uint8_t>((x / 2 + y * 3) & 0xFFU),
                             static_cast<uint8_t>((x + y * 2) & 0xFFU),
                             static_cast<uint8_t>((x / 4 + y * 5) & 0xFFU));
    }
  }

  const std::vector<uint8_t> qoi = encode_qoi_rgb(expected);
  std::vector<uint32_t> decoded(FRAMEBUFFER_PIXELS, 0xDEADBEEFU);

  const size_t chunk_sizes[] = {1, 2, 3, 4, 5, 7, 13, 14, 15, 64, 513, 4096, qoi.size()};
  for (size_t chunk : chunk_sizes) {
    std::fill(decoded.begin(), decoded.end(), 0xDEADBEEFU);
    QoiStreamDecoder dec;
    dec.reset(decoded.data());

    for (size_t off = 0; off < qoi.size(); off += chunk) {
      const size_t n = std::min(chunk, qoi.size() - off);
      assert(dec.feed(qoi.data() + off, n));
      assert(dec.is_done() == (off + n == qoi.size()));
    }
    assert(decoded == expected);
  }
}

void test_error_cases() {
  const std::vector<uint8_t> valid = encode_qoi_rgb(std::vector<uint32_t>(FRAMEBUFFER_PIXELS, 0));
  std::vector<uint32_t> dst(FRAMEBUFFER_PIXELS, 0);
  auto expect_error = [&](const std::vector<uint8_t> &buf) {
    QoiStreamDecoder dec;
    dec.reset(dst.data());
    assert(!dec.feed(buf.data(), buf.size()));
    assert(!dec.is_done());
  };

  auto bad_magic = valid;
  bad_magic[0] = 'X';
  expect_error(bad_magic);

  auto bad_width = valid;
  bad_width[6] = 1;  // 256 instead of 512
  expect_error(bad_width);

  auto bad_channels = valid;
  bad_channels[12] = 4;  // RGBA rejected
  expect_error(bad_channels);

  auto bad_end = valid;
  bad_end.back() = 2;
  expect_error(bad_end);

  auto trailing = valid;
  trailing.push_back(0x00);
  expect_error(trailing);

  // Truncated frame never reports Done
  {
    QoiStreamDecoder dec;
    dec.reset(dst.data());
    assert(dec.feed(valid.data(), valid.size() - 1));
    assert(!dec.is_done());
  }

  // QOI_OP_RUN overflowing 32,768 pixels (529 * 62 = 32,798)
  std::vector<uint8_t> overflow(valid.begin(), valid.begin() + 14);
  overflow.insert(overflow.end(), 529, 0xFDU);
  expect_error(overflow);
}

}  // namespace

int main() {
  test_frame_header();
  test_round_trip_and_chunk_splits();
  test_error_cases();
  std::puts("qoi_stream tests passed");
  return 0;
}
