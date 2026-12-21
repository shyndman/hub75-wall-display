import { H, HORIZON, W, cb, cg, cr, hex, mix, rgb, rnd } from "./core";
import type { Frame } from "./frame";
import type { Terrain } from "./terrain";

export type ParticleKind = "chunk" | "spark" | "fire" | "smoke" | "glow";

/** Position is on the ground plane (x, y) plus height z above it. */
export interface Particle {
  kind: ParticleKind;
  x: number;
  y: number;
  z: number;
  vx: number;
  vy: number;
  vz: number;
  age: number;
  life: number;
  c: number;
  r: number;
  grow: number;
  a: number;
  /** Chunks: leave a mark on the ground when they settle. */
  stamp: boolean;
}

const FIRE_RAMP = [hex("#fffbe0"), hex("#ffe27a"), hex("#ffa23a"), hex("#e5531f"), hex("#8a2a14"), hex("#3a2a24")];

export function fireColour(t: number) {
  const f = Math.min(0.999, t) * (FIRE_RAMP.length - 1);
  const i = Math.floor(f);
  return mix(FIRE_RAMP[i], FIRE_RAMP[i + 1], f - i);
}

export class Particles {
  readonly list: Particle[] = [];

  add(p: Partial<Particle> & Pick<Particle, "kind" | "x" | "y" | "c" | "life">) {
    if (this.list.length > 4000) return;
    this.list.push({ z: 0, vx: 0, vy: 0, vz: 0, age: 0, r: 1, grow: 0, a: 1, stamp: false, ...p });
  }

  update(dt: number, wind: number, terrain: Terrain) {
    const out = this.list;
    let n = 0;
    for (const p of out) {
      p.age += dt;
      if (p.age >= p.life) continue;
      switch (p.kind) {
        case "chunk":
        case "spark":
          p.vz -= 110 * dt;
          p.x += p.vx * dt;
          p.y += p.vy * dt;
          p.z += p.vz * dt;
          if (p.z <= 0) {
            p.z = 0;
            if (p.vz < -14) {
              p.vz = -p.vz * 0.3;
              p.vx *= 0.5;
              p.vy *= 0.5;
            } else {
              if (p.stamp) terrain.speck(p.x, p.y, p.c, 0.55);
              continue;
            }
          }
          break;
        case "fire":
          p.x += (p.vx + wind * 0.3) * dt;
          p.z += p.vz * dt;
          p.vz *= 1 - dt;
          break;
        case "smoke":
          p.x += (p.vx + wind) * dt;
          p.y += p.vy * dt;
          p.z += p.vz * dt;
          p.vz *= 1 - 0.3 * dt;
          p.vx *= 1 - 0.8 * dt;
          p.r += p.grow * dt;
          break;
        case "glow":
          p.x += (p.vx + wind * 0.4) * dt;
          p.z += p.vz * dt;
          break;
      }
      out[n++] = p;
    }
    out.length = n;
  }

  draw(f: Frame, lights: Lights) {
    // Smoke first so flames and sparks read on top.
    for (const p of this.list) {
      if (p.kind !== "smoke") continue;
      const t = p.age / p.life;
      const a = p.a * (t < 0.1 ? t * 10 : 1 - (t - 0.1) / 0.9);
      f.disc(p.x, p.y - p.z, p.r, p.c, a, p.y);
    }
    for (const p of this.list) {
      const sy = p.y - p.z;
      switch (p.kind) {
        case "chunk":
          f.plot(p.x, sy, p.c, p.y);
          break;
        case "spark":
          f.plot(p.x, sy, p.c, p.y + 0.2);
          break;
        case "fire": {
          const c = fireColour(p.age / p.life);
          f.plot(p.x, sy, c, p.y + 0.2);
          if (p.r > 1.2) f.disc(p.x, sy, p.r * (1 - p.age / p.life), c, 0.8, p.y + 0.2);
          break;
        }
        case "glow": {
          const fade = 1 - p.age / p.life;
          f.plot(p.x, sy, p.c, 999);
          f.disc(p.x, sy, 2.5, p.c, 0.5 * fade, 999);
          lights.add(p.x, sy, 90 * fade + 20, p.c, 1.4 * fade);
          break;
        }
      }
    }
  }
}

interface Light {
  x: number;
  y: number;
  r: number;
  R: number;
  G: number;
  B: number;
}

/** Point lights gathered fresh each frame. */
export class Lights {
  list: Light[] = [];
  add(x: number, y: number, r: number, c: number, intensity: number) {
    if (r < 1 || intensity <= 0) return;
    this.list.push({ x, y, r, R: (cr(c) / 255) * intensity, G: (cg(c) / 255) * intensity, B: (cb(c) / 255) * intensity });
  }
}

interface Wave {
  x: number;
  y: number;
  age: number;
  life: number;
  speed: number;
  amp: number;
}

/** Expanding ring that bends the picture, from big explosions. */
export class Shockwaves {
  list: Wave[] = [];
  add(x: number, y: number, power: number) {
    this.list.push({ x, y, age: 0, life: 0.45, speed: 50 + 35 * power, amp: 0.7 + 0.8 * power });
  }
  update(dt: number) {
    this.list = this.list.filter((w) => (w.age += dt) < w.life);
  }
}

/** Ambient light through the day: [time 0..1, r, g, b]. */
const DAY: [number, number, number, number][] = [
  [0.0, 1.0, 1.0, 1.0],
  [0.28, 1.0, 0.98, 0.95],
  [0.38, 1.0, 0.72, 0.55],
  [0.46, 0.45, 0.42, 0.62],
  [0.52, 0.32, 0.35, 0.55],
  [0.8, 0.32, 0.35, 0.55],
  [0.88, 0.62, 0.55, 0.72],
  [0.94, 0.95, 0.85, 0.85],
  [1.0, 1.0, 1.0, 1.0],
];

export function ambientAt(day: number): [number, number, number] {
  const t = day - Math.floor(day);
  for (let i = 1; i < DAY.length; i++) {
    const [t1, r1, g1, b1] = DAY[i];
    const [t0, r0, g0, b0] = DAY[i - 1];
    if (t <= t1) {
      const u = (t - t0) / (t1 - t0);
      return [r0 + (r1 - r0) * u, g0 + (g1 - g0) * u, b0 + (b1 - b0) * u];
    }
  }
  return [1, 1, 1];
}

const lightMap = new Float32Array(W * H * 3);

/** Light the frame, bend it with shockwaves and shake, and write the panel image. */
export function present(
  f: Frame,
  out: Uint32Array,
  ambient: [number, number, number],
  lights: Lights,
  waves: Shockwaves,
  shakeX: number,
  shakeY: number,
) {
  const [ar, ag, ab] = ambient;
  for (let y = 0; y < H; y++) {
    // The sky dims more at night than the snow does.
    const sky = y < HORIZON ? 0.85 : 1;
    for (let x = 0; x < W; x++) {
      const i = (y * W + x) * 3;
      lightMap[i] = ar * sky;
      lightMap[i + 1] = ag * sky;
      lightMap[i + 2] = ab * sky;
    }
  }
  for (const l of lights.list) {
    const y0 = Math.max(0, Math.floor(l.y - l.r * 0.6));
    const y1 = Math.min(H - 1, Math.ceil(l.y + l.r * 0.6));
    const x0 = Math.max(0, Math.floor(l.x - l.r));
    const x1 = Math.min(W - 1, Math.ceil(l.x + l.r));
    for (let y = y0; y <= y1; y++) {
      for (let x = x0; x <= x1; x++) {
        const d = Math.hypot(x - l.x, (y - l.y) * 1.6) / l.r;
        if (d >= 1) continue;
        const k = (1 - d) * (1 - d);
        const i = (y * W + x) * 3;
        lightMap[i] += l.R * k;
        lightMap[i + 1] += l.G * k;
        lightMap[i + 2] += l.B * k;
      }
    }
  }

  const src = f.px;
  for (let y = 0; y < H; y++) {
    for (let x = 0; x < W; x++) {
      let sx = x + shakeX;
      let sy = y + shakeY;
      for (const w of waves.list) {
        const dx = x - w.x;
        const dy = (y - w.y) * 2;
        const d = Math.hypot(dx, dy);
        const ring = w.age * w.speed;
        const off = d - ring;
        if (off > -4 && off < 4 && d > 0.5) {
          const push = Math.sin((off / 4) * Math.PI) * w.amp * (1 - w.age / w.life);
          sx -= (dx / d) * push;
          sy -= (dy / d) * push * 0.5;
        }
      }
      const xi = Math.min(W - 1, Math.max(0, Math.round(sx)));
      const yi = Math.min(H - 1, Math.max(0, Math.round(sy)));
      const c = src[yi * W + xi];
      const i = (y * W + x) * 3;
      out[y * W + x] = rgb(cr(c) * lightMap[i], cg(c) * lightMap[i + 1], cb(c) * lightMap[i + 2]);
    }
  }
}

/** Light falling snow, drawn over everything. */
export class Snowfall {
  private flakes = Array.from({ length: 90 }, () => ({ x: rnd(0, W), y: rnd(0, H), v: rnd(4, 9), ph: rnd(0, 6) }));
  update(dt: number, wind: number) {
    for (const s of this.flakes) {
      s.y += s.v * dt;
      s.x += (wind * 0.8 + Math.sin(s.ph += dt * 1.3) * 2) * dt;
      if (s.y >= H) {
        s.y = -1;
        s.x = rnd(0, W);
      }
      if (s.x < 0) s.x += W;
      if (s.x >= W) s.x -= W;
    }
  }
  draw(f: Frame) {
    const c = hex("#ffffff");
    for (const s of this.flakes) f.blend(s.x, s.y, c, s.v > 7 ? 0.85 : 0.5, 999);
  }
}

