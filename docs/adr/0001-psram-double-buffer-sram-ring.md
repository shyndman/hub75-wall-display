# Stream Row-Pairs from PSRAM Framebuffers Through an Internal-SRAM Ring

We store two 512×64 `RGBX8888` **Framebuffers** (256 KB total) in external PSRAM and stream **Row-Pairs** through a 2-slot ping-pong ring of **Scanout Slots** (~16.6 KB) in internal SRAM packed continuously by Core 1, rather than keeping full pre-packed DMA bitstreams in internal SRAM. A single full-frame 8-bit BCM bitstream takes ~270 KB of internal SRAM, making SRAM double-buffering (~540 KB) impossible within the ESP32-P4's ~461 KB boot SRAM and forcing in-place mutations that tear and peg Core 0 for ~57 ms per frame.

## Considered Options

- **Static single-buffered SRAM DMA (`esp-hub75`)**: 0% CPU during static frames, but consumes ~270 KB of internal SRAM, tears on motion, and costs ~57 ms/frame on Core 0 due to per-pixel coordinate transforms and uncached bit-plane read-modify-writes.
- **Direct PSRAM DMA**: Eliminates Core 1 packing, but 32 MHz 16-bit PARLIO TX (~64 MB/s) risks PSRAM bus contention and FIFO underruns when Wi-Fi, Ethernet, or Core 0 image decoding hit PSRAM.

## Consequences

- Frees ~253 KB of internal SRAM and drops Core 0 frame submission to an atomic pointer swap at **Row-Pair** 0 (blocking at most one ~10.2 ms refresh period at 32 MHz / ~98 Hz).
- Spends ~15–30% of Core 1 continuously packing **Row-Pairs** in 180°-rotated 4×1 wire order, leaving ~70–85% of Core 1 and ~95%+ of Core 0 free for networking and decoding.
- Starts at 2 **Scanout Slots** (strict ping-pong) with a self-looping circular AXI-GDMA ring and an atomic underrun counter so we only increase ring depth if real stalls appear.
