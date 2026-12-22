# Stream Row-Pairs from Internal-SRAM Framebuffers Through a 2-Slot Ring

We store two 512×64 `RGBX8888` **Framebuffers** (256 KB total) in internal SRAM and stream **Row-Pairs** through a 2-slot circular ring of **Scanout Slots** (~18 KB) packed continuously by Core 1, rather than keeping full pre-packed DMA bitstreams in internal SRAM or placing the **Framebuffers** in external PSRAM. A single full-frame 8-bit BCM bitstream takes ~270 KB (making SRAM double-buffering at ~540 KB impossible within the ESP32-P4's ~461 KB boot SRAM), while raw RGBX8888 **Framebuffers** plus a 2-slot ring fit in ~274 KB of internal SRAM and avoid PSRAM stalls at 32 MHz.

## Considered Options

- **PSRAM double-buffered Framebuffers + 2-slot SRAM ring** (dropped): Kept ~256 KB of internal SRAM free, but reading **Framebuffers** from external PSRAM at 32 MHz with 2 **Scanout Slots** caused scanout **Underruns**; moving both **Framebuffers** into internal SRAM avoids those PSRAM stalls.
- **Static single-buffered SRAM DMA (`esp-hub75`)**: 0% CPU during static frames, but consumes ~270 KB of internal SRAM, tears on motion, and costs ~57 ms/frame on Core 0 due to per-pixel coordinate transforms and uncached bit-plane read-modify-writes.
- **Direct PSRAM DMA**: Eliminates Core 1 packing, but 32 MHz 16-bit PARLIO TX (~64 MB/s) risks PSRAM bus contention and FIFO underruns when Wi-Fi, Ethernet, or Core 0 decoding hits PSRAM.

## Consequences

- Consumes ~274 KB of internal SRAM (~256 KB for both **Framebuffers** plus ~18 KB for 2 **Scanout Slots**), leaving roughly ~187 KB of internal SRAM for networking, TLS, and application heaps.
- Core 1 packs **Row-Pairs** in 1:1 right-to-left chain order (no 180° rotation) within the ~320 µs **Row-Pair** budget at 32 MHz (~97.7 Hz).
