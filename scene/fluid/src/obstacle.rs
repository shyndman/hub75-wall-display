//! Rigid obstacle occupancy masks and push/pull transition impulses for `FluidSim`.
//!
//! Converts 512×64 boolean masks (such as rasterized text silhouettes) into
//! branchless SIMD-friendly fluid/neighbor weights and computes multi-source
//! BFS displacement fields whenever solid regions appear or vanish:
//! - Newly solid cells push trapped ink onto adjacent fluid cells and launch a
//!   decaying outward velocity + positive rim-divergence burst.
//! - Vacated solid cells launch a decaying inward velocity halo plus a
//!   centerline-sloping negative-divergence sink so surrounding ink rushes back in.

use std::collections::VecDeque;

use wide::f32x8;

use crate::sim::{CELLS, HEIGHT, NX, NY, WIDTH, filled_field, zero_field};

/// Fraction of ink displaced onto neighboring fluid cells when a solid appears.
const INK_DISPLACE_KEEP: f32 = 0.85;
/// Fluid halo radius (cells) pushed outward when a solid obstacle appears.
const PUSH_RADIUS: usize = 8;
/// Outward velocity source injected at the obstacle rim during an appear burst.
const PUSH_VELOCITY: f32 = 5.0;
/// Positive divergence source at the fluid rim to physically expel fluid outward.
const PUSH_DIVERGENCE: f32 = 0.022;
/// Maximum distance (cells) from the obstacle rim receiving positive push divergence.
const PUSH_RIM_DIV_RADIUS: f32 = 2.5;
/// Number of 60 Hz steps over which the outward push burst decays.
const PUSH_STEPS: u32 = 6;

/// Fluid halo radius (cells) pulled inward when a solid obstacle vanishes.
const PULL_RADIUS: usize = 12;
/// Inward velocity source around the vacated silhouette during a vanish burst.
const PULL_VELOCITY: f32 = 4.5;
/// Negative divergence sink at the centerline of vacated cells to draw ink inward.
const PULL_DIVERGENCE: f32 = 0.025;
/// Number of 60 Hz steps over which the inward suction burst decays.
const PULL_STEPS: u32 = 8;

/// Rigid obstacle masks and active push/pull transition impulse fields.
pub(crate) struct ObstacleField {
    /// `1.0` for fluid cells (and outer border), `0.0` for interior rigid obstacles.
    pub(crate) fluid_mask: Box<[f32; CELLS]>,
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

    /// Clamps each lane's backtrace ray `(start -> target)` to the last fluid
    /// sample before hitting any solid cell so fast jets cannot tunnel across
    /// thin glyph strokes or pull black/zero velocity out of solid walls.
    #[inline(always)]
    pub(crate) fn clamp_backtrace(
        &self,
        i_base: f32,
        j_f: f32,
        x: f32x8,
        y: f32x8,
    ) -> (f32x8, f32x8) {
        let mut xs = x.to_array();
        let mut ys = y.to_array();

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
            let mut last_x = sx;
            let mut last_y = sy;
            for step in 1..=steps {
                let t = step as f32 * inv;
                let cx = sx + dx * t;
                let cy = sy + dy * t;
                let idx = (cy.round() as usize) * NX + (cx.round() as usize);
                if !self.is_fluid(idx) {
                    xs[lane] = last_x;
                    ys[lane] = last_y;
                    break;
                }
                last_x = cx;
                last_y = cy;
            }
        }

        (f32x8::from_array(xs), f32x8::from_array(ys))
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

    /// Replaces the rigid obstacle mask, shifting ink trapped in newly solid cells
    /// onto neighboring fluid cells, zeroing solid velocity/ink, and launching
    /// outward push and/or inward pull impulses for every transitioning region.
    pub(crate) fn set_mask(
        &mut self,
        solid: &[bool; WIDTH * HEIGHT],
        u: &mut [f32; CELLS],
        v: &mut [f32; CELLS],
        ink: &mut [Box<[f32; CELLS]>; 3],
    ) {
        let (new_fluid, newly_solid, vacated, has_solid) = self.diff_mask(solid);
        let has_new = newly_solid.iter().any(|&s| s);
        let has_vacated = vacated.iter().any(|&s| s);

        if has_new {
            displace_trapped_ink(&newly_solid, &new_fluid, ink);
        }

        self.clear_impulses();
        if has_vacated {
            self.add_radial_impulse(&vacated, Some(&new_fluid), PULL_RADIUS, -PULL_VELOCITY, None);
            self.add_vacated_suction_sink(&vacated);
            self.start_burst(PULL_STEPS);
        }
        if has_new {
            self.add_radial_impulse(
                &newly_solid,
                Some(&new_fluid),
                PUSH_RADIUS,
                PUSH_VELOCITY,
                Some(PUSH_DIVERGENCE),
            );
            self.start_burst(PUSH_STEPS.max(self.impulse_steps_total));
        }

        self.install_mask(new_fluid, has_solid, u, v, ink);
    }

    /// Removes any active rigid obstacle and launches an inward suction burst
    /// so surrounding fluid and ink rush back into the vacated silhouette.
    pub(crate) fn clear(&mut self) {
        if !self.has_solid {
            return;
        }

        let mut vacated = vec![false; CELLS];
        for j in 1..NY - 1 {
            let row = j * NX;
            for i in 1..NX - 1 {
                let idx = row + i;
                if !self.is_fluid(idx) {
                    vacated[idx] = true;
                }
            }
        }

        self.clear_impulses();
        self.add_radial_impulse(&vacated, None, PULL_RADIUS, -PULL_VELOCITY, None);
        self.add_vacated_suction_sink(&vacated);
        self.start_burst(PULL_STEPS);

        self.fluid_mask.fill(1.0);
        self.inv_fluid_neighbors.fill(0.25);
        self.has_solid = false;
    }

    /// Computes the incoming `fluid_mask` along with masks of newly solid and newly
    /// vacated interior cells relative to the current obstacle state.
    fn diff_mask(
        &self,
        solid: &[bool; WIDTH * HEIGHT],
    ) -> (Box<[f32; CELLS]>, Vec<bool>, Vec<bool>, bool) {
        let mut new_fluid = filled_field(1.0);
        let mut newly_solid = vec![false; CELLS];
        let mut vacated = vec![false; CELLS];
        let mut has_solid = false;

        for y in 0..HEIGHT {
            let src_row = y * WIDTH;
            let dst_row = (y + 1) * NX + 1;
            for x in 0..WIDTH {
                let idx = dst_row + x;
                let was_fluid = self.is_fluid(idx);
                if solid[src_row + x] {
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

        (new_fluid, newly_solid, vacated, has_solid)
    }

    /// Commits `new_fluid`, zeroes velocity and ink inside solid cells, and
    /// precomputes each fluid cell's reciprocal fluid-neighbor count.
    fn install_mask(
        &mut self,
        new_fluid: Box<[f32; CELLS]>,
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

    /// Accumulates radial velocity and optional rim divergence around `seeds` via
    /// a multi-source BFS outward up to `radius`. Positive `velocity` pushes outward;
    /// negative `velocity` pulls inward.
    fn add_radial_impulse(
        &mut self,
        seeds: &[bool],
        passable: Option<&[f32; CELLS]>,
        radius: usize,
        velocity: f32,
        rim_divergence: Option<f32>,
    ) {
        let (origin, steps) = bfs_outward_from_seeds(seeds, passable, radius);
        let radius_f = radius as f32;

        for j in 1..NY - 1 {
            let row = j * NX;
            for i in 1..NX - 1 {
                let idx = row + i;
                if !passable.is_none_or(|m| is_fluid_cell(m[idx]))
                    || steps[idx] == 0
                    || steps[idx] == u16::MAX
                {
                    continue;
                }

                let src = origin[idx] as usize;
                let dx = (i as isize - (src % NX) as isize) as f32;
                let dy = (j as isize - (src / NX) as isize) as f32;
                let dist = dx.hypot(dy);
                if dist <= 0.0 || dist > radius_f {
                    continue;
                }

                let falloff = 1.0 - dist / radius_f;
                self.impulse_u[idx] += (dx / dist) * velocity * falloff;
                self.impulse_v[idx] += (dy / dist) * velocity * falloff;
                if let Some(div) = rim_divergence
                    && dist <= PUSH_RIM_DIV_RADIUS
                {
                    self.impulse_div[idx] += div * (1.0 - dist / PUSH_RIM_DIV_RADIUS);
                }
            }
        }
    }

    /// Slopes negative divergence inward from the fluid border toward each
    /// vacated stroke's centerline so pressure pulls surrounding ink cleanly inside.
    fn add_vacated_suction_sink(&mut self, vacated: &[bool]) {
        let mut depth = vec![u16::MAX; CELLS];
        let mut max_depth = 1u16;
        let mut queue = VecDeque::new();

        for j in 1..NY - 1 {
            let row = j * NX;
            for i in 1..NX - 1 {
                let idx = row + i;
                if vacated[idx] && neighbors4(idx).into_iter().any(|nb| !vacated[nb]) {
                    depth[idx] = 1;
                    queue.push_back(idx);
                }
            }
        }

        while let Some(cur) = queue.pop_front() {
            let next_d = depth[cur] + 1;
            for nb in neighbors4(cur) {
                if vacated[nb] && depth[nb] == u16::MAX {
                    depth[nb] = next_d;
                    max_depth = max_depth.max(next_d);
                    queue.push_back(nb);
                }
            }
        }

        let inv_max_depth = 1.0 / (max_depth as f32);
        for idx in 0..CELLS {
            if depth[idx] != u16::MAX {
                self.impulse_div[idx] -= PULL_DIVERGENCE * (depth[idx] as f32) * inv_max_depth;
            }
        }
    }
}

/// Transfers ink trapped inside `newly_solid` cells onto each cell's nearest
/// exterior fluid cell via multi-source BFS from the fluid border.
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

    for j in 1..NY - 1 {
        let row = j * NX;
        for i in 1..NX - 1 {
            let idx = row + i;
            let target = nearest_fluid[idx];
            if newly_solid[idx] && target != usize::MAX {
                for channel in ink.iter_mut() {
                    channel[target] += channel[idx] * INK_DISPLACE_KEEP;
                }
            }
        }
    }
}

/// Multi-source BFS expanding outward from `seeds` up to `radius` Manhattan steps,
/// returning each reached cell's nearest seed index and step distance.
fn bfs_outward_from_seeds(
    seeds: &[bool],
    passable: Option<&[f32; CELLS]>,
    radius: usize,
) -> (Vec<u32>, Vec<u16>) {
    let mut origin = vec![u32::MAX; CELLS];
    let mut steps = vec![u16::MAX; CELLS];
    let mut queue = VecDeque::new();

    for j in 1..NY - 1 {
        let row = j * NX;
        for i in 1..NX - 1 {
            let idx = row + i;
            if seeds[idx] {
                origin[idx] = idx as u32;
                steps[idx] = 0;
                queue.push_back(idx);
            }
        }
    }

    while let Some(cur) = queue.pop_front() {
        let d = steps[cur];
        if d as usize >= radius {
            continue;
        }
        let src = origin[cur];
        for nb in neighbors4(cur) {
            let x = nb % NX;
            let y = nb / NX;
            if x == 0 || x == NX - 1 || y == 0 || y == NY - 1 {
                continue;
            }
            if passable.is_none_or(|m| is_fluid_cell(m[nb])) && steps[nb] == u16::MAX {
                origin[nb] = src;
                steps[nb] = d + 1;
                queue.push_back(nb);
            }
        }
    }

    (origin, steps)
}

#[inline(always)]
fn is_fluid_cell(mask_val: f32) -> bool {
    mask_val > 0.5
}

#[inline(always)]
fn neighbors4(idx: usize) -> [usize; 4] {
    [idx - 1, idx + 1, idx - NX, idx + NX]
}
