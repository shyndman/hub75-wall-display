# Defer Lower-Half Framebuffer Swap by One Refresh

When swapping **Framebuffers** at **Row-Pair** 0, Core 1 switches the upper half (`y = 0..31`) to the new **Framebuffer** immediately while continuing to pack the lower half (`y = 32..63`) from the previous **Framebuffer** for one ~10.24 ms refresh (~97.7 Hz), and holds `present()` until that overlap refresh finishes. Because HUB75 1/32 scan drives `y = r` and `y = r + 32` simultaneously, `y = 32` (**Row-Pair** 0) otherwise lights up ~10 ms before its neighbor `y = 31` (**Row-Pair** 31), causing horizontally moving graphics to shear at the midline with the lower half visibly leading the upper half under eye tracking.

## Considered Options

- **Simultaneous swap of both halves**: Simple and keeps `present()` under one refresh (~10.2 ms), but leaves a ~10 ms temporal discontinuity at `y = 31 / 32` that makes moving vertical edges visibly step forward on the lower half.
- **Third buffer / 64 KB lower-half copy**: Avoids blocking `present()` for the extra refresh, at the cost of 64–128 KB of internal SRAM or an extra per-frame memory copy.

## Consequences

- Converts the dual 0→10 ms sawtooth scan into a continuous ~20 ms top-to-bottom progression across `y = 0..63`, eliminating the midline break under motion with zero extra SRAM.
- `present()` now blocks for 1–2 refreshes (~10.2–20.5 ms) so Core 0 cannot overwrite the previous **Framebuffer** while Core 1 is still packing its lower half; at 30 FPS (~33.3 ms) this remains within budget, and caps sustained frame rate at ~48 FPS unless a third buffer is added.
- During the single 10.24 ms overlap refresh per swap, the upper half displays frame `N` while the lower half displays frame `N - 1` (aligned under eye tracking, but visible as a split if captured on a fast camera shutter).
