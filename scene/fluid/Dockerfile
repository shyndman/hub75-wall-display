# Multi-stage headless container build for the 512x64 fluid Scene.
#
# Compiles a portable linux/amd64 release binary with `--no-default-features`
# (excluding desktop windowing crates) and intentionally omits `.cargo/config.toml`
# so the image does not bake host-specific `-C target-cpu=native` instructions.
#
# Runtime configuration:
#   docker run -e MATRIX_TARGET=<host[:port]> ghcr.io/shyndman/office-matrix-scene:latest

FROM rust:1-slim-trixie AS builder

WORKDIR /app
COPY Cargo.toml Cargo.lock build.rs ./
COPY assets ./assets
COPY src ./src

RUN cargo build --release --no-default-features --locked

FROM debian:trixie-slim

LABEL org.opencontainers.image.source="https://github.com/shyndman/hub75-wall-display"

COPY --from=builder /app/target/release/fluid /usr/local/bin/fluid

USER nobody
ENTRYPOINT ["/usr/local/bin/fluid"]
