import { H, W, cb, cg, cr, rgb } from "./core";

/**
 * Software framebuffer with a depth buffer. Depth is the ground row a pixel
 * belongs to: larger is closer to the camera, so it wins.
 */
export class Frame {
  readonly px = new Uint32Array(W * H);
  readonly z = new Float32Array(W * H);

  begin(ground: Uint32Array) {
    this.px.set(ground);
    this.z.fill(-1);
  }

  plot(x: number, y: number, c: number, z: number) {
    const xi = Math.floor(x);
    const yi = Math.floor(y);
    if (xi < 0 || xi >= W || yi < 0 || yi >= H) return;
    const i = yi * W + xi;
    if (z < this.z[i]) return;
    this.px[i] = c;
    this.z[i] = z;
  }

  /** Alpha blend, depth tested but not written (smoke, glows). */
  blend(x: number, y: number, c: number, a: number, z: number) {
    const xi = Math.floor(x);
    const yi = Math.floor(y);
    if (xi < 0 || xi >= W || yi < 0 || yi >= H || a <= 0) return;
    const i = yi * W + xi;
    if (z < this.z[i] - 0.5) return;
    const d = this.px[i];
    const t = a > 1 ? 1 : a;
    this.px[i] = rgb(cr(d) + (cr(c) - cr(d)) * t, cg(d) + (cg(c) - cg(d)) * t, cb(d) + (cb(c) - cb(d)) * t);
  }

  line(x0: number, y0: number, x1: number, y1: number, c: number, z: number) {
    x0 = Math.round(x0);
    y0 = Math.round(y0);
    x1 = Math.round(x1);
    y1 = Math.round(y1);
    const dx = Math.abs(x1 - x0);
    const dy = -Math.abs(y1 - y0);
    const sx = x0 < x1 ? 1 : -1;
    const sy = y0 < y1 ? 1 : -1;
    let err = dx + dy;
    for (;;) {
      this.plot(x0, y0, c, z);
      if (x0 === x1 && y0 === y1) break;
      const e2 = 2 * err;
      if (e2 >= dy) {
        err += dy;
        x0 += sx;
      }
      if (e2 <= dx) {
        err += dx;
        y0 += sy;
      }
    }
  }

  rect(x: number, y: number, w: number, h: number, c: number, z: number) {
    for (let j = 0; j < h; j++) for (let i = 0; i < w; i++) this.plot(x + i, y + j, c, z);
  }

  /** Soft disc, alpha falling off toward the rim. */
  disc(x: number, y: number, r: number, c: number, a: number, z: number) {
    const ri = Math.ceil(r);
    for (let j = -ri; j <= ri; j++) {
      for (let i = -ri; i <= ri; i++) {
        const d = Math.hypot(i, j) / r;
        if (d < 1) this.blend(x + i, y + j, c, a * (1 - d * d), z);
      }
    }
  }
}
