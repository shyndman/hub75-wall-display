//! Framed TCP transport for streaming QOI frames to the ESP32-P4 display.

use std::io::Write;
use std::net::{TcpStream, ToSocketAddrs};
use std::time::{Duration, Instant};

pub const DEFAULT_PORT: u16 = 7755;
pub const FRAME_MAGIC: [u8; 4] = *b"MTX1";
pub const FRAME_HEADER_BYTES: usize = 8;

const IO_TIMEOUT: Duration = Duration::from_secs(3);
const RECONNECT_DELAY: Duration = Duration::from_secs(1);

/// Appends the default port when `<host>` omits `:<port>`.
pub fn parse_target_addr(raw: &str) -> Result<String, String> {
    if raw.is_empty() {
        return Err("--target must not be empty".to_string());
    }
    if raw.ends_with(']') || !raw.contains(':') {
        Ok(format!("{raw}:{DEFAULT_PORT}"))
    } else {
        Ok(raw.to_string())
    }
}

/// Writes the 8-byte `MTX1` + big-endian `u32` length envelope into `buf[..8]`.
pub fn write_frame_header(buf: &mut [u8], payload_len: usize) {
    let len = u32::try_from(payload_len).expect("QOI payload length fits in u32");
    buf[..4].copy_from_slice(&FRAME_MAGIC);
    buf[4..8].copy_from_slice(&len.to_be_bytes());
}

/// Single-connection TCP client with `TCP_NODELAY`, 3 s timeouts, and 1 s auto-reconnect.
pub struct FrameSender {
    target: String,
    stream: Option<TcpStream>,
    next_retry: Instant,
    logged_waiting: bool,
}

impl FrameSender {
    pub fn new(target: String) -> Self {
        Self {
            target,
            stream: None,
            next_retry: Instant::now(),
            logged_waiting: false,
        }
    }

    pub fn ensure_connected(&mut self) -> bool {
        if self.stream.is_some() {
            return true;
        }
        if Instant::now() < self.next_retry {
            return false;
        }

        match connect_target(&self.target) {
            Ok(stream) => {
                println!("connected to {}", self.target);
                self.stream = Some(stream);
                self.logged_waiting = false;
                true
            }
            Err(err) => {
                if !self.logged_waiting {
                    eprintln!(
                        "waiting for {} ({err}); retrying every 1s...",
                        self.target
                    );
                    self.logged_waiting = true;
                }
                self.next_retry = Instant::now() + RECONNECT_DELAY;
                false
            }
        }
    }

    /// Sends one already-framed buffer (`[MTX1][be32 len][qoi]`). Returns true if sent.
    pub fn send_frame(&mut self, framed_bytes: &[u8]) -> bool {
        if !self.ensure_connected() {
            return false;
        }
        let stream = self.stream.as_mut().expect("connected above");
        match stream.write_all(framed_bytes) {
            Ok(()) => true,
            Err(err) => {
                eprintln!(
                    "disconnected from {} ({err}); retrying in 1s...",
                    self.target
                );
                self.stream = None;
                self.logged_waiting = true;
                self.next_retry = Instant::now() + RECONNECT_DELAY;
                false
            }
        }
    }

    pub fn next_retry(&self) -> Instant {
        self.next_retry
    }
}

fn connect_target(target: &str) -> std::io::Result<TcpStream> {
    let mut last_err = None;
    for addr in target.to_socket_addrs()? {
        match TcpStream::connect_timeout(&addr, IO_TIMEOUT) {
            Ok(stream) => {
                stream.set_nodelay(true)?;
                stream.set_write_timeout(Some(IO_TIMEOUT))?;
                return Ok(stream);
            }
            Err(err) => last_err = Some(err),
        }
    }
    Err(last_err.unwrap_or_else(|| {
        std::io::Error::new(
            std::io::ErrorKind::AddrNotAvailable,
            format!("no socket addresses resolved for {target}"),
        )
    }))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Read;
    use std::net::TcpListener;

    #[test]
    fn parse_target_defaults_and_ports() {
        assert_eq!(
            parse_target_addr("192.168.85.19").unwrap(),
            "192.168.85.19:7755"
        );
        assert_eq!(
            parse_target_addr("192.168.85.19:9000").unwrap(),
            "192.168.85.19:9000"
        );
        assert_eq!(
            parse_target_addr("office_matrix.local").unwrap(),
            "office_matrix.local:7755"
        );
        assert_eq!(parse_target_addr("[::1]").unwrap(), "[::1]:7755");
        assert!(parse_target_addr("").is_err());
    }

    #[test]
    fn tcp_send_and_reconnect() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap().to_string();

        let mut sender = FrameSender::new(addr);
        let mut payload = vec![0u8; FRAME_HEADER_BYTES + 4];
        write_frame_header(&mut payload, 4);
        payload[FRAME_HEADER_BYTES..].copy_from_slice(b"qoif");

        assert!(sender.send_frame(&payload));
        let (mut server_conn, _) = listener.accept().unwrap();
        let mut got = vec![0u8; payload.len()];
        server_conn.read_exact(&mut got).unwrap();
        assert_eq!(got, payload);
        assert_eq!(&got[..4], b"MTX1");
        assert_eq!(u32::from_be_bytes(got[4..8].try_into().unwrap()), 4);

        drop(server_conn);
        let mut disconnected = false;
        for _ in 0..64 {
            if !sender.send_frame(&payload) {
                disconnected = true;
                break;
            }
            std::thread::sleep(Duration::from_millis(5));
        }
        assert!(disconnected);

        sender.next_retry = Instant::now();
        assert!(sender.send_frame(&payload));
        let (mut server_conn2, _) = listener.accept().unwrap();
        let mut got2 = vec![0u8; payload.len()];
        server_conn2.read_exact(&mut got2).unwrap();
        assert_eq!(got2, payload);
    }
}
