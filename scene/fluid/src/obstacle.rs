//! Rigid obstacle coverage masks, antialiased render openness, and push/pull transitions for `FluidSim`.
//!
//! Converts 512×64 per-pixel `0.0–1.0` coverage masks (and optional precomputed
//! vector-curve outward normals from `text.rs`) into branchless SIMD-friendly
//! fluid/neighbor masks:
//! - Fully covered pixels act as rigid barriers; partially covered edge pixels
//!   stay open fluid and attenuate rendered colour by `1.0 - coverage`.
//! - Newly solid cells average trapped ink onto adjacent fluid cells and launch a
//!   smooth outward push along the precomputed curve normals (or blurred
//!   continuous coverage gradient when no vector normals are supplied).
//! - Cleared solid cells either pull fluid inward along the gradient of a
//!   tightly blurred vacated mask (`ExitEffect::Pull`) or drop solidness
//!   passively (`ExitEffect::Release`).

use std::collections::VecDeque;

use wide::f32x8;

use crate::sim::{CELLS, HEIGHT, NX, NY, WIDTH, filled_field, zero_field};
use crate::text::NormalField;

/// Coverage threshold at or above which a pixel becomes a solid physics barrier.
/// Partially covered pixels remain open fluid and attenuate rendered colour instead.
pub(crate) const SOLID_COVERAGE_MIN: f32 = 1.0 - 1e-4;

/// Fraction of mean trapped ink displaced onto neighboring fluid cells when a solid appears.
const INK_DISPLACE_KEEP: f32 = 0.85;
/// Multiplier converting unit-scale outward normals into appear push velocity.
const PUSH_NORMAL_SPEED: f32 = 4.5;
/// Number of 60 Hz steps over which the outward push burst decays.
const PUSH_STEPS: u32 = 6;
/// Minimum blurred `newly_solid` density required to apply push on direct obstacle replacement.
const PUSH_NEW_HALO_MIN: f32 = 1e-4;

/// Separable `[0.25, 0.5, 0.25]` binomial blur passes for the tight local inward pull field.
const PULL_BLUR_PASSES: usize = 3;
/// Multiplier converting the blurred vacated gradient into inward pull velocity.
const PULL_GRADIENT_SPEED: f32 = 24.0;
/// Subtle negative divergence inside vacated cells so opposing stroke rims meet cleanly.
const PULL_SINK_DIVERGENCE: f32 = 0.008;
/// Number of 60 Hz steps over which the local inward pull burst decays.
const PULL_STEPS: u32 = 4;

/// Separable `[0.25, 0.5, 0.25]` blur passes used when deriving fallback normals
/// from continuous coverage (e.g. shrunk phrases or synthetic masks).
const FALLBACK_BLUR_PASSES: usize = 5;
/// Normalizes the 5-pass binomial blur gradient (peak ~0.25 on a step edge) to ~1.0.
const FALLBACK_GRADIENT_GAIN: f32 = 4.0;

/// Behaviour applied when an active rigid obstacle is removed from the fluid.
#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub enum ExitEffect {
    /// Pulls surrounding fluid and ink inward onto each letter's stroke skeleton.
    Pull,
    /// Removes solidness immediately with no impulse so ambient flow fills the void.
    Release,
}

struct MaskDiff {
    new_fluid: Box<[f32; CELLS]>,
    new_open: Box<[f32; CELLS]>,
    newly_solid: Vec<bool>,
    vacated: Vec<bool>,
    has_solid: bool,
}

struct PaddedNormals {
    u: Box<[f32; CELLS]>,
    v: Box<[f32; CELLS]>,
}

/// Rigid obstacle masks, antialiased render openness, and active push/pull impulses.
pub(crate) struct ObstacleField {
    /// `1.0` for fluid cells (and outer border), `0.0` for interior rigid obstacles.
    pub(crate) fluid_mask: Box<[f32; CELLS]>,
    /// Per-cell fraction (`0.0..=1.0`) of fluid colour allowed through on render (`1.0 - coverage`).
    pub(crate) render_open: Box<[f32; CELLS]>,
    /// Reciprocal count of fluid 4-neighbors for pressure relaxation (`0.0` on solids).
    pub(crate) inv_fluid_neighbors: Box<[f32; CELLS]>,
    /// Whether any interior cell is currently solid.
    pub(crate) has_solid: bool,
    /// Active velocity & divergence impulse fields for obstacle appear/vanish bursts.
    pub(crate) impulse_u: Box<[f32; CELLS]>,
    pub(crate) impulse_v: Box<[f32; CELLS]>,
    pub(crate) impulse_div: Box<[f32; CELLS]>,
    impulse_steps_left: u32,
    impulse_steps_total: u32,
}

impl ObstacleField {
    /// Creates an open fluid domain with no solid cells or active impulses.
    pub(crate) fn new() -> Self {
        Self {
            fluid_mask: filled_field(1.0),
            render_open: filled_field(1.0),
            inv_fluid_neighbors: filled_field(0.25),
            has_solid: false,
            impulse_u: zero_field(),
            impulse_v: zero_field(),
            impulse_div: zero_field(),
            impulse_steps_left: 0,
            impulse_steps_total: 1,
        }
    }

    /// Returns `true` when grid cell `idx` is fluid (not part of a rigid obstacle).
    #[inline(always)]
    pub(crate) fn is_fluid(&self, idx: usize) -> bool {
        is_fluid_cell(self.fluid_mask[idx])
    }

    /// Marches 8 backtrace rays `(start -> target)` against solid cells.
    /// When `CLAMP` is `true` (ink), rays entering a solid cell clamp to the last
    /// fluid point so ink cannot tunnel across thin strokes or pull black void out
    /// of walls; when `false` (velocity), solid-hitting lanes zero `valid`.
    #[inline(always)]
    pub(crate) fn march_backtrace<const CLAMP: bool>(
        &self,
        i_base: f32,
        j_f: f32,
        x: f32x8,
        y: f32x8,
    ) -> (f32x8, f32x8, f32x8) {
        let mut xs = x.to_array();
        let mut ys = y.to_array();
        let mut valid = [1.0f32; 8];

        for lane in 0..8 {
            let sx = i_base + lane as f32;
            let sy = j_f;
            let dx = xs[lane] - sx;
            let dy = ys[lane] - sy;
            let max_delta = dx.abs().max(dy.abs());

            let end_idx = (ys[lane].round() as usize) * NX + (xs[lane].round() as usize);
            if max_delta <= 1.0 && self.is_fluid(end_idx) {
                continue;
            }

            let steps = max_delta.ceil().max(1.0) as usize;
            let inv = 1.0 / steps as f32;
            let (mut last_x, mut last_y) = (sx, sy);
            for step in 1..=steps {
                let t = step as f32 * inv;
                let cx = sx + dx * t;
                let cy = sy + dy * t;
                let idx = (cy.round() as usize) * NX + (cx.round() as usize);
                if !self.is_fluid(idx) {
                    if CLAMP {
                        xs[lane] = last_x;
                        ys[lane] = last_y;
                    } else {
                        valid[lane] = 0.0;
                    }
                    break;
                }
                if CLAMP {
                    last_x = cx;
                    last_y = cy;
                }
            }
        }

        (
            f32x8::from_array(xs),
            f32x8::from_array(ys),
            f32x8::from_array(valid),
        )
    }

    /// Applies one decaying step of any active appear/vanish impulse into `(u0, v0)`
    /// and returns the divergence weight for the step's pressure projections.
    pub(crate) fn apply_impulse_step(
        &mut self,
        u0: &mut [f32; CELLS],
        v0: &mut [f32; CELLS],
    ) -> f32 {
        if self.impulse_steps_left == 0 {
            return 0.0;
        }

        let weight = self.impulse_steps_left as f32 / self.impulse_steps_total as f32;
        for idx in 0..CELLS {
            let m = self.fluid_mask[idx] * weight;
            u0[idx] += self.impulse_u[idx] * m;
            v0[idx] += self.impulse_v[idx] * m;
        }
        self.impulse_steps_left -= 1;
        weight
    }

    /// Replaces the obstacle coverage mask (`0.0..=1.0`) and optional precomputed
    /// outward normal field, treating only fully covered cells as rigid physics
    /// barriers while keeping partial edge cells open and storing `1.0 - coverage`.
    pub(crate) fn set_mask(
        &mut self,
        coverage: &[f32; WIDTH * HEIGHT],
        normals: Option<&NormalField>,
        u: &mut [f32; CELLS],
        v: &mut [f32; CELLS],
        ink: &mut [Box<[f32; CELLS]>; 3],
    ) {
        let diff = self.diff_mask(coverage);
        let has_new = diff.newly_solid.iter().any(|&s| s);
        let has_vacated = diff.vacated.iter().any(|&s| s);
        let was_solid = self.has_solid;

        if has_new {
            displace_trapped_ink(&diff.newly_solid, &diff.new_fluid, ink);
        }

        self.clear_impulses();
        if has_vacated {
            self.add_pull_impulse(&diff.vacated);
            self.start_burst(PULL_STEPS);
        }
        if has_new {
            let next_normals = match normals {
                Some(n) => pad_normal_field(n),
                None => coverage_normals(coverage),
            };
            let new_halo =
                was_solid.then(|| blur_bool_mask(&diff.newly_solid, FALLBACK_BLUR_PASSES));
            self.add_push_impulse(&next_normals, &diff.new_fluid, new_halo.as_deref());
            self.start_burst(PUSH_STEPS.max(self.impulse_steps_total));
        }

        self.install_mask(diff.new_fluid, diff.new_open, diff.has_solid, u, v, ink);
    }

    /// Removes any active rigid obstacle, either pulling fluid inward along the
    /// blurred vacated gradient (`ExitEffect::Pull`) or passively opening (`Release`).
    pub(crate) fn clear(&mut self, exit: ExitEffect) {
        self.render_open.fill(1.0);
        if !self.has_solid {
            return;
        }

        self.clear_impulses();
        if exit == ExitEffect::Pull {
            let vacated: Vec<bool> = self.fluid_mask.iter().map(|&m| !is_fluid_cell(m)).collect();
            self.add_pull_impulse(&vacated);
            self.start_burst(PULL_STEPS);
        }

        self.fluid_mask.fill(1.0);
        self.inv_fluid_neighbors.fill(0.25);
        self.has_solid = false;
    }

    /// Diffs `coverage` against the currently installed `fluid_mask`, computing the
    /// next fluid/render-openness fields plus `newly_solid` and `vacated` masks.
    fn diff_mask(&self, coverage: &[f32; WIDTH * HEIGHT]) -> MaskDiff {
        let mut new_fluid = filled_field(1.0);
        let mut new_open = filled_field(1.0);
        let mut newly_solid = vec![false; CELLS];
        let mut vacated = vec![false; CELLS];
        let mut has_solid = false;

        for y in 0..HEIGHT {
            let src_row = y * WIDTH;
            let dst_row = (y + 1) * NX + 1;
            for x in 0..WIDTH {
                let idx = dst_row + x;
                let cov = coverage[src_row + x].clamp(0.0, 1.0);
                new_open[idx] = 1.0 - cov;

                let was_fluid = self.is_fluid(idx);
                if cov >= SOLID_COVERAGE_MIN {
                    new_fluid[idx] = 0.0;
                    has_solid = true;
                    if was_fluid {
                        newly_solid[idx] = true;
                    }
                } else if !was_fluid {
                    vacated[idx] = true;
                }
            }
        }

        MaskDiff {
            new_fluid,
            new_open,
            newly_solid,
            vacated,
            has_solid,
        }
    }

    /// Installs `new_fluid` and `new_open`, zeroes velocity and ink inside solid
    /// cells, and recomputes `inv_fluid_neighbors` for Neumann pressure relaxation.
    fn install_mask(
        &mut self,
        new_fluid: Box<[f32; CELLS]>,
        new_open: Box<[f32; CELLS]>,
        has_solid: bool,
        u: &mut [f32; CELLS],
        v: &mut [f32; CELLS],
        ink: &mut [Box<[f32; CELLS]>; 3],
    ) {
        self.inv_fluid_neighbors.fill(0.25);

        for j in 1..NY - 1 {
            let row = j * NX;
            for i in 1..NX - 1 {
                let idx = row + i;
                if !is_fluid_cell(new_fluid[idx]) {
                    u[idx] = 0.0;
                    v[idx] = 0.0;
                    for channel in ink.iter_mut() {
                        channel[idx] = 0.0;
                    }
                    self.inv_fluid_neighbors[idx] = 0.0;
                } else {
                    let neighbors = new_fluid[idx - 1]
                        + new_fluid[idx + 1]
                        + new_fluid[idx - NX]
                        + new_fluid[idx + NX];
                    self.inv_fluid_neighbors[idx] = if neighbors > 0.0 {
                        1.0 / neighbors
                    } else {
                        0.0
                    };
                }
            }
        }

        self.fluid_mask = new_fluid;
        self.render_open = new_open;
        self.has_solid = has_solid;
    }

    fn clear_impulses(&mut self) {
        self.impulse_u.fill(0.0);
        self.impulse_v.fill(0.0);
        self.impulse_div.fill(0.0);
        self.impulse_steps_left = 0;
        self.impulse_steps_total = 1;
    }

    fn start_burst(&mut self, steps: u32) {
        self.impulse_steps_total = steps;
        self.impulse_steps_left = steps;
    }

    /// Launches a smooth outward push impulse along `normals` on open fluid cells.
    /// When replacing an active obstacle (`new_halo` is `Some`), restricts the push
    /// to cells within the blurred `newly_solid` halo so unchanged edges stay quiet.
    fn add_push_impulse(
        &mut self,
        normals: &PaddedNormals,
        new_fluid: &[f32; CELLS],
        new_halo: Option<&[f32]>,
    ) {
        for j in 1..NY - 1 {
            let row = j * NX;
            for i in 1..NX - 1 {
                let idx = row + i;
                let in_halo = new_halo.is_none_or(|h| h[idx] > PUSH_NEW_HALO_MIN);
                if is_fluid_cell(new_fluid[idx]) && in_halo {
                    self.impulse_u[idx] += normals.u[idx] * PUSH_NORMAL_SPEED;
                    self.impulse_v[idx] += normals.v[idx] * PUSH_NORMAL_SPEED;
                }
            }
        }
    }

    /// Builds a tight local inward pull velocity field from the positive gradient
    /// of a 3-pass blurred `vacated` mask so fluid snaps perpendicularly onto each
    /// letter's stroke skeleton instead of collapsing the whole row horizontally.
    fn add_pull_impulse(&mut self, vacated: &[bool]) {
        let density = blur_bool_mask(vacated, PULL_BLUR_PASSES);

        for j in 1..NY - 1 {
            let row = j * NX;
            for i in 1..NX - 1 {
                let idx = row + i;
                let gx = 0.5 * (density[idx + 1] - density[idx - 1]);
                let gy = 0.5 * (density[idx + NX] - density[idx - NX]);
                self.impulse_u[idx] += gx * PULL_GRADIENT_SPEED;
                self.impulse_v[idx] += gy * PULL_GRADIENT_SPEED;

                if vacated[idx] {
                    self.impulse_div[idx] -= PULL_SINK_DIVERGENCE * density[idx];
                }
            }
        }
    }
}

/// Copies a 512×64 `NormalField` into the padded `514×66` simulation grid layout.
fn pad_normal_field(normals: &NormalField) -> PaddedNormals {
    let mut u = zero_field();
    let mut v = zero_field();
    for y in 0..HEIGHT {
        let src = y * WIDTH;
        let dst = (y + 1) * NX + 1;
        u[dst..dst + WIDTH].copy_from_slice(&normals.x[src..src + WIDTH]);
        v[dst..dst + WIDTH].copy_from_slice(&normals.y[src..src + WIDTH]);
    }
    PaddedNormals { u, v }
}

/// Derives smooth unit-scale outward normals from continuous `0.0..=1.0` coverage
/// via a 5-pass separable `[0.25, 0.5, 0.25]` binomial blur (fallback when
/// precomputed glyph curve normals are unavailable).
fn coverage_normals(coverage: &[f32; WIDTH * HEIGHT]) -> PaddedNormals {
    let mut field = vec![0.0f32; CELLS];
    for y in 0..HEIGHT {
        let src = y * WIDTH;
        let dst = (y + 1) * NX + 1;
        for x in 0..WIDTH {
            field[dst + x] = coverage[src + x].clamp(0.0, 1.0);
        }
    }
    blur_field_in_place(&mut field, FALLBACK_BLUR_PASSES);

    let mut u = zero_field();
    let mut v = zero_field();
    let scale = 0.5 * FALLBACK_GRADIENT_GAIN;
    for j in 1..NY - 1 {
        let row = j * NX;
        for i in 1..NX - 1 {
            let idx = row + i;
            u[idx] = (field[idx - 1] - field[idx + 1]) * scale;
            v[idx] = (field[idx - NX] - field[idx + NX]) * scale;
        }
    }
    PaddedNormals { u, v }
}

/// Converts a boolean grid mask to `0.0`/`1.0` and applies `passes` separable
/// `[0.25, 0.5, 0.25]` binomial blur passes.
fn blur_bool_mask(mask: &[bool], passes: usize) -> Vec<f32> {
    let mut field: Vec<f32> = mask.iter().map(|&m| if m { 1.0 } else { 0.0 }).collect();
    blur_field_in_place(&mut field, passes);
    field
}

/// Applies `passes` iterations of a separable `[0.25, 0.5, 0.25]` binomial blur
/// across the interior of a `CELLS`-sized grid.
fn blur_field_in_place(a: &mut [f32], passes: usize) {
    let mut b = vec![0.0f32; CELLS];
    for _ in 0..passes {
        for j in 1..NY - 1 {
            let row = j * NX;
            for i in 1..NX - 1 {
                let idx = row + i;
                b[idx] = 0.25 * a[idx - 1] + 0.5 * a[idx] + 0.25 * a[idx + 1];
            }
        }
        for j in 1..NY - 1 {
            let row = j * NX;
            for i in 1..NX - 1 {
                let idx = row + i;
                a[idx] = 0.25 * b[idx - NX] + 0.5 * b[idx] + 0.25 * b[idx + NX];
            }
        }
    }
}

/// Transfers ink trapped inside `newly_solid` cells onto each cell's nearest
/// exterior fluid cell via multi-source BFS, averaging per target cell so acute
/// V-crotches cannot accumulate dozens of solid cells onto a single pixel.
fn displace_trapped_ink(
    newly_solid: &[bool],
    new_fluid: &[f32; CELLS],
    ink: &mut [Box<[f32; CELLS]>; 3],
) {
    let mut nearest_fluid = vec![usize::MAX; CELLS];
    let mut queue = VecDeque::new();

    for j in 1..NY - 1 {
        let row = j * NX;
        for i in 1..NX - 1 {
            let idx = row + i;
            if is_fluid_cell(new_fluid[idx])
                && neighbors4(idx).into_iter().any(|nb| newly_solid[nb])
            {
                nearest_fluid[idx] = idx;
                queue.push_back(idx);
            }
        }
    }

    while let Some(cur) = queue.pop_front() {
        let target = nearest_fluid[cur];
        for nb in neighbors4(cur) {
            if newly_solid[nb] && nearest_fluid[nb] == usize::MAX {
                nearest_fluid[nb] = target;
                queue.push_back(nb);
            }
        }
    }

    let mut counts = vec![0u16; CELLS];
    let mut sum = [
        vec![0.0f32; CELLS],
        vec![0.0f32; CELLS],
        vec![0.0f32; CELLS],
    ];
    for j in 1..NY - 1 {
        let row = j * NX;
        for i in 1..NX - 1 {
            let idx = row + i;
            let target = nearest_fluid[idx];
            if newly_solid[idx] && target != usize::MAX {
                counts[target] += 1;
                for c in 0..3 {
                    sum[c][target] += ink[c][idx];
                }
            }
        }
    }

    for idx in 0..CELLS {
        if counts[idx] > 0 {
            let scale = INK_DISPLACE_KEEP / counts[idx] as f32;
            for c in 0..3 {
                ink[c][idx] += sum[c][idx] * scale;
            }
        }
    }
}

#[inline(always)]
fn is_fluid_cell(mask_val: f32) -> bool {
    mask_val > 0.5
}

#[inline(always)]
fn neighbors4(idx: usize) -> [usize; 4] {
    [idx - 1, idx + 1, idx - NX, idx + NX]
}
