//! SIMD-accelerated 2D Jos Stam "stable fluids" solver for the 512×64 display.
//!
//! Ports the simulation from `prototyping/src/animations/fluid.ts` into a
//! cache-resident `f32` grid with a one-cell wall border (`514×66`) and three
//! additive RGB ink fields sharing one velocity field. The solver runs at 60 Hz
//! (`STEPS_PER_FRAME = 2` per 30 fps output frame) using 8-wide `wide::f32x8`
//! SIMD operations and Red-Black Gauss-Seidel relaxation for visual parity with
//! the TypeScript reference.

use std::f32::consts::TAU;

use wide::f32x8;

/// Visible panel width in pixels.
pub const WIDTH: usize = 512;

/// Visible panel height in pixels.
pub const HEIGHT: usize = 64;

/// Byte length of one packed 3-channel RGB888 frame (`WIDTH * HEIGHT * 3`).
pub const RGB_LEN: usize = WIDTH * HEIGHT * 3;

/// Simulation steps executed per 30 fps output frame (60 Hz sim / 30 fps).
pub const STEPS_PER_FRAME: usize = 2;

const NX: usize = WIDTH + 2;
const NY: usize = HEIGHT + 2;
const CELLS: usize = NX * NY;
/// Cells per unit length; square cells, so both axes share this scale.
const GRID_SCALE: f32 = HEIGHT as f32;

const DT: f32 = 0.1;
const VISCOSITY: f32 = 0.00001;
const FADE: f32 = 0.997;
const SOLVER_ITERATIONS: usize = 4;

const PUFF_DENSITY: f32 = 375.0;
const PUFF_SPEED: f32 = 12.0;
const PUFF_MIN_RADIUS: f32 = 5.0;
const PUFF_RADIUS_SPAN: f32 = 3.0;
const PUFF_SPAWN_SPAN: f32 = 0.8;
const PUFF_VELOCITY_SCALE: f32 = 0.1;
const PUFF_SWIRL: f32 = 0.35;
const PUFF_ARMS: f32 = 5.0;
const PUFF_LOBE_MIN: f32 = 0.25;
const MIN_STEPS_BETWEEN_PUFFS: f32 = 48.0; // 0.8 s at 60 Hz
const MAX_STEPS_BETWEEN_PUFFS: f32 = 240.0; // 4.0 s at 60 Hz
const PUFF_JITTER: f32 = 0.2;
const TEMPO_MAX_VEL: f32 = 0.0012;
const TEMPO_MAX_ACCEL: f32 = 1.8e-6;
const TEMPO_MIN_PHASE_STEPS: u32 = 480; // 8 s
const TEMPO_MAX_PHASE_STEPS: u32 = 1500; // 25 s
const WARMUP_PUFFS: usize = 8;
const WARMUP_STEPS: usize = 60;

const PUFF_COLORS: [[f32; 3]; 5] = [
    [255.0, 80.0, 0.0],   // orange
    [0.0, 200.0, 255.0],  // cyan
    [255.0, 0.0, 150.0],  // magenta
    [255.0, 255.0, 0.0],  // yellow
    [0.0, 255.0, 80.0],   // lime
];

const MASK_ALL: f32 = f32::from_bits(u32::MAX);
const MASK_EVEN: f32x8 = f32x8::from_array([
    MASK_ALL, 0.0, MASK_ALL, 0.0, MASK_ALL, 0.0, MASK_ALL, 0.0,
]);
const MASK_ODD: f32x8 = f32x8::from_array([
    0.0, MASK_ALL, 0.0, MASK_ALL, 0.0, MASK_ALL, 0.0, MASK_ALL,
]);
const LANE_OFFSETS: f32x8 = f32x8::from_array([0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0]);

#[derive(Copy, Clone, PartialEq, Eq)]
enum Bound {
    Scalar,
    Horizontal,
    Vertical,
}

/// Bilinear gather indices and interpolation weights for 8 backtraced cells.
struct Backtrace {
    ks: [usize; 8],
    s0: f32x8,
    s1: f32x8,
    t0: f32x8,
    t1: f32x8,
}

/// Stateful 2D fluid simulation owning the velocity, scratch, and RGB ink grids.
pub struct FluidSim {
    u: Box<[f32; CELLS]>,
    v: Box<[f32; CELLS]>,
    u0: Box<[f32; CELLS]>,
    v0: Box<[f32; CELLS]>,
    ink: [Box<[f32; CELLS]>; 3],
    ink0: [Box<[f32; CELLS]>; 3],
    until_puff: f32,
    swirl_sign: f32,
    tempo: f32,
    tempo_vel: f32,
    tempo_accel: f32,
    tempo_phase_steps: u32,
    rng: fastrand::Rng,
}

impl FluidSim {
    /// Creates a seeded fluid simulation and pre-warms it so the first frame
    /// opens with swirling ink already filling the display.
    pub fn new(seed: u64) -> Self {
        let mut rng = fastrand::Rng::with_seed(seed);
        let swirl_sign = if rng.bool() { 1.0 } else { -1.0 };
        let tempo = rng.f32();
        let mut sim = Self {
            u: zero_field(),
            v: zero_field(),
            u0: zero_field(),
            v0: zero_field(),
            ink: [zero_field(), zero_field(), zero_field()],
            ink0: [zero_field(), zero_field(), zero_field()],
            until_puff: 0.0,
            swirl_sign,
            tempo,
            tempo_vel: 0.0,
            tempo_accel: 0.0,
            tempo_phase_steps: 0,
            rng,
        };
        sim.reroll_tempo_accel();
        for _ in 0..WARMUP_PUFFS {
            sim.add_puff();
        }
        for _ in 0..WARMUP_STEPS {
            sim.step();
        }
        sim
    }

    /// Advances the velocity and RGB ink fields by one 60 Hz simulation step.
    pub fn step(&mut self) {
        self.advance_tempo();

        self.until_puff -= 1.0;
        if self.until_puff <= 0.0 {
            self.add_puff();
            let base = MAX_STEPS_BETWEEN_PUFFS
                * (MIN_STEPS_BETWEEN_PUFFS / MAX_STEPS_BETWEEN_PUFFS).powf(self.tempo);
            let jitter = 1.0 + (self.rng.f32() * 2.0 - 1.0) * PUFF_JITTER;
            self.until_puff = base * jitter;
        }

        add_source(&mut self.u, &self.u0);
        add_source(&mut self.v, &self.v0);
        diffuse(Bound::Horizontal, &mut self.u0, &self.u);
        diffuse(Bound::Vertical, &mut self.v0, &self.v);
        project(&mut self.u0, &mut self.v0, &mut self.u, &mut self.v);
        advect(Bound::Horizontal, &mut self.u, &self.u0, &self.u0, &self.v0);
        advect(Bound::Vertical, &mut self.v, &self.v0, &self.u0, &self.v0);
        project(&mut self.u, &mut self.v, &mut self.u0, &mut self.v0);

        // DIFFUSION == 0: add source into ink, copy into ink0 + set_bounds, then
        // advect & fade all 3 channels in one fused pass.
        for c in 0..3 {
            add_source(&mut self.ink[c], &self.ink0[c]);
            self.ink0[c].copy_from_slice(&*self.ink[c]);
            set_bounds(Bound::Scalar, &mut self.ink0[c]);
        }
        advect_and_fade_ink(&mut self.ink, &self.ink0, &self.u, &self.v);

        for channel in &mut self.ink0 {
            channel.fill(0.0);
        }
        self.u0.fill(0.0);
        self.v0.fill(0.0);
    }

    /// Packs the interior 512×64 ink fields into `out` as clamped RGB888 bytes.
    pub fn render_rgb(&self, out: &mut [u8]) {
        assert_eq!(out.len(), RGB_LEN);
        let max_rgb = f32x8::splat(255.0);
        let zero = f32x8::splat(0.0);

        let mut o = 0;
        for j in 1..NY - 1 {
            let row = j * NX;
            let mut idx = row + 1;
            let end = row + NX - 1;
            while idx < end {
                let r = (load8(&*self.ink[0], idx) * max_rgb)
                    .max(zero)
                    .min(max_rgb)
                    .round()
                    .to_array();
                let g = (load8(&*self.ink[1], idx) * max_rgb)
                    .max(zero)
                    .min(max_rgb)
                    .round()
                    .to_array();
                let b = (load8(&*self.ink[2], idx) * max_rgb)
                    .max(zero)
                    .min(max_rgb)
                    .round()
                    .to_array();
                for lane in 0..8 {
                    out[o] = r[lane] as u8;
                    out[o + 1] = g[lane] as u8;
                    out[o + 2] = b[lane] as u8;
                    o += 3;
                }
                idx += 8;
            }
        }
    }

    /// Updates the puff-rate tempo using asymmetric random-walk acceleration.
    fn advance_tempo(&mut self) {
        if self.tempo_phase_steps == 0 {
            self.reroll_tempo_accel();
        }
        self.tempo_phase_steps -= 1;

        self.tempo_vel = (self.tempo_vel + self.tempo_accel).clamp(-TEMPO_MAX_VEL, TEMPO_MAX_VEL);
        self.tempo += self.tempo_vel;

        if self.tempo <= 0.0 {
            self.tempo = 0.0;
            self.tempo_vel = 0.0;
            self.reroll_tempo_accel();
        } else if self.tempo >= 1.0 {
            self.tempo = 1.0;
            self.tempo_vel = 0.0;
            self.reroll_tempo_accel();
        }
    }

    fn reroll_tempo_accel(&mut self) {
        let dir = if self.tempo < 0.15 {
            1.0
        } else if self.tempo > 0.85 {
            -1.0
        } else if self.rng.bool() {
            1.0
        } else {
            -1.0
        };
        let mag = (0.3 + self.rng.f32() * 0.7) * TEMPO_MAX_ACCEL;
        self.tempo_accel = dir * mag;
        self.tempo_phase_steps = self.rng.u32(TEMPO_MIN_PHASE_STEPS..=TEMPO_MAX_PHASE_STEPS);
    }

    fn add_puff(&mut self) {
        let radius = (PUFF_MIN_RADIUS + self.rng.f32() * PUFF_RADIUS_SPAN).floor() as isize;
        let cx = 1
            + (WIDTH as f32 * 0.5 + (self.rng.f32() - 0.5) * WIDTH as f32 * PUFF_SPAWN_SPAN)
                .floor() as isize;
        let cy = 1
            + (HEIGHT as f32 * 0.5 + (self.rng.f32() - 0.5) * HEIGHT as f32 * PUFF_SPAWN_SPAN)
                .floor() as isize;
        let color = PUFF_COLORS[self.rng.usize(..PUFF_COLORS.len())];
        let phase = self.rng.f32() * TAU;
        let radius_f = radius as f32;

        for dy in -radius..=radius {
            let y = cy + dy;
            if y < 1 || y > (NY as isize - 2) {
                continue;
            }
            for dx in -radius..=radius {
                let x = cx + dx;
                if x < 1 || x > (NX as isize - 2) {
                    continue;
                }
                let dist = (dx as f32).hypot(dy as f32);
                if dist > radius_f {
                    continue;
                }

                let idx = (y as usize) * NX + (x as usize);
                let falloff = (1.0 - dist / radius_f) * PUFF_DENSITY;
                for c in 0..3 {
                    self.ink0[c][idx] += (color[c] * falloff) / 255.0;
                }
                if dist == 0.0 {
                    continue;
                }
                let nx = dx as f32 / dist;
                let ny = dy as f32 / dist;
                let angle = (dy as f32).atan2(dx as f32);
                let lobe = PUFF_LOBE_MIN
                    + (1.0 - PUFF_LOBE_MIN) * (0.5 + 0.5 * (PUFF_ARMS * angle + phase).cos());
                let speed = PUFF_SPEED * falloff * PUFF_VELOCITY_SCALE * lobe;
                let swirl = self.swirl_sign * PUFF_SWIRL;
                self.u0[idx] += (nx - ny * swirl) * speed;
                self.v0[idx] += (ny + nx * swirl) * speed;
            }
        }
    }
}

fn diffuse(b: Bound, x: &mut [f32; CELLS], x0: &[f32; CELLS]) {
    let a = DT * VISCOSITY * GRID_SCALE * GRID_SCALE;
    lin_solve(b, x, x0, a, 1.0 + 4.0 * a);
}

/// Enforces incompressibility on `(u, v)` by solving for pressure `p` from
/// velocity divergence `div` and subtracting its gradient.
fn project(
    u: &mut [f32; CELLS],
    v: &mut [f32; CELLS],
    p: &mut [f32; CELLS],
    div: &mut [f32; CELLS],
) {
    let h = 1.0 / GRID_SCALE;
    let neg_half_h = f32x8::splat(-0.5 * h);
    let half_inv_h = f32x8::splat(0.5 / h);
    let zero = f32x8::splat(0.0);

    for j in 1..NY - 1 {
        let row = j * NX;
        let mut idx = row + 1;
        let end = row + NX - 1;
        while idx < end {
            let d = neg_half_h
                * (load8(u, idx + 1) - load8(u, idx - 1) + load8(v, idx + NX) - load8(v, idx - NX));
            store8(div, idx, d);
            store8(p, idx, zero);
            idx += 8;
        }
    }

    set_bounds(Bound::Scalar, div);
    set_bounds(Bound::Scalar, p);
    lin_solve(Bound::Scalar, p, div, 1.0, 4.0);

    for j in 1..NY - 1 {
        let row = j * NX;
        let mut idx = row + 1;
        let end = row + NX - 1;
        while idx < end {
            let nu = load8(u, idx) - half_inv_h * (load8(p, idx + 1) - load8(p, idx - 1));
            let nv = load8(v, idx) - half_inv_h * (load8(p, idx + NX) - load8(p, idx - NX));
            store8(u, idx, nu);
            store8(v, idx, nv);
            idx += 8;
        }
    }

    set_bounds(Bound::Horizontal, u);
    set_bounds(Bound::Vertical, v);
}

fn advect(
    b: Bound,
    d: &mut [f32; CELLS],
    d0: &[f32; CELLS],
    u: &[f32; CELLS],
    v: &[f32; CELLS],
) {
    let dt0 = f32x8::splat(DT * GRID_SCALE);
    for j in 1..NY - 1 {
        let row = j * NX;
        let j_f = j as f32;
        let mut i = 1;
        while i < NX - 1 {
            let idx = row + i;
            let bt = backtrace(i as f32, j_f, load8(u, idx), load8(v, idx), dt0);
            store8(d, idx, bilinear_gather(d0, &bt));
            i += 8;
        }
    }
    set_bounds(b, d);
}

/// Fused 3-channel ink advection + fade: computes the velocity backtrace once per
/// 8 cells and applies it to R, G, and B together.
fn advect_and_fade_ink(
    ink: &mut [Box<[f32; CELLS]>; 3],
    ink0: &[Box<[f32; CELLS]>; 3],
    u: &[f32; CELLS],
    v: &[f32; CELLS],
) {
    let dt0 = f32x8::splat(DT * GRID_SCALE);
    let vfade = f32x8::splat(FADE);

    for j in 1..NY - 1 {
        let row = j * NX;
        let j_f = j as f32;
        let mut i = 1;
        while i < NX - 1 {
            let idx = row + i;
            let bt = backtrace(i as f32, j_f, load8(u, idx), load8(v, idx), dt0);
            for c in 0..3 {
                let val = bilinear_gather(&ink0[c], &bt) * vfade;
                store8(&mut *ink[c], idx, val);
            }
            i += 8;
        }
    }
    for channel in ink.iter_mut() {
        set_bounds(Bound::Scalar, channel);
    }
}

/// Red-Black Gauss-Seidel linear solver vectorized 8 cells at a time.
/// Within any 8-cell interior slice starting at odd column `i`, even lanes share
/// one checkerboard parity and odd lanes share the other, so a single SIMD blend
/// updates all matching-parity cells without reading modified neighbors.
fn lin_solve(b: Bound, x: &mut [f32; CELLS], x0: &[f32; CELLS], a: f32, c: f32) {
    let va = f32x8::splat(a);
    let vc_recip = f32x8::splat(1.0 / c);
    // Staging the current row avoids partial store-to-load forwarding stalls
    // when iteration k+1 loads `idx - 1` overlapping iteration k's 32-byte store.
    let mut row_buf = [0.0f32; NX];

    for _ in 0..SOLVER_ITERATIONS {
        for parity in 0..2 {
            for j in 1..NY - 1 {
                let row = j * NX;
                row_buf.copy_from_slice(&x[row..row + NX]);
                // Lane 0 is column i = 1, so its checkerboard parity is (1 + j) & 1.
                let mask = if ((1 + j) & 1) == parity {
                    MASK_EVEN
                } else {
                    MASK_ODD
                };
                let mut i = 1;
                while i < NX - 1 {
                    let idx = row + i;
                    let cur = load8(&row_buf, i);
                    let sum = load8(&row_buf, i - 1)
                        + load8(&row_buf, i + 1)
                        + load8(x, idx - NX)
                        + load8(x, idx + NX);
                    let updated = (load8(x0, idx) + va * sum) * vc_recip;
                    store8(x, idx, mask.select(updated, cur));
                    i += 8;
                }
            }
            set_bounds(b, x);
        }
    }
}

/// Mirrors interior edge cells into the one-cell wall border, negating normal
/// velocity components on reflecting walls.
fn set_bounds(b: Bound, x: &mut [f32; CELLS]) {
    let bottom = (NY - 1) * NX;
    let flip_v = b == Bound::Vertical;
    let flip_h = b == Bound::Horizontal;

    for i in 1..NX - 1 {
        let top_src = x[i + NX];
        let bot_src = x[bottom + i - NX];
        x[i] = if flip_v { -top_src } else { top_src };
        x[bottom + i] = if flip_v { -bot_src } else { bot_src };
    }

    for j in 1..NY - 1 {
        let row = j * NX;
        let left_src = x[row + 1];
        let right_src = x[row + NX - 2];
        x[row] = if flip_h { -left_src } else { left_src };
        x[row + NX - 1] = if flip_h { -right_src } else { right_src };
    }

    x[0] = 0.5 * (x[1] + x[NX]);
    x[NX - 1] = 0.5 * (x[NX - 2] + x[2 * NX - 1]);
    x[bottom] = 0.5 * (x[bottom + 1] + x[bottom - NX]);
    x[bottom + NX - 1] = 0.5 * (x[bottom + NX - 2] + x[bottom - 1]);
}

fn add_source(x: &mut [f32; CELLS], s: &[f32; CELLS]) {
    for (dst, &src) in x.iter_mut().zip(s) {
        *dst += DT * src;
    }
}

/// Traces 8 cell centers backward along `(u, v)` by `dt0` and computes their
/// clamped bilinear sample indices and fractional weights.
#[inline(always)]
fn backtrace(i_base: f32, j_f: f32, u_vec: f32x8, v_vec: f32x8, dt0: f32x8) -> Backtrace {
    let min_c = f32x8::splat(0.5);
    let max_x = f32x8::splat(NX as f32 - 1.5);
    let max_y = f32x8::splat(NY as f32 - 1.5);
    let one = f32x8::splat(1.0);

    let x = (f32x8::splat(i_base) + LANE_OFFSETS - dt0 * u_vec)
        .max(min_c)
        .min(max_x);
    let y = (f32x8::splat(j_f) - dt0 * v_vec).max(min_c).min(max_y);

    let i0 = x.floor();
    let j0 = y.floor();
    let s1 = x - i0;
    let s0 = one - s1;
    let t1 = y - j0;
    let t0 = one - t1;

    let i0_arr = i0.to_array();
    let j0_arr = j0.to_array();
    let mut ks = [0usize; 8];
    for lane in 0..8 {
        ks[lane] = (j0_arr[lane] as usize) * NX + (i0_arr[lane] as usize);
    }

    Backtrace { ks, s0, s1, t0, t1 }
}

#[inline(always)]
fn bilinear_gather(src: &[f32; CELLS], bt: &Backtrace) -> f32x8 {
    let ks = &bt.ks;
    let d00 = f32x8::from_array([
        src[ks[0]], src[ks[1]], src[ks[2]], src[ks[3]],
        src[ks[4]], src[ks[5]], src[ks[6]], src[ks[7]],
    ]);
    let d10 = f32x8::from_array([
        src[ks[0] + 1], src[ks[1] + 1], src[ks[2] + 1], src[ks[3] + 1],
        src[ks[4] + 1], src[ks[5] + 1], src[ks[6] + 1], src[ks[7] + 1],
    ]);
    let d01 = f32x8::from_array([
        src[ks[0] + NX], src[ks[1] + NX], src[ks[2] + NX], src[ks[3] + NX],
        src[ks[4] + NX], src[ks[5] + NX], src[ks[6] + NX], src[ks[7] + NX],
    ]);
    let d11 = f32x8::from_array([
        src[ks[0] + NX + 1], src[ks[1] + NX + 1], src[ks[2] + NX + 1], src[ks[3] + NX + 1],
        src[ks[4] + NX + 1], src[ks[5] + NX + 1], src[ks[6] + NX + 1], src[ks[7] + NX + 1],
    ]);

    bt.s0 * (bt.t0 * d00 + bt.t1 * d01) + bt.s1 * (bt.t0 * d10 + bt.t1 * d11)
}

#[inline(always)]
fn load8(slice: &[f32], idx: usize) -> f32x8 {
    let arr: [f32; 8] = slice[idx..idx + 8].try_into().unwrap();
    f32x8::from_array(arr)
}

#[inline(always)]
fn store8(slice: &mut [f32], idx: usize, v: f32x8) {
    slice[idx..idx + 8].copy_from_slice(&v.to_array());
}

fn zero_field() -> Box<[f32; CELLS]> {
    vec![0.0f32; CELLS].into_boxed_slice().try_into().unwrap()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn finite_non_black_over_many_steps() {
        let mut sim = FluidSim::new(42);
        for _ in 0..120 {
            sim.step();
        }
        let mut rgb = vec![0u8; RGB_LEN];
        sim.render_rgb(&mut rgb);

        assert!(rgb.iter().any(|&v| v > 0), "expected visible ink");
        assert!(sim.u.iter().all(|v| v.is_finite()));
        assert!(sim.v.iter().all(|v| v.is_finite()));
        for channel in &sim.ink {
            assert!(channel.iter().all(|v| v.is_finite()));
        }
    }

    #[test]
    fn deterministic_for_same_seed() {
        let mut a = FluidSim::new(12345);
        let mut b = FluidSim::new(12345);
        for _ in 0..10 {
            a.step();
            b.step();
        }
        let mut rgb_a = vec![0u8; RGB_LEN];
        let mut rgb_b = vec![0u8; RGB_LEN];
        a.render_rgb(&mut rgb_a);
        b.render_rgb(&mut rgb_b);
        assert_eq!(rgb_a, rgb_b);
    }
}
