//! Rigid obstacle coverage masks, antialiased render openness, and push/pull transitions for `FluidSim`.
//!
//! Converts 512×64 per-pixel `0.0–1.0` coverage masks into branchless SIMD-friendly
//! fluid/neighbor masks (fully covered cells act as rigid barriers; partially covered
//! edge cells stay open fluid and attenuate rendered colour by `1.0 - coverage`):
//! - Newly solid cells average trapped ink onto adjacent fluid cells and launch a
//!   binomial-blurred outward gradient push plus open-rim positive divergence.
//! - Cleared solid cells either launch a tight 3-pass binomial-blurred inward pull
//!   (`ExitEffect::Pull`) or drop solidness with no impulse (`ExitEffect::Release`).

use std::collections::VecDeque;

use wide::f32x8;

use crate::sim::{CELLS, HEIGHT, NX, NY, WIDTH, filled_field, zero_field};

/// Coverage threshold at or above which a pixel becomes a solid physics barrier.
/// Partially covered pixels remain open fluid and attenuate rendered colour instead.
pub(crate) const SOLID_COVERAGE_MIN: f32 = 1.0 - 1e-4;

/// Fraction of mean trapped ink displaced onto neighboring fluid cells when a solid appears.
const INK_DISPLACE_KEEP: f32 = 0.85;
/// Separable `[0.25, 0.5, 0.25]` binomial blur passes for the outward push gradient field.
const PUSH_BLUR_PASSES: usize = 5;
/// Multiplier converting the blurred solid gradient into outward push velocity.
const PUSH_GRADIENT_SPEED: f32 = 18.0;
/// Positive divergence source on open rim cells during appear bursts.
const PUSH_DIVERGENCE: f32 = 0.02;
/// Minimum fluid 4-neighbors required for a cell to receive open-rim push divergence.
const OPEN_RIM_MIN_FLUID_NEIGHBORS: f32 = 3.0;
/// Minimum blurred solid density at an open fluid cell to receive rim push divergence.
const PUSH_RIM_DENSITY_MIN: f32 = 0.15;
/// Number of 60 Hz steps over which the outward push burst decays.
const PUSH_STEPS: u32 = 6;

/// Separable `[0.25, 0.5, 0.25]` binomial blur passes for the tight local inward pull field.
const PULL_BLUR_PASSES: usize = 3;
/// Multiplier converting the blurred vacated gradient into inward pull velocity.
const PULL_GRADIENT_SPEED: f32 = 24.0;
/// Subtle negative divergence inside vacated cells so opposing stroke rims meet cleanly.
const PULL_SINK_DIVERGENCE: f32 = 0.008;
/// Number of 60 Hz steps over which the local inward pull burst decays.
const PULL_STEPS: u32 = 4;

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

    /// Returns a per-lane mask (`1.0` fluid, `0.0` wall hit) for backtrace rays
    /// `(start -> target)`. Zeroing rays that enter solid cells blocks tunneling
    /// across thin strokes and prevents wall-adjacent cells from endlessly
    /// self-cloning ink or momentum when flow moves away from a solid rim.
    #[inline(always)]
    pub(crate) fn backtrace_valid_mask(
        &self,
        i_base: f32,
        j_f: f32,
        x: f32x8,
        y: f32x8,
    ) -> f32x8 {
        let xs = x.to_array();
        let ys = y.to_array();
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
            for step in 1..=steps {
                let t = step as f32 * inv;
                let cx = sx + dx * t;
                let cy = sy + dy * t;
                let idx = (cy.round() as usize) * NX + (cx.round() as usize);
                if !self.is_fluid(idx) {
                    valid[lane] = 0.0;
                    break;
                }
            }
        }

        f32x8::from_array(valid)
    }

    /// Applies one decaying step of any active appear/vanish impulse into `(u0, v0)`
    /// and returns the divergence weight for the step's pressure projections.
    pub(crate) fn apply_impulse_step(&mut self, u0: &mut [f32; CELLS], v0: &mut [f32; CELLS]) -> f32 {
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

    /// Replaces the obstacle coverage mask (`0.0..=1.0`), treating only fully
    /// covered cells as rigid physics barriers while keeping partial edge cells
    /// open to fluid flow and storing `1.0 - coverage` in `render_open`.
    pub(crate) fn set_mask(
        &mut self,
        coverage: &[f32; WIDTH * HEIGHT],
        u: &mut [f32; CELLS],
        v: &mut [f32; CELLS],
        ink: &mut [Box<[f32; CELLS]>; 3],
    ) {
        let diff = self.diff_mask(coverage);
        let has_new = diff.newly_solid.iter().any(|&s| s);
        let has_vacated = diff.vacated.iter().any(|&s| s);

        if has_new {
            displace_trapped_ink(&diff.newly_solid, &diff.new_fluid, ink);
        }

        self.clear_impulses();
        if has_vacated {
            self.add_pull_impulse(&diff.vacated);
            self.start_burst(PULL_STEPS);
        }
        if has_new {
            self.add_push_impulse(&diff.newly_solid, &diff.new_fluid);
            self.start_burst(PUSH_STEPS.max(self.impulse_steps_total));
        }

        self.install_mask(diff.new_fluid, diff.new_open, diff.has_solid, u, v, ink);
    }

    /// Removes any active rigid obstacle, either launching a tight inward pull
    /// burst (`ExitEffect::Pull`) or passively opening the cells (`ExitEffect::Release`).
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

    /// Computes incoming fluid and render-openness masks alongside newly solid
    /// and newly vacated interior cells relative to the current obstacle state.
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

    /// Commits `new_fluid` and `new_open`, zeroes velocity and ink inside solid
    /// cells, and precomputes each fluid cell's reciprocal fluid-neighbor count.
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

    /// Builds a smooth outward push velocity field from the negative gradient of a
    /// blurred `newly_solid` density so opposing walls in narrow V-pinches cancel
    /// naturally instead of colliding into a jet. Positive rim divergence is added
    /// only on open boundary cells (`>= 3` fluid neighbors).
    fn add_push_impulse(&mut self, newly_solid: &[bool], new_fluid: &[f32; CELLS]) {
        let density = blur_mask(newly_solid, PUSH_BLUR_PASSES);

        for j in 1..NY - 1 {
            let row = j * NX;
            for i in 1..NX - 1 {
                let idx = row + i;
                if !is_fluid_cell(new_fluid[idx]) {
                    continue;
                }

                let gx = 0.5 * (density[idx - 1] - density[idx + 1]);
                let gy = 0.5 * (density[idx - NX] - density[idx + NX]);
                self.impulse_u[idx] += gx * PUSH_GRADIENT_SPEED;
                self.impulse_v[idx] += gy * PUSH_GRADIENT_SPEED;

                let fluid_neighbors = new_fluid[idx - 1]
                    + new_fluid[idx + 1]
                    + new_fluid[idx - NX]
                    + new_fluid[idx + NX];
                if fluid_neighbors >= OPEN_RIM_MIN_FLUID_NEIGHBORS
                    && density[idx] >= PUSH_RIM_DENSITY_MIN
                {
                    self.impulse_div[idx] += PUSH_DIVERGENCE * density[idx];
                }
            }
        }
    }

    /// Builds a tight local inward pull velocity field from the positive gradient
    /// of a 3-pass blurred `vacated` mask so fluid snaps perpendicularly onto each
    /// letter's stroke skeleton instead of collapsing the whole row horizontally.
    fn add_pull_impulse(&mut self, vacated: &[bool]) {
        let density = blur_mask(vacated, PULL_BLUR_PASSES);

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
            if is_fluid_cell(new_fluid[idx]) && neighbors4(idx).into_iter().any(|nb| newly_solid[nb]) {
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
    let mut sum = [vec![0.0f32; CELLS], vec![0.0f32; CELLS], vec![0.0f32; CELLS]];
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

/// Applies `passes` iterations of a separable `[0.25, 0.5, 0.25]` binomial blur
/// to a binary cell mask so its gradient forms a smooth push or pull field.
fn blur_mask(mask: &[bool], passes: usize) -> Vec<f32> {
    let mut a: Vec<f32> = mask.iter().map(|&s| if s { 1.0 } else { 0.0 }).collect();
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

    a
}

#[inline(always)]
fn is_fluid_cell(mask_val: f32) -> bool {
    mask_val > 0.5
}

#[inline(always)]
fn neighbors4(idx: usize) -> [usize; 4] {
    [idx - 1, idx + 1, idx - NX, idx + NX]
}
