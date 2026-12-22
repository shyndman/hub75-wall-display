// =============================================================================
// frame_server.cpp — Single-Scene lwIP BSD socket server on Core 0
// =============================================================================
//
// Runs independently of ESPHome's `App.loop()` so blocking `recv()` and
// `present()` (10.2-20.5 ms) calls never stall OTA, logging, or Home Assistant
// API traffic. Rejects concurrent Scenes by closing the listening socket while
// a client is connected and re-opening it on disconnect.
// =============================================================================
#include "app/frame_server.h"

#include <algorithm>
#include <cerrno>
#include <cinttypes>
#include <cstring>

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/inet.h>
#include <lwip/sockets.h>

namespace display_app {

namespace {

constexpr const char *TAG = "frame_server";
constexpr uint32_t SERVER_TASK_STACK_BYTES = 4096;
constexpr UBaseType_t SERVER_TASK_PRIORITY = 5;
constexpr BaseType_t SERVER_CORE = 0;

constexpr int RECV_TIMEOUT_SEC = 3;
constexpr int KEEPALIVE_IDLE_SEC = 2;
constexpr int KEEPALIVE_INTERVAL_SEC = 1;
constexpr int KEEPALIVE_COUNT = 2;
constexpr int64_t STATUS_LOG_INTERVAL_US = 10'000'000;
constexpr uint32_t LISTEN_RETRY_DELAY_MS = 500;

struct FrameStats {
  int64_t window_start_us{esp_timer_get_time()};
  uint32_t frames{0};
  uint64_t bytes{0};
  int64_t rx_dec_us{0};
  int64_t present_us{0};

  void record_and_maybe_log(uint32_t payload_len, int64_t rx_us, int64_t pres_us, int64_t now_us, uint32_t underruns);
};

bool recv_exact(int fd, uint8_t *buf, size_t len, int &out_errno);
void configure_client_socket(int fd);

}  // namespace

FrameServer::FrameServer(hub75_p4::Driver &driver) : driver_(driver) {}

void FrameServer::start(uint16_t port) {
  port_ = port;
  auto entry = [](void *arg) { static_cast<FrameServer *>(arg)->server_loop(); };
  if (xTaskCreatePinnedToCore(entry, "frame_server", SERVER_TASK_STACK_BYTES, this, SERVER_TASK_PRIORITY, nullptr,
                              SERVER_CORE) != pdPASS) {
    ESP_LOGE(TAG, "Failed to spawn Core 0 frame_server task");
  }
}

void FrameServer::server_loop() {
  constexpr size_t FB_BYTES = hub75_p4::FRAMEBUFFER_PIXELS * sizeof(uint32_t);
  while (true) {
    const int listen_fd = open_listener();
    if (listen_fd < 0) {
      vTaskDelay(pdMS_TO_TICKS(LISTEN_RETRY_DELAY_MS));
      continue;
    }

    ESP_LOGI(TAG, "Listening for a Scene on TCP :%" PRIu16, port_);
    sockaddr_in peer{};
    socklen_t peer_len = sizeof(peer);
    const int client_fd = lwip_accept(listen_fd, reinterpret_cast<sockaddr *>(&peer), &peer_len);
    // Close listener immediately so any concurrent Scene gets Connection refused.
    lwip_close(listen_fd);

    if (client_fd < 0) {
      ESP_LOGW(TAG, "accept() failed (errno=%d)", errno);
      vTaskDelay(pdMS_TO_TICKS(LISTEN_RETRY_DELAY_MS));
      continue;
    }

    char ip_buf[INET_ADDRSTRLEN]{};
    inet_ntoa_r(peer.sin_addr, ip_buf, sizeof(ip_buf));
    ESP_LOGI(TAG, "Scene connected from %s:%" PRIu16, ip_buf, ntohs(peer.sin_port));

    configure_client_socket(client_fd);
    serve_client(client_fd);

    lwip_close(client_fd);
    std::memset(driver_.back_buffer(), 0, FB_BYTES);
    driver_.present();
    ESP_LOGI(TAG, "Scene disconnected (%s); wall blanked", ip_buf);
  }
}

void FrameServer::serve_client(int client_fd) {
  FrameStats stats{};
  uint8_t hdr[FRAME_HEADER_BYTES]{};

  while (true) {
    int err = 0;
    if (!recv_exact(client_fd, hdr, sizeof(hdr), err)) {
      if (err != 0) {
        ESP_LOGW(TAG, "Header recv ended (errno=%d)", err);
      }
      return;
    }

    uint32_t payload_len = 0;
    if (!parse_frame_header(hdr, payload_len)) {
      ESP_LOGW(TAG, "Invalid frame envelope (magic=%02x %02x %02x %02x)", hdr[0], hdr[1], hdr[2], hdr[3]);
      return;
    }

    const int64_t t_rx_start = esp_timer_get_time();
    decoder_.reset(driver_.back_buffer());

    size_t remaining = payload_len;
    while (remaining > 0) {
      const size_t want = std::min(remaining, sizeof(rx_buf_));
      const ssize_t n = lwip_recv(client_fd, rx_buf_, want, 0);
      if (n <= 0) {
        ESP_LOGW(TAG, "Mid-frame recv ended with %zu B left (errno=%d)", remaining, n == 0 ? 0 : errno);
        return;
      }
      if (!decoder_.feed(rx_buf_, static_cast<size_t>(n))) {
        ESP_LOGW(TAG, "Malformed QOI stream (payload=%" PRIu32 " B)", payload_len);
        return;
      }
      remaining -= static_cast<size_t>(n);
    }

    if (!decoder_.is_done()) {
      ESP_LOGW(TAG, "Incomplete QOI frame (payload=%" PRIu32 " B)", payload_len);
      return;
    }

    const int64_t t_present_start = esp_timer_get_time();
    driver_.present();
    const int64_t t_done = esp_timer_get_time();
    stats.record_and_maybe_log(payload_len, t_present_start - t_rx_start, t_done - t_present_start, t_done,
                               driver_.underrun_count());
  }
}

int FrameServer::open_listener() const {
  const int fd = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
  if (fd < 0) {
    ESP_LOGE(TAG, "socket() failed (errno=%d)", errno);
    return -1;
  }

  const int reuse = 1;
  lwip_setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port_);
  addr.sin_addr.s_addr = htonl(INADDR_ANY);

  if (lwip_bind(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof(addr)) != 0) {
    ESP_LOGE(TAG, "bind(:%" PRIu16 ") failed (errno=%d)", port_, errno);
    lwip_close(fd);
    return -1;
  }
  if (lwip_listen(fd, 1) != 0) {
    ESP_LOGE(TAG, "listen(:%" PRIu16 ") failed (errno=%d)", port_, errno);
    lwip_close(fd);
    return -1;
  }
  return fd;
}

namespace {

void FrameStats::record_and_maybe_log(uint32_t payload_len, int64_t rx_us, int64_t pres_us, int64_t now_us,
                                      uint32_t underruns) {
  ++frames;
  bytes += payload_len;
  rx_dec_us += rx_us;
  present_us += pres_us;

  const int64_t elapsed_us = now_us - window_start_us;
  if (elapsed_us < STATUS_LOG_INTERVAL_US) {
    return;
  }

  const float f = static_cast<float>(frames);
  const float fps = f * 1e6f / static_cast<float>(elapsed_us);
  const float avg_kb = static_cast<float>(bytes) / (f * 1024.0f);
  const float avg_rx_ms = static_cast<float>(rx_dec_us) / (f * 1000.0f);
  const float avg_pres_ms = static_cast<float>(present_us) / (f * 1000.0f);
  ESP_LOGI(TAG, "%.1f fps | qoi=%.1f KB | rx+dec=%.2f ms | present=%.2f ms | underruns=%" PRIu32 " | free_sram=%zu B",
           fps, avg_kb, avg_rx_ms, avg_pres_ms, underruns, heap_caps_get_free_size(MALLOC_CAP_INTERNAL));

  window_start_us = now_us;
  frames = 0;
  bytes = 0;
  rx_dec_us = 0;
  present_us = 0;
}

/// Loops `lwip_recv()` until `len` bytes have been read; on EOF sets `out_errno`
/// to 0, on socket error/timeout sets it to `errno`, and returns false.
bool recv_exact(int fd, uint8_t *buf, size_t len, int &out_errno) {
  size_t got = 0;
  while (got < len) {
    const ssize_t n = lwip_recv(fd, buf + got, len - got, 0);
    if (n > 0) {
      got += static_cast<size_t>(n);
      continue;
    }
    out_errno = (n == 0) ? 0 : errno;
    return false;
  }
  return true;
}

void configure_client_socket(int fd) {
  const timeval rcv_timeout{.tv_sec = RECV_TIMEOUT_SEC, .tv_usec = 0};
  lwip_setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &rcv_timeout, sizeof(rcv_timeout));

  const int one = 1;
  lwip_setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof(one));
  lwip_setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &KEEPALIVE_IDLE_SEC, sizeof(KEEPALIVE_IDLE_SEC));
  lwip_setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &KEEPALIVE_INTERVAL_SEC, sizeof(KEEPALIVE_INTERVAL_SEC));
  lwip_setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &KEEPALIVE_COUNT, sizeof(KEEPALIVE_COUNT));
}

}  // namespace

}  // namespace display_app
