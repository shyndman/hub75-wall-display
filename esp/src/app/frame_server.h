// =============================================================================
// frame_server.h — Single-Scene TCP server with streaming QOI decode on Core 0
// =============================================================================
//
// Owns a dedicated Core 0 FreeRTOS task that accepts one Scene TCP connection
// at a time, closes its listening socket while that Scene is active (so extra
// connections are immediately refused), stream-decodes framed QOI payloads
// directly into `hub75_p4::Driver::back_buffer()`, calls `present()`, and
// blanks the wall on disconnect.
// =============================================================================
#pragma once

#include <cstdint>

#include "app/qoi_stream.h"
#include "hub75_p4/driver.h"

namespace display_app {

/// Core 0 TCP frame receiver feeding a single `hub75_p4::Driver`.
class FrameServer {
 public:
  /// Constructs a server bound to `driver` without starting its background task yet.
  explicit FrameServer(hub75_p4::Driver &driver);

  /// Spawns the Core 0 server task listening on `port`.
  void start(uint16_t port = DEFAULT_FRAME_PORT);

 private:
  void server_loop();
  void serve_client(int client_fd);
  int open_listener() const;

  static constexpr size_t RX_CHUNK_BYTES = 4096;

  hub75_p4::Driver &driver_;
  uint16_t port_{DEFAULT_FRAME_PORT};
  QoiStreamDecoder decoder_{};
  uint8_t rx_buf_[RX_CHUNK_BYTES]{};
};

}  // namespace display_app
