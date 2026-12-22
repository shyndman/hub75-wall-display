# Matrix Display

A 512×64 LED matrix wall made of four 128×64 HUB75 panels chained right-to-left and driven by an ESP32-P4.

## Language

**Framebuffer**:
A full 512×64 pixel image buffer held in internal SRAM, either the front buffer currently being scanned out or the back buffer being drawn.
_Avoid_: Canvas, screen buffer, DRAM buffer

**Row-Pair**:
One HUB75 scan address (`0..31`) that drives two 512-pixel scanlines separated by 32 rows simultaneously.
_Avoid_: Row, scanline, line

**Bit Plane**:
One of the eight Binary Code Modulation slices (`0..7`) within a **Row-Pair** that control LED on-time for each color bit.
_Avoid_: Plane, BCM slice, color bit

**Scanout Slot**:
A single **Row-Pair**'s packed hardware bitstream across all eight **Bit Planes**, stored in DMA-capable internal SRAM inside the circular scanout ring.
_Avoid_: DMA buffer, row buffer, ring entry

**OE Window**:
The leading-blank, active OE-low, and trailing-blank padding durations for one **Bit Plane** that control brightness and Binary Code Modulation weight.
_Avoid_: Duty cycle, padding window, hold window

**Underrun**:
A scanout miss where AXI-GDMA laps Core 1 and re-emits or reads a **Scanout Slot** before Core 1 finishes packing the next **Row-Pair** into it.
_Avoid_: Stall, drop, slip

**Scene**:
A standalone visual program (such as `scene/fluid`) that generates 512×64 frames and streams them to the display.
_Avoid_: Animation, shader, renderer, producer
