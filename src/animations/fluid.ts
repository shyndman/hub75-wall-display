import { HEIGHT, WIDTH, type Animation } from "../animation";

// Port of ~/dev/scratch/esp32-fluid-sim/gemini: Jos Stam "stable fluids" with three
// additive RGB ink fields sharing one velocity field. The grid carries a one-cell
// wall border around the visible panel.
const NX = WIDTH + 2;
const NY = HEIGHT + 2;
const CELLS = NX * NY;
/** Cells per unit length; square cells, so both axes share it. */
const S = HEIGHT;

const STEP_HZ = 60;
const DT = 0.1;
const VISCOSITY = 0.00001;
const DIFFUSION = 0;
const FADE = 0.998;
const SOLVER_ITERATIONS = 4;
// Every puff is a burst that blows outward in every direction.
const PUFF_DENSITY = 375;
const PUFF_SPEED = 12;
const MIN_STEPS_BETWEEN_PUFFS = 90;
const MAX_STEPS_BETWEEN_PUFFS = 240;
// Pre-filled before the first frame so the panel opens full of ink.
const WARMUP_PUFFS = 8;
const WARMUP_STEPS = 60;

const PUFF_COLORS: readonly (readonly [number, number, number])[] = [
  [255, 80, 0], // orange
  [0, 200, 255], // cyan
  [255, 0, 150], // magenta
  [255, 255, 0], // yellow
  [0, 255, 80], // lime
];

/** b: 0 = scalar, 1 = horizontal velocity (reflects off side walls), 2 = vertical velocity. */
function setBounds(b: number, x: Float32Array) {
  const bottom = (NY - 1) * NX;
  for (let i = 1; i < NX - 1; i++) {
    x[i] = b === 2 ? -x[i + NX] : x[i + NX];
    x[bottom + i] = b === 2 ? -x[bottom + i - NX] : x[bottom + i - NX];
  }

  for (let j = 1; j < NY - 1; j++) {
    const row = j * NX;
    x[row] = b === 1 ? -x[row + 1] : x[row + 1];
    x[row + NX - 1] = b === 1 ? -x[row + NX - 2] : x[row + NX - 2];
  }

  x[0] = 0.5 * (x[1] + x[NX]);
  x[NX - 1] = 0.5 * (x[NX - 2] + x[2 * NX - 1]);
  x[bottom] = 0.5 * (x[bottom + 1] + x[bottom - NX]);
  x[bottom + NX - 1] = 0.5 * (x[bottom + NX - 2] + x[bottom - 1]);
}

function linSolve(b: number, x: Float32Array, x0: Float32Array, a: number, c: number) {
  const cRecip = 1 / c;
  for (let k = 0; k < SOLVER_ITERATIONS; k++) {
    for (let j = 1; j < NY - 1; j++) {
      for (let idx = j * NX + 1, end = j * NX + NX - 1; idx < end; idx++) {
        x[idx] = (x0[idx] + a * (x[idx + 1] + x[idx - 1] + x[idx + NX] + x[idx - NX])) * cRecip;
      }
    }
    setBounds(b, x);
  }
}

function diffuse(b: number, x: Float32Array, x0: Float32Array, diff: number, dt: number) {
  const a = dt * diff * S * S;
  if (a === 0) {
    x.set(x0);
    setBounds(b, x);
    return;
  }
  linSolve(b, x, x0, a, 1 + 4 * a);
}

function advect(b: number, d: Float32Array, d0: Float32Array, u: Float32Array, v: Float32Array, dt: number) {
  const dt0 = dt * S;
  for (let j = 1; j < NY - 1; j++) {
    for (let i = 1; i < NX - 1; i++) {
      const idx = j * NX + i;
      let x = i - dt0 * u[idx];
      let y = j - dt0 * v[idx];

      if (x < 0.5) x = 0.5;
      else if (x > NX - 1.5) x = NX - 1.5;
      if (y < 0.5) y = 0.5;
      else if (y > NY - 1.5) y = NY - 1.5;

      const i0 = Math.floor(x);
      const j0 = Math.floor(y);
      const s1 = x - i0;
      const s0 = 1 - s1;
      const t1 = y - j0;
      const t0 = 1 - t1;

      const k = j0 * NX + i0;
      d[idx] = s0 * (t0 * d0[k] + t1 * d0[k + NX]) + s1 * (t0 * d0[k + 1] + t1 * d0[k + NX + 1]);
    }
  }
  setBounds(b, d);
}

/** Makes (u, v) divergence-free; p and div are scratch. */
function project(u: Float32Array, v: Float32Array, p: Float32Array, div: Float32Array) {
  const h = 1 / S;
  for (let j = 1; j < NY - 1; j++) {
    for (let idx = j * NX + 1, end = j * NX + NX - 1; idx < end; idx++) {
      div[idx] = -0.5 * h * (u[idx + 1] - u[idx - 1] + v[idx + NX] - v[idx - NX]);
      p[idx] = 0;
    }
  }

  setBounds(0, div);
  setBounds(0, p);
  linSolve(0, p, div, 1, 4);

  for (let j = 1; j < NY - 1; j++) {
    for (let idx = j * NX + 1, end = j * NX + NX - 1; idx < end; idx++) {
      u[idx] -= (0.5 * (p[idx + 1] - p[idx - 1])) / h;
      v[idx] -= (0.5 * (p[idx + NX] - p[idx - NX])) / h;
    }
  }
  setBounds(1, u);
  setBounds(2, v);
}

function addSource(x: Float32Array, s: Float32Array, dt: number) {
  for (let i = 0; i < CELLS; i++) x[i] += dt * s[i];
}

const fluid: Animation = {
  name: "Fluid",
  create(ctx) {
    const field = () => new Float32Array(CELLS);
    // The *0 arrays hold this step's injected sources, then serve as solver scratch.
    const u = field(), v = field(), u0 = field(), v0 = field();
    const ink = [field(), field(), field()];
    const ink0 = [field(), field(), field()];

    const image = ctx.createImageData(WIDTH, HEIGHT);
    const px = image.data;
    for (let i = 3; i < px.length; i += 4) px[i] = 255;

    let pending = 0; // seconds not yet simulated
    let untilPuff = 0; // steps until the next puff

    function addPuff() {
      const radius = Math.floor(5 + Math.random() * 3);
      const cx = 1 + Math.floor(WIDTH / 2 + (Math.random() - 0.5) * WIDTH * 0.8);
      const cy = 1 + Math.floor(HEIGHT / 2 + (Math.random() - 0.5) * HEIGHT * 0.8);
      const color = PUFF_COLORS[Math.floor(Math.random() * PUFF_COLORS.length)];

      for (let dy = -radius; dy <= radius; dy++) {
        for (let dx = -radius; dx <= radius; dx++) {
          const dist = Math.hypot(dx, dy);
          if (dist > radius) continue;

          const x = cx + dx;
          const y = cy + dy;
          if (x < 1 || x > NX - 2 || y < 1 || y > NY - 2) continue;

          const idx = y * NX + x;
          const falloff = (1 - dist / radius) * PUFF_DENSITY;
          for (let c = 0; c < 3; c++) ink0[c][idx] += (color[c] * falloff) / 255;
          if (dist === 0) continue;
          u0[idx] += (dx / dist) * PUFF_SPEED * falloff * 0.1;
          v0[idx] += (dy / dist) * PUFF_SPEED * falloff * 0.1;
        }
      }
    }

    function step() {
      if (--untilPuff <= 0) {
        addPuff();
        untilPuff =
          MIN_STEPS_BETWEEN_PUFFS + Math.random() * (MAX_STEPS_BETWEEN_PUFFS - MIN_STEPS_BETWEEN_PUFFS);
      }

      addSource(u, u0, DT);
      addSource(v, v0, DT);
      diffuse(1, u0, u, VISCOSITY, DT);
      diffuse(2, v0, v, VISCOSITY, DT);
      project(u0, v0, u, v);
      advect(1, u, u0, u0, v0, DT);
      advect(2, v, v0, u0, v0, DT);
      project(u, v, u0, v0);

      for (let c = 0; c < 3; c++) {
        const d = ink[c], d0 = ink0[c];
        addSource(d, d0, DT);
        diffuse(0, d0, d, DIFFUSION, DT);
        advect(0, d, d0, u, v, DT);
        for (let i = 0; i < CELLS; i++) d[i] *= FADE;
        d0.fill(0);
      }
      u0.fill(0);
      v0.fill(0);
    }

    for (let i = 0; i < WARMUP_PUFFS; i++) addPuff();
    for (let i = 0; i < WARMUP_STEPS; i++) step();

    return {
      render({ dt }) {
        // Fixed-rate stepping keeps the motion the same on any refresh rate.
        pending = Math.min(pending + dt, 3 / STEP_HZ);
        while (pending >= 1 / STEP_HZ) {
          step();
          pending -= 1 / STEP_HZ;
        }

        const [r, g, b] = ink;
        let o = 0;
        for (let j = 1; j < NY - 1; j++) {
          for (let idx = j * NX + 1, end = j * NX + NX - 1; idx < end; idx++) {
            px[o] = r[idx] * 255;
            px[o + 1] = g[idx] * 255;
            px[o + 2] = b[idx] * 255;
            o += 4;
          }
        }

        ctx.putImageData(image, 0, 0);
      },
    };
  },
};

export default fluid;
