//! SIMD-accelerated 2D Jos Stam "stable fluids" solver for the 512×64 display.
//!
//! Runs a cache-resident `f32` grid with a one-cell wall border (`514×66`) and
//! three additive RGB ink fields sharing one velocity field at 60 Hz
//! (`STEPS_PER_FRAME = 2` per 30 fps output frame) using 8-wide `wide::f32x8`
//! SIMD operations and Red-Black Gauss-Seidel relaxation.
//!
//! Supports elapsed-step weighted puff colour selection (including targeted
//! `add_puff_at`) and interior obstacles (via `crate::obstacle::ObstacleField`)
//! that block flow on fully covered pixels, push/pull along smooth curve normals,
//! clamp solid-crossing ink rays with fluid-only bilinear normalization,
//! attenuate clamped RGB output across partially covered antialiased edges, and
//! support `ExitEffect::{Pull, Release}` on clear.

use wide::f32x8;

pub use crate::obstacle::ExitEffect;
use crate::obstacle::ObstacleField;
use crate::puff::PuffEmitter;

/// Visible panel width in pixels.
pub const WIDTH: usize = 512;

/// Visible panel height in pixels.
pub const HEIGHT: usize = 64;

/// Byte length of one packed 3-channel RGB888 frame (`WIDTH * HEIGHT * 3`).
pub const RGB_LEN: usize = WIDTH * HEIGHT * 3;

/// Simulation steps executed per 30 fps output frame (60 Hz sim / 30 fps).
pub const STEPS_PER_FRAME: usize = 2;

/// Grid width including the 1-cell left and right wall borders (`WIDTH + 2`).
pub(crate) const NX: usize = WIDTH + 2;
/// Grid height including the 1-cell top and bottom wall borders (`HEIGHT + 2`).
pub(crate) const NY: usize = HEIGHT + 2;
/// Total grid cells including the wall border (`NX * NY`).
pub(crate) const CELLS: usize = NX * NY;
/// Cells per unit length; square cells, so both axes share this scale.
const GRID_SCALE: f32 = HEIGHT as f32;

const DT: f32 = 0.1;
const VISCOSITY: f32 = 0.00001;
const FADE: f32 = 0.997;
const SOLVER_ITERATIONS: usize = 4;

const WARMUP_PUFFS: usize = 8;
const WARMUP_STEPS: usize = 60;

const MASK_ALL: f32 = f32::from_bits(u32::MAX);
const MASK_EVEN: f32x8 =
    f32x8::from_array([MASK_ALL, 0.0, MASK_ALL, 0.0, MASK_ALL, 0.0, MASK_ALL, 0.0]);
const MASK_ODD: f32x8 =
    f32x8::from_array([0.0, MASK_ALL, 0.0, MASK_ALL, 0.0, MASK_ALL, 0.0, MASK_ALL]);
const LANE_OFFSETS: f32x8 = f32x8::from_array([0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0]);

#[derive(Copy, Clone, PartialEq, Eq)]
enum Bound {
    Scalar,
    Horizontal,
    Vertical,
}

/// Bilinear gather indices, interpolation weights, and wall-hit validity mask for 8 cells.
struct Backtrace {
    ks: [usize; 8],
    s0: f32x8,
    s1: f32x8,
    t0: f32x8,
    t1: f32x8,
    valid: f32x8,
}

/// Stateful 2D fluid simulation owning the velocity, scratch, and RGB ink grids.
pub struct FluidSim {
    u: Box<[f32; CELLS]>,
    v: Box<[f32; CELLS]>,
    u0: Box<[f32; CELLS]>,
    v0: Box<[f32; CELLS]>,
    ink: [Box<[f32; CELLS]>; 3],
    ink0: [Box<[f32; CELLS]>; 3],
    obstacle: ObstacleField,
    puffs: PuffEmitter,
}

impl FluidSim {
    /// Creates a seeded fluid simulation and pre-warms it so the first frame
    /// opens with swirling ink already filling the display.
    pub fn new(seed: u64) -> Self {
        let mut sim = Self {
            u: zero_field(),
            v: zero_field(),
            u0: zero_field(),
            v0: zero_field(),
            ink: [zero_field(), zero_field(), zero_field()],
            ink0: [zero_field(), zero_field(), zero_field()],
            obstacle: ObstacleField::new(),
            puffs: PuffEmitter::new(seed),
        };
        for _ in 0..WARMUP_PUFFS {
            sim.puffs
                .emit_puff(&mut sim.u0, &mut sim.v0, &mut sim.ink0, &sim.obstacle);
        }
        for _ in 0..WARMUP_STEPS {
            sim.step();
        }
        sim
    }

    /// Spawns a single swirling coloured puff centered at display pixel `(x, y)`.
    pub fn add_puff_at(&mut self, x: usize, y: usize) {
        assert!(
            x < WIDTH && y < HEIGHT,
            "puff coordinate ({x}, {y}) out of bounds"
        );
        let cx = (x + 1) as isize;
        let cy = (y + 1) as isize;
        self.puffs.emit_puff_at(
            cx,
            cy,
            &mut self.u0,
            &mut self.v0,
            &mut self.ink0,
            &self.obstacle,
        );
    }

    /// Installs a 512×64 obstacle coverage mask (`0.0..=1.0`), deriving smooth
    /// push/pull normals from a blurred copy of the continuous coverage.
    #[cfg(test)]
    pub fn set_obstacle(&mut self, coverage: &[f32; WIDTH * HEIGHT]) {
        self.obstacle
            .set_mask(coverage, None, &mut self.u, &mut self.v, &mut self.ink);
    }

    /// Installs a 512×64 `TextMask` obstacle, using its precomputed vector-curve
    /// outward normals when available and falling back to the blurred coverage gradient.
    pub fn set_obstacle_mask(&mut self, mask: &crate::text::TextMask) {
        self.obstacle.set_mask(
            &mask.coverage,
            mask.normals(),
            &mut self.u,
            &mut self.v,
            &mut self.ink,
        );
    }

    /// Removes the current rigid obstacle using `exit` (`Pull` or `Release`).
    pub fn clear_obstacle(&mut self, exit: ExitEffect) {
        self.obstacle.clear(exit);
    }

    /// Advances the velocity and RGB ink fields by one 60 Hz simulation step.
    pub fn step(&mut self) {
        self.puffs
            .step(&mut self.u0, &mut self.v0, &mut self.ink0, &self.obstacle);

        let half_div = 0.5 * self.obstacle.apply_impulse_step(&mut self.u0, &mut self.v0);
        let fluid = &self.obstacle.fluid_mask;

        add_source_masked(&mut self.u, &self.u0, fluid);
        add_source_masked(&mut self.v, &self.v0, fluid);
        diffuse(Bound::Horizontal, &mut self.u0, &self.u, fluid);
        diffuse(Bound::Vertical, &mut self.v0, &self.v, fluid);
        project(
            &mut self.u0,
            &mut self.v0,
            &mut self.u,
            &mut self.v,
            &self.obstacle,
            half_div,
        );
        advect(
            Bound::Horizontal,
            &mut self.u,
            &self.u0,
            &self.u0,
            &self.v0,
            &self.obstacle,
        );
        advect(
            Bound::Vertical,
            &mut self.v,
            &self.v0,
            &self.u0,
            &self.v0,
            &self.obstacle,
        );
        project(
            &mut self.u,
            &mut self.v,
            &mut self.u0,
            &mut self.v0,
            &self.obstacle,
            half_div,
        );

        // DIFFUSION == 0: add source into ink, copy into ink0 + set_bounds, then
        // advect & fade all 3 channels in one fused pass.
        for c in 0..3 {
            add_source_masked(&mut self.ink[c], &self.ink0[c], fluid);
            self.ink0[c].copy_from_slice(&*self.ink[c]);
            set_bounds(Bound::Scalar, &mut self.ink0[c]);
        }
        advect_and_fade_ink(&mut self.ink, &self.ink0, &self.u, &self.v, &self.obstacle);

        for channel in &mut self.ink0 {
            channel.fill(0.0);
        }
        self.u0.fill(0.0);
        self.v0.fill(0.0);
    }

    /// Packs the interior 512×64 ink fields into `out` as clamped RGB888 bytes,
    /// attenuating partially covered obstacle edge pixels by `1.0 - coverage`.
    pub fn render_rgb(&self, out: &mut [u8]) {
        assert_eq!(out.len(), RGB_LEN);
        let max_rgb = f32x8::splat(255.0);
        let zero = f32x8::splat(0.0);
        let open: &[f32] = &*self.obstacle.render_open;

        let mut o = 0;
        for j in 1..NY - 1 {
            let row = j * NX;
            let mut idx = row + 1;
            let end = row + NX - 1;
            while idx < end {
                let open_v = load8(open, idx);
                let r = ((load8(&*self.ink[0], idx) * max_rgb).max(zero).min(max_rgb) * open_v)
                    .round()
                    .to_array();
                let g = ((load8(&*self.ink[1], idx) * max_rgb).max(zero).min(max_rgb) * open_v)
                    .round()
                    .to_array();
                let b = ((load8(&*self.ink[2], idx) * max_rgb).max(zero).min(max_rgb) * open_v)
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
}

fn diffuse(b: Bound, x: &mut [f32; CELLS], x0: &[f32; CELLS], fluid_mask: &[f32; CELLS]) {
    let a = DT * VISCOSITY * GRID_SCALE * GRID_SCALE;
    lin_solve(b, x, x0, a, 1.0 / (1.0 + 4.0 * a), fluid_mask);
}

/// Enforces incompressibility on `(u, v)` by solving for pressure `p` from
/// velocity divergence `div` and subtracting its gradient, honoring interior
/// rigid obstacles with zero-flux Neumann boundary conditions.
fn project(
    u: &mut [f32; CELLS],
    v: &mut [f32; CELLS],
    p: &mut [f32; CELLS],
    div: &mut [f32; CELLS],
    obstacle: &ObstacleField,
    div_scale: f32,
) {
    let neg_half_h = f32x8::splat(-0.5 / GRID_SCALE);
    let half_inv_h = f32x8::splat(0.5 * GRID_SCALE);
    let vdiv_scale = f32x8::splat(div_scale);
    let (zero, one) = (f32x8::splat(0.0), f32x8::splat(1.0));
    let (fluid, impulse_div): (&[f32], &[f32]) = (&*obstacle.fluid_mask, &*obstacle.impulse_div);

    for j in 1..NY - 1 {
        let (mut idx, end) = (j * NX + 1, j * NX + NX - 1);
        while idx < end {
            let mut d = neg_half_h
                * (load8(u, idx + 1) - load8(u, idx - 1) + load8(v, idx + NX) - load8(v, idx - NX));
            if div_scale != 0.0 {
                d += load8(impulse_div, idx) * vdiv_scale;
            }
            store8(div, idx, d * load8(fluid, idx));
            store8(p, idx, zero);
            idx += 8;
        }
    }

    set_bounds(Bound::Scalar, div);
    set_bounds(Bound::Scalar, p);
    lin_solve(
        Bound::Scalar,
        p,
        div,
        1.0,
        1.0,
        &obstacle.inv_fluid_neighbors,
    );

    for j in 1..NY - 1 {
        let (mut idx, end) = (j * NX + 1, j * NX + NX - 1);
        while idx < end {
            let fluid_c = load8(fluid, idx);
            let p_c = load8(p, idx);
            // Solid neighbors hold p = 0; substituting p_c enforces dp/dn = 0 at obstacle faces.
            let p_r = load8(p, idx + 1) + (one - load8(fluid, idx + 1)) * p_c;
            let p_l = load8(p, idx - 1) + (one - load8(fluid, idx - 1)) * p_c;
            let p_d = load8(p, idx + NX) + (one - load8(fluid, idx + NX)) * p_c;
            let p_u = load8(p, idx - NX) + (one - load8(fluid, idx - NX)) * p_c;
            let nu = (load8(u, idx) - half_inv_h * (p_r - p_l)) * fluid_c;
            let nv = (load8(v, idx) - half_inv_h * (p_d - p_u)) * fluid_c;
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
    obstacle: &ObstacleField,
) {
    let dt0 = f32x8::splat(DT * GRID_SCALE);
    let fluid: &[f32] = &*obstacle.fluid_mask;
    for j in 1..NY - 1 {
        let row = j * NX;
        let j_f = j as f32;
        let mut i = 1;
        while i < NX - 1 {
            let idx = row + i;
            let bt = backtrace::<false>(i as f32, j_f, load8(u, idx), load8(v, idx), dt0, obstacle);
            store8(
                d,
                idx,
                bilinear_gather(d0, &bt) * bt.valid * load8(fluid, idx),
            );
            i += 8;
        }
    }
    set_bounds(b, d);
}

/// Fused 3-channel ink advection + fade: computes the velocity backtrace once per
/// 8 cells and applies it to R, G, and B together. When rigid obstacles are active,
/// rays clamp to the fluid side of walls and bilinear weights normalize over fluid
/// corners only so fluid pushing away from curved edges never pulls black void out
/// of adjacent solid cells.
fn advect_and_fade_ink(
    ink: &mut [Box<[f32; CELLS]>; 3],
    ink0: &[Box<[f32; CELLS]>; 3],
    u: &[f32; CELLS],
    v: &[f32; CELLS],
    obstacle: &ObstacleField,
) {
    let dt0 = f32x8::splat(DT * GRID_SCALE);
    let vfade = f32x8::splat(FADE);

    if obstacle.has_solid {
        advect_ink_masked(ink, ink0, u, v, obstacle, dt0, vfade);
    } else {
        for j in 1..NY - 1 {
            let row = j * NX;
            let j_f = j as f32;
            let mut i = 1;
            while i < NX - 1 {
                let idx = row + i;
                let bt =
                    backtrace::<true>(i as f32, j_f, load8(u, idx), load8(v, idx), dt0, obstacle);
                for c in 0..3 {
                    store8(&mut *ink[c], idx, bilinear_gather(&ink0[c], &bt) * vfade);
                }
                i += 8;
            }
        }
    }

    for channel in ink.iter_mut() {
        set_bounds(Bound::Scalar, channel);
    }
}

/// Minimum fluid-corner bilinear weight sum before falling back to the cell's own ink.
const MIN_BILINEAR_WEIGHT: f32 = 1e-4;

/// Masked 3-channel ink advection used when rigid obstacles are active: clamps
/// backtrace rays to the fluid side of walls and normalizes bilinear weights over
/// fluid corners only so fluid pushing away from edges never pulls black void out
/// of adjacent solid cells.
fn advect_ink_masked(
    ink: &mut [Box<[f32; CELLS]>; 3],
    ink0: &[Box<[f32; CELLS]>; 3],
    u: &[f32; CELLS],
    v: &[f32; CELLS],
    obstacle: &ObstacleField,
    dt0: f32x8,
    vfade: f32x8,
) {
    let fluid: &[f32] = &*obstacle.fluid_mask;
    let eps = f32x8::splat(MIN_BILINEAR_WEIGHT);
    let one = f32x8::splat(1.0);

    for j in 1..NY - 1 {
        let row = j * NX;
        let j_f = j as f32;
        let mut i = 1;
        while i < NX - 1 {
            let idx = row + i;
            let bt = backtrace::<true>(i as f32, j_f, load8(u, idx), load8(v, idx), dt0, obstacle);
            let (f00, f10, f01, f11) = gather_corners(&obstacle.fluid_mask, &bt.ks);
            let (w00, w10) = (bt.s0 * bt.t0 * f00, bt.s1 * bt.t0 * f10);
            let (w01, w11) = (bt.s0 * bt.t1 * f01, bt.s1 * bt.t1 * f11);
            let wsum = w00 + w10 + w01 + w11;
            let has_w = wsum.simd_gt(eps);
            let inv_w = one / has_w.select(wsum, one);
            let fade_mask = vfade * load8(fluid, idx);

            for c in 0..3 {
                let (d00, d10, d01, d11) = gather_corners(&ink0[c], &bt.ks);
                let sample = (w00 * d00 + w10 * d10 + w01 * d01 + w11 * d11) * inv_w;
                let val = has_w.select(sample, load8(&*ink0[c], idx)) * fade_mask;
                store8(&mut *ink[c], idx, val);
            }
            i += 8;
        }
    }
}

/// Red-Black Gauss-Seidel linear solver vectorized 8 cells at a time.
/// `cell_scale` holds `fluid_mask` for diffusion (no-slip zero on solids) or
/// `inv_fluid_neighbors` for pressure relaxation (Neumann zero-flux on solids).
fn lin_solve(
    b: Bound,
    x: &mut [f32; CELLS],
    x0: &[f32; CELLS],
    a: f32,
    inv_c: f32,
    cell_scale: &[f32; CELLS],
) {
    let va = f32x8::splat(a);
    let vinv_c = f32x8::splat(inv_c);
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
                    let updated = (load8(x0, idx) + va * sum) * vinv_c * load8(cell_scale, idx);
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

fn add_source_masked(x: &mut [f32; CELLS], s: &[f32; CELLS], fluid_mask: &[f32; CELLS]) {
    for ((dst, &src), &mask) in x.iter_mut().zip(s).zip(fluid_mask) {
        *dst = (*dst + DT * src) * mask;
    }
}

/// Traces 8 cell centers backward along `(u, v)` by `dt0` and computes their
/// bilinear sample indices, weights, and obstacle wall handling (`CLAMP_INK = true`
/// clamps rays to the fluid side; `false` zeroes `valid` on solid wall hits).
#[inline(always)]
fn backtrace<const CLAMP_INK: bool>(
    i_base: f32,
    j_f: f32,
    u_vec: f32x8,
    v_vec: f32x8,
    dt0: f32x8,
    obstacle: &ObstacleField,
) -> Backtrace {
    let min_c = f32x8::splat(0.5);
    let max_x = f32x8::splat(NX as f32 - 1.5);
    let max_y = f32x8::splat(NY as f32 - 1.5);
    let one = f32x8::splat(1.0);

    let mut x = (f32x8::splat(i_base) + LANE_OFFSETS - dt0 * u_vec)
        .max(min_c)
        .min(max_x);
    let mut y = (f32x8::splat(j_f) - dt0 * v_vec).max(min_c).min(max_y);

    let valid = if obstacle.has_solid {
        let (cx, cy, v) = obstacle.march_backtrace::<CLAMP_INK>(i_base, j_f, x, y);
        x = cx;
        y = cy;
        v
    } else {
        one
    };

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

    Backtrace {
        ks,
        s0,
        s1,
        t0,
        t1,
        valid,
    }
}

#[inline(always)]
fn gather_corners(src: &[f32; CELLS], ks: &[usize; 8]) -> (f32x8, f32x8, f32x8, f32x8) {
    let d00 = f32x8::from_array([
        src[ks[0]], src[ks[1]], src[ks[2]], src[ks[3]], src[ks[4]], src[ks[5]], src[ks[6]],
        src[ks[7]],
    ]);
    let d10 = f32x8::from_array([
        src[ks[0] + 1],
        src[ks[1] + 1],
        src[ks[2] + 1],
        src[ks[3] + 1],
        src[ks[4] + 1],
        src[ks[5] + 1],
        src[ks[6] + 1],
        src[ks[7] + 1],
    ]);
    let d01 = f32x8::from_array([
        src[ks[0] + NX],
        src[ks[1] + NX],
        src[ks[2] + NX],
        src[ks[3] + NX],
        src[ks[4] + NX],
        src[ks[5] + NX],
        src[ks[6] + NX],
        src[ks[7] + NX],
    ]);
    let d11 = f32x8::from_array([
        src[ks[0] + NX + 1],
        src[ks[1] + NX + 1],
        src[ks[2] + NX + 1],
        src[ks[3] + NX + 1],
        src[ks[4] + NX + 1],
        src[ks[5] + NX + 1],
        src[ks[6] + NX + 1],
        src[ks[7] + NX + 1],
    ]);
    (d00, d10, d01, d11)
}

#[inline(always)]
fn bilinear_gather(src: &[f32; CELLS], bt: &Backtrace) -> f32x8 {
    let (d00, d10, d01, d11) = gather_corners(src, &bt.ks);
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

/// Allocates a boxed `CELLS`-element grid initialized to `val`.
pub(crate) fn filled_field(val: f32) -> Box<[f32; CELLS]> {
    vec![val; CELLS].into_boxed_slice().try_into().unwrap()
}

/// Allocates a zero-initialized boxed `CELLS`-element grid.
pub(crate) fn zero_field() -> Box<[f32; CELLS]> {
    filled_field(0.0)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn rect_mask(x0: usize, y0: usize, x1: usize, y1: usize) -> Box<[f32; WIDTH * HEIGHT]> {
        let mut mask: Box<[f32; WIDTH * HEIGHT]> = vec![0.0f32; WIDTH * HEIGHT]
            .into_boxed_slice()
            .try_into()
            .unwrap();
        for y in y0..y1 {
            for x in x0..x1 {
                mask[y * WIDTH + x] = 1.0;
            }
        }
        mask
    }

    #[test]
    fn partially_covered_pixels_stay_open_fluid_and_attenuate_clamped_color() {
        let mut sim = FluidSim::new(13);
        let mut cov: Box<[f32; WIDTH * HEIGHT]> = vec![0.0f32; WIDTH * HEIGHT]
            .into_boxed_slice()
            .try_into()
            .unwrap();
        // Partially covered edge pixel (40% covered -> 60% fluid colour passes through)
        // adjacent to a fully covered solid core pixel (100% covered -> 0% passes through).
        cov[32 * WIDTH + 250] = 0.4;
        cov[32 * WIDTH + 251] = 1.0;
        sim.set_obstacle(&cov);

        let partial_idx = (32 + 1) * NX + (250 + 1);
        let solid_idx = (32 + 1) * NX + (251 + 1);
        assert!(
            sim.obstacle.is_fluid(partial_idx),
            "partial pixel must stay open fluid"
        );
        assert!(
            !sim.obstacle.is_fluid(solid_idx),
            "full pixel must be solid"
        );

        // Oversaturate fluid ink (3.0 -> clamps to 255) to verify attenuation applies
        // AFTER colour clamping, not before.
        sim.ink[0][partial_idx] = 3.0;
        sim.ink[1][partial_idx] = 0.5;
        sim.ink[2][partial_idx] = 0.0;

        let mut rgb = vec![0u8; RGB_LEN];
        sim.render_rgb(&mut rgb);
        let po = (32 * WIDTH + 250) * 3;
        let so = (32 * WIDTH + 251) * 3;
        assert_eq!(rgb[po], 153); // round(255 * 0.6)
        assert_eq!(rgb[po + 1], 77); // round(127.5 * 0.6)
        assert_eq!(rgb[po + 2], 0);
        assert_eq!(&rgb[so..so + 3], &[0, 0, 0]);

        // Clearing restores full transmittance even when only partial pixels were present.
        cov[32 * WIDTH + 251] = 0.0;
        sim.set_obstacle(&cov);
        sim.clear_obstacle(ExitEffect::Release);
        sim.render_rgb(&mut rgb);
        assert_eq!(rgb[po], 255);
    }

    #[test]
    fn release_exit_opens_solid_cells_without_injecting_velocity() {
        let mut sim = FluidSim::new(19);
        let mask = rect_mask(248, 24, 264, 40);
        sim.set_obstacle(&mask);
        sim.u.fill(0.0);
        sim.v.fill(0.0);
        sim.puffs.delay_next_puff(10_000.0);

        sim.clear_obstacle(ExitEffect::Release);
        sim.step();

        let center_idx = (32 + 1) * NX + (256 + 1);
        assert!(sim.obstacle.is_fluid(center_idx));
        let max_speed = sim
            .u
            .iter()
            .zip(sim.v.iter())
            .map(|(&u, &v)| u.hypot(v))
            .fold(0.0f32, f32::max);
        assert!(
            max_speed < 1e-6,
            "expected zero velocity injected on passive release, got {max_speed}"
        );
    }

    #[test]
    fn pinched_glyphs_do_not_pile_up_ink_or_spray_persistently() {
        let mut sim = FluidSim::new(5);
        sim.u.fill(0.0);
        sim.v.fill(0.0);
        for channel in &mut sim.ink {
            channel.fill(1.0);
        }
        sim.puffs.delay_next_puff(10_000.0);

        let rasterizer = crate::text::TextRasterizer::new();
        let mut mask = crate::text::TextMask::new();
        rasterizer.rasterize_centered("NMWYXU", &mut mask);

        sim.set_obstacle_mask(&mask);

        // Averaged ink displacement should cap any V-crotch rim cell below 2.0
        // (initial 1.0 + at most 0.85 mean trapped ink), never a 20x spike.
        let peak_ink = sim.ink[0].iter().copied().fold(0.0f32, f32::max);
        assert!(
            peak_ink < 2.0,
            "expected bounded displaced ink crest in V-pinches, got {peak_ink}"
        );

        let initial_total_ink: f32 = sim.ink[0].iter().sum();
        let mut max_speed_burst = 0.0f32;
        let mut max_speed_late = 0.0f32;

        for step in 0..60 {
            sim.step();
            let max_speed = sim
                .u
                .iter()
                .zip(sim.v.iter())
                .map(|(&u, &v)| u.hypot(v))
                .fold(0.0f32, f32::max);
            if step < 10 {
                max_speed_burst = max_speed_burst.max(max_speed);
            } else if step >= 30 {
                max_speed_late = max_speed_late.max(max_speed);
            }
        }

        let final_total_ink: f32 = sim.ink[0].iter().sum();
        assert!(
            final_total_ink < initial_total_ink,
            "expected ink to decay instead of being manufactured at walls ({initial_total_ink} -> {final_total_ink})"
        );
        assert!(
            max_speed_burst < 1.5,
            "expected gentle push without V-crotch rocket nozzle, got peak speed {max_speed_burst}"
        );
        assert!(
            max_speed_late < max_speed_burst * 0.5,
            "expected pinch jets to subside well before 1s (burst={max_speed_burst}, late={max_speed_late})"
        );
    }

    #[test]
    fn curved_glyph_push_does_not_bleed_black_streaks_into_uniform_fluid() {
        let mut sim = FluidSim::new(23);
        sim.u.fill(0.0);
        sim.v.fill(0.0);
        for channel in &mut sim.ink {
            channel.fill(1.0);
        }
        sim.puffs.delay_next_puff(10_000.0);

        let rasterizer = crate::text::TextRasterizer::new();
        let mut mask = crate::text::TextMask::new();
        rasterizer.rasterize_centered("Washer's Done!", &mut mask);
        assert!(mask.normals().is_some());

        sim.set_obstacle_mask(&mask);
        for _ in 0..15 {
            sim.step();
        }

        // With fluid-only bilinear normalization and clamped ink backtraces,
        // outward pushes off curved edges ('o', 's') must never pull black 0.0
        // voids out of solid cells; all fluid cells should stay near FADE^15 (~0.956).
        let mut min_fluid_ink = f32::INFINITY;
        for j in 1..NY - 1 {
            for i in 1..NX - 1 {
                let idx = j * NX + i;
                if sim.obstacle.is_fluid(idx) {
                    min_fluid_ink = min_fluid_ink.min(sim.ink[0][idx]);
                }
            }
        }
        assert!(
            min_fluid_ink > 0.90,
            "expected uniform fluid around curved glyphs to stay bright without black wall-bleed, min={min_fluid_ink}"
        );
    }

    #[test]
    fn fast_flow_does_not_tunnel_ink_across_thin_solid_wall() {
        let mut sim = FluidSim::new(3);
        sim.u.fill(0.0);
        sim.v.fill(0.0);
        for channel in &mut sim.ink {
            channel.fill(0.0);
        }

        // Full-height 2-pixel-thick vertical rigid wall at x = 255..257.
        let wall = rect_mask(255, 0, 257, HEIGHT);
        sim.set_obstacle(&wall);

        // Seed bright ink and fast rightward velocity strictly on the left side.
        for y in 0..HEIGHT {
            for x in 240..255 {
                let idx = (y + 1) * NX + (x + 1);
                sim.ink[2][idx] = 5.0;
                sim.u[idx] = 2.0; // dt0 * u = 12.8 cells > 2-pixel wall thickness
            }
        }

        // Step without puffs and verify zero ink teleports onto the right side.
        sim.puffs.delay_next_puff(1_000.0);
        sim.step();

        let right_side_ink: f32 = (0..HEIGHT)
            .flat_map(|y| (257..280).map(move |x| (y + 1) * NX + (x + 1)))
            .map(|idx| sim.ink[2][idx])
            .sum();
        assert_eq!(
            right_side_ink, 0.0,
            "expected rigid wall to block ink tunneling, leaked {right_side_ink}"
        );
    }

    #[test]
    fn replacing_obstacle_pulls_vacated_cells_inward() {
        let mut sim = FluidSim::new(19);
        let first = rect_mask(100, 20, 120, 44);
        let second = rect_mask(380, 20, 400, 44);
        sim.set_obstacle(&first);
        for _ in 0..10 {
            sim.step();
        }

        // Swap directly to a disjoint obstacle without calling clear_obstacle().
        sim.set_obstacle(&second);
        sim.step();

        let right_of_first = (32 + 1) * NX + (122 + 1);
        let left_of_first = (32 + 1) * NX + (97 + 1);
        assert!(
            sim.u[right_of_first] < 0.0,
            "expected inward pull on vacated right edge"
        );
        assert!(
            sim.u[left_of_first] > 0.0,
            "expected inward pull on vacated left edge"
        );
    }

    #[test]
    fn direct_obstacle_replacement_leaves_unchanged_edges_quiet() {
        let mut sim = FluidSim::new(29);
        sim.puffs.delay_next_puff(10_000.0);

        let left_block = rect_mask(100, 20, 120, 44);
        let mut both_blocks = left_block.clone();
        let right_block = rect_mask(380, 20, 400, 44);
        for (dst, &src) in both_blocks.iter_mut().zip(right_block.iter()) {
            *dst = dst.max(src);
        }

        sim.set_obstacle(&left_block);
        sim.u.fill(0.0);
        sim.v.fill(0.0);
        // Add a disjoint second block without clearing the first; the unchanged
        // first block's edges should receive neither pull nor push impulse.
        sim.set_obstacle(&both_blocks);

        let beside_unchanged = (32 + 1) * NX + (122 + 1);
        assert_eq!(sim.obstacle.impulse_u[beside_unchanged], 0.0);
        assert_eq!(sim.obstacle.impulse_v[beside_unchanged], 0.0);

        let beside_new = (32 + 1) * NX + (402 + 1);
        assert!(
            sim.obstacle.impulse_u[beside_new] > 0.0,
            "expected outward push on newly added block"
        );
    }

    #[test]
    fn obstacle_renders_black_blocks_velocity_and_pushes_outward() {
        let mut sim = FluidSim::new(7);
        // Seed uniform ink across a block region so we can verify displacement.
        let mask = rect_mask(240, 22, 272, 42);
        for y in 22..42 {
            for x in 240..272 {
                let idx = (y + 1) * NX + (x + 1);
                sim.ink[0][idx] = 1.0;
            }
        }

        let border_idx = 22 * NX + 256; // fluid cell directly above y=22, x=255
        let border_before = sim.ink[0][border_idx];

        sim.set_obstacle(&mask);

        assert!(
            sim.ink[0][border_idx] > border_before,
            "expected trapped ink to displace onto fluid rim"
        );

        // Step once and check outward velocity on both left and right sides of the block.
        sim.step();
        let right_idx = (32 + 1) * NX + (273 + 1);
        let left_idx = (32 + 1) * NX + (238 + 1);
        assert!(
            sim.u[right_idx] > 0.0,
            "expected rightward push outside right edge, got {}",
            sim.u[right_idx]
        );
        assert!(
            sim.u[left_idx] < 0.0,
            "expected leftward push outside left edge, got {}",
            sim.u[left_idx]
        );

        for _ in 0..30 {
            sim.step();
        }

        let mut rgb = vec![0u8; RGB_LEN];
        sim.render_rgb(&mut rgb);
        for y in 22..42 {
            for x in 240..272 {
                let o = (y * WIDTH + x) * 3;
                assert_eq!(&rgb[o..o + 3], &[0, 0, 0], "solid pixel must stay black");
                let idx = (y + 1) * NX + (x + 1);
                assert_eq!(sim.u[idx], 0.0);
                assert_eq!(sim.v[idx], 0.0);
            }
        }
        assert!(sim.u.iter().all(|v| v.is_finite()));
        assert!(sim.v.iter().all(|v| v.is_finite()));
    }

    #[test]
    fn clearing_obstacle_pulls_surrounding_fluid_and_ink_inward() {
        let mut sim = FluidSim::new(11);
        let mask = rect_mask(248, 24, 264, 40);
        sim.set_obstacle(&mask);
        // Place bright ink around a calm obstacle so the test isolates clear_obstacle's pull.
        sim.u.fill(0.0);
        sim.v.fill(0.0);
        for y in 18..46 {
            for x in 242..270 {
                if mask[y * WIDTH + x] < crate::obstacle::SOLID_COVERAGE_MIN {
                    let idx = (y + 1) * NX + (x + 1);
                    sim.ink[1][idx] = 2.0;
                }
            }
        }

        sim.clear_obstacle(ExitEffect::Pull);
        sim.step();

        // Surrounding fluid just right of the vacated block should move left (inward),
        // and fluid just left of it should move right (inward).
        let right_idx = (32 + 1) * NX + (266 + 1);
        let left_idx = (32 + 1) * NX + (245 + 1);
        assert!(
            sim.u[right_idx] < 0.0,
            "expected inward pull from right, got {}",
            sim.u[right_idx]
        );
        assert!(
            sim.u[left_idx] > 0.0,
            "expected inward pull from left, got {}",
            sim.u[left_idx]
        );

        for _ in 0..15 {
            sim.step();
        }
        let vacated_mean: f32 = (24..40)
            .flat_map(|y| (248..264).map(move |x| (y + 1) * NX + (x + 1)))
            .map(|idx| sim.ink[1][idx])
            .sum::<f32>()
            / (16.0 * 16.0);
        assert!(
            vacated_mean > 0.25,
            "expected surrounding ink to be pulled into vacated interior, mean={vacated_mean}"
        );
        assert!(sim.u.iter().all(|v| v.is_finite()));
        assert!(sim.v.iter().all(|v| v.is_finite()));
    }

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
