//! SIMD-accelerated 2D Jos Stam "stable fluids" solver for the 512×64 display.
//!
//! Ports the simulation from `prototyping/src/animations/fluid.ts` into a
//! cache-resident `f32` grid with a one-cell wall border (`514×66`) and three
//! additive RGB ink fields sharing one velocity field. The solver runs at 60 Hz
//! (`STEPS_PER_FRAME = 2` per 30 fps output frame) using 8-wide `wide::f32x8`
//! SIMD operations and Red-Black Gauss-Seidel relaxation for visual parity with
//! the TypeScript reference.

use std::collections::VecDeque;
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

/// Fraction of ink displaced onto neighboring fluid cells when a solid appears.
const INK_DISPLACE_KEEP: f32 = 0.85;
/// Fluid halo radius (cells) pushed outward when a solid obstacle appears.
const PUSH_RADIUS: usize = 8;
/// Outward velocity source injected at the obstacle rim during an appear burst.
const PUSH_VELOCITY: f32 = 5.0;
/// Positive divergence source at the fluid rim to physically expel fluid outward.
const PUSH_DIVERGENCE: f32 = 0.022;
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

const PUFF_COLORS: [[f32; 3]; 6] = [
    [255.0, 80.0, 0.0],   // orange
    [0.0, 200.0, 255.0],  // cyan
    [255.0, 0.0, 150.0],  // magenta
    [255.0, 255.0, 0.0],  // yellow
    [0.0, 255.0, 80.0],   // lime
    [0.0, 15.0, 145.0],   // navy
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
    /// `1.0` for fluid cells (and outer border), `0.0` for interior rigid obstacles.
    fluid_mask: Box<[f32; CELLS]>,
    /// Reciprocal count of fluid 4-neighbors for pressure relaxation (`0.0` on solids).
    inv_fluid_neighbors: Box<[f32; CELLS]>,
    /// Active velocity & divergence impulse fields for obstacle appear/vanish bursts.
    impulse_u: Box<[f32; CELLS]>,
    impulse_v: Box<[f32; CELLS]>,
    impulse_div: Box<[f32; CELLS]>,
    impulse_steps_left: u32,
    impulse_steps_total: u32,
    step_count: u64,
    last_puff: [u64; PUFF_COLORS.len()],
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
            fluid_mask: filled_field(1.0),
            inv_fluid_neighbors: filled_field(0.25),
            impulse_u: zero_field(),
            impulse_v: zero_field(),
            impulse_div: zero_field(),
            impulse_steps_left: 0,
            impulse_steps_total: 1,
            step_count: 0,
            last_puff: [0; PUFF_COLORS.len()],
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

    /// Installs a rigid 512×64 obstacle mask, shifts any ink trapped inside the
    /// newly solid cells onto adjacent fluid cells, and launches an outward push burst.
    pub fn set_obstacle(&mut self, solid: &[bool; WIDTH * HEIGHT]) {
        let mut new_fluid = filled_field(1.0);
        let mut newly_solid = vec![false; CELLS];
        let mut has_new_solid = false;

        for y in 0..HEIGHT {
            let src_row = y * WIDTH;
            let dst_row = (y + 1) * NX + 1;
            for x in 0..WIDTH {
                if solid[src_row + x] {
                    let idx = dst_row + x;
                    new_fluid[idx] = 0.0;
                    if self.fluid_mask[idx] > 0.5 {
                        newly_solid[idx] = true;
                        has_new_solid = true;
                    }
                }
            }
        }

        if has_new_solid {
            // 1. Multi-source BFS from fluid border into newly solid cells to
            //    displace trapped ink onto the nearest exterior fluid cell.
            let mut nearest_fluid = vec![usize::MAX; CELLS];
            let mut queue = VecDeque::new();

            for j in 1..NY - 1 {
                let row = j * NX;
                for i in 1..NX - 1 {
                    let idx = row + i;
                    if new_fluid[idx] > 0.5
                        && (newly_solid[idx - 1]
                            || newly_solid[idx + 1]
                            || newly_solid[idx - NX]
                            || newly_solid[idx + NX])
                    {
                        nearest_fluid[idx] = idx;
                        queue.push_back(idx);
                    }
                }
            }

            while let Some(cur) = queue.pop_front() {
                let target = nearest_fluid[cur];
                for nb in [cur - 1, cur + 1, cur - NX, cur + NX] {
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
                    if newly_solid[idx] {
                        let target = nearest_fluid[idx];
                        if target != usize::MAX {
                            for channel in &mut self.ink {
                                channel[target] += channel[idx] * INK_DISPLACE_KEEP;
                            }
                        }
                    }
                }
            }

            // 2. Build outward push velocity halo and positive rim divergence.
            self.build_radial_impulse(
                &newly_solid,
                Some(&new_fluid),
                PUSH_RADIUS,
                PUSH_VELOCITY,
                Some(PUSH_DIVERGENCE),
            );
            self.impulse_steps_total = PUSH_STEPS;
            self.impulse_steps_left = PUSH_STEPS;
        }

        // Zero velocity and ink inside solid cells and recompute fluid neighbor weights.
        self.inv_fluid_neighbors.fill(0.25);

        for j in 1..NY - 1 {
            let row = j * NX;
            for i in 1..NX - 1 {
                let idx = row + i;
                if new_fluid[idx] < 0.5 {
                    self.u[idx] = 0.0;
                    self.v[idx] = 0.0;
                    for channel in &mut self.ink {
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
    }

    /// Removes the current rigid obstacle and launches an inward suction burst
    /// so surrounding fluid and ink rush back into the vacated silhouette.
    pub fn clear_obstacle(&mut self) {
        let mut vacated = vec![false; CELLS];
        let mut has_vacated = false;

        for j in 1..NY - 1 {
            let row = j * NX;
            for i in 1..NX - 1 {
                let idx = row + i;
                if self.fluid_mask[idx] < 0.5 {
                    vacated[idx] = true;
                    has_vacated = true;
                }
            }
        }

        if !has_vacated {
            return;
        }

        // 1. Build inward velocity halo around the vacated silhouette.
        self.build_radial_impulse(&vacated, None, PULL_RADIUS, -PULL_VELOCITY, None);

        // 2. BFS inward from the fluid border into vacated cells so negative
        //    divergence slopes smoothly toward each stroke's centerline.
        let mut depth = vec![u16::MAX; CELLS];
        let mut max_depth = 1u16;
        let mut queue = VecDeque::new();

        for j in 1..NY - 1 {
            let row = j * NX;
            for i in 1..NX - 1 {
                let idx = row + i;
                if vacated[idx]
                    && (!vacated[idx - 1]
                        || !vacated[idx + 1]
                        || !vacated[idx - NX]
                        || !vacated[idx + NX])
                {
                    depth[idx] = 1;
                    queue.push_back(idx);
                }
            }
        }

        while let Some(cur) = queue.pop_front() {
            let next_d = depth[cur] + 1;
            for nb in [cur - 1, cur + 1, cur - NX, cur + NX] {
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
                self.impulse_div[idx] = -PULL_DIVERGENCE * (depth[idx] as f32) * inv_max_depth;
            }
        }

        self.impulse_steps_total = PULL_STEPS;
        self.impulse_steps_left = PULL_STEPS;
        self.fluid_mask.fill(1.0);
        self.inv_fluid_neighbors.fill(0.25);
    }

    /// Populates `impulse_u`, `impulse_v`, and optionally rim `impulse_div` via a
    /// multi-source BFS outward from `seeds`. Positive `velocity` pushes outward;
    /// negative `velocity` pulls inward.
    fn build_radial_impulse(
        &mut self,
        seeds: &[bool],
        passable: Option<&[f32; CELLS]>,
        radius: usize,
        velocity: f32,
        rim_divergence: Option<f32>,
    ) {
        self.impulse_u.fill(0.0);
        self.impulse_v.fill(0.0);
        self.impulse_div.fill(0.0);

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
            for nb in [cur - 1, cur + 1, cur - NX, cur + NX] {
                let x = nb % NX;
                let y = nb / NX;
                if x == 0 || x == NX - 1 || y == 0 || y == NY - 1 {
                    continue;
                }
                if passable.is_none_or(|m| m[nb] > 0.5) && steps[nb] == u16::MAX {
                    origin[nb] = src;
                    steps[nb] = d + 1;
                    queue.push_back(nb);
                }
            }
        }

        let radius_f = radius as f32;
        for j in 1..NY - 1 {
            let row = j * NX;
            for i in 1..NX - 1 {
                let idx = row + i;
                if passable.is_none_or(|m| m[idx] > 0.5)
                    && steps[idx] > 0
                    && steps[idx] != u16::MAX
                {
                    let src = origin[idx] as usize;
                    let sx = src % NX;
                    let sy = src / NX;
                    let dx = (i as isize - sx as isize) as f32;
                    let dy = (j as isize - sy as isize) as f32;
                    let dist = dx.hypot(dy);
                    if dist > 0.0 && dist <= radius_f {
                        let falloff = 1.0 - dist / radius_f;
                        self.impulse_u[idx] = (dx / dist) * velocity * falloff;
                        self.impulse_v[idx] = (dy / dist) * velocity * falloff;
                        if let Some(div) = rim_divergence
                            && dist <= 2.5
                        {
                            self.impulse_div[idx] = div * (1.0 - dist / 2.5);
                        }
                    }
                }
            }
        }
    }

    /// Advances the velocity and RGB ink fields by one 60 Hz simulation step.
    pub fn step(&mut self) {
        self.step_count += 1;
        self.advance_tempo();

        self.until_puff -= 1.0;
        if self.until_puff <= 0.0 {
            self.add_puff();
            let base = MAX_STEPS_BETWEEN_PUFFS
                * (MIN_STEPS_BETWEEN_PUFFS / MAX_STEPS_BETWEEN_PUFFS).powf(self.tempo);
            let jitter = 1.0 + (self.rng.f32() * 2.0 - 1.0) * PUFF_JITTER;
            self.until_puff = base * jitter;
        }

        let div_scale = if self.impulse_steps_left > 0 {
            let weight = self.impulse_steps_left as f32 / self.impulse_steps_total as f32;
            for idx in 0..CELLS {
                let m = self.fluid_mask[idx] * weight;
                self.u0[idx] += self.impulse_u[idx] * m;
                self.v0[idx] += self.impulse_v[idx] * m;
            }
            self.impulse_steps_left -= 1;
            weight
        } else {
            0.0
        };

        add_source_masked(&mut self.u, &self.u0, &self.fluid_mask);
        add_source_masked(&mut self.v, &self.v0, &self.fluid_mask);
        diffuse(Bound::Horizontal, &mut self.u0, &self.u, &self.fluid_mask);
        diffuse(Bound::Vertical, &mut self.v0, &self.v, &self.fluid_mask);
        project(
            &mut self.u0,
            &mut self.v0,
            &mut self.u,
            &mut self.v,
            &self.fluid_mask,
            &self.inv_fluid_neighbors,
            &self.impulse_div,
            0.5 * div_scale,
        );
        advect(
            Bound::Horizontal,
            &mut self.u,
            &self.u0,
            &self.u0,
            &self.v0,
            &self.fluid_mask,
        );
        advect(
            Bound::Vertical,
            &mut self.v,
            &self.v0,
            &self.u0,
            &self.v0,
            &self.fluid_mask,
        );
        project(
            &mut self.u,
            &mut self.v,
            &mut self.u0,
            &mut self.v0,
            &self.fluid_mask,
            &self.inv_fluid_neighbors,
            &self.impulse_div,
            0.5 * div_scale,
        );

        // DIFFUSION == 0: add source into ink, copy into ink0 + set_bounds, then
        // advect & fade all 3 channels in one fused pass.
        for c in 0..3 {
            add_source_masked(&mut self.ink[c], &self.ink0[c], &self.fluid_mask);
            self.ink0[c].copy_from_slice(&*self.ink[c]);
            set_bounds(Bound::Scalar, &mut self.ink0[c]);
        }
        advect_and_fade_ink(
            &mut self.ink,
            &self.ink0,
            &self.u,
            &self.v,
            &self.fluid_mask,
        );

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
        let index = pick_color(&mut self.rng, self.step_count, &self.last_puff);
        self.last_puff[index] = self.step_count;
        let color = PUFF_COLORS[index];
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

fn diffuse(b: Bound, x: &mut [f32; CELLS], x0: &[f32; CELLS], fluid_mask: &[f32; CELLS]) {
    let a = DT * VISCOSITY * GRID_SCALE * GRID_SCALE;
    lin_solve(b, x, x0, a, 1.0 / (1.0 + 4.0 * a), fluid_mask);
}

/// Enforces incompressibility on `(u, v)` by solving for pressure `p` from
/// velocity divergence `div` and subtracting its gradient, honoring interior
/// rigid obstacles with zero-flux Neumann boundary conditions.
#[allow(clippy::too_many_arguments)]
fn project(
    u: &mut [f32; CELLS],
    v: &mut [f32; CELLS],
    p: &mut [f32; CELLS],
    div: &mut [f32; CELLS],
    fluid_mask: &[f32; CELLS],
    inv_fluid_neighbors: &[f32; CELLS],
    impulse_div: &[f32; CELLS],
    div_scale: f32,
) {
    let h = 1.0 / GRID_SCALE;
    let neg_half_h = f32x8::splat(-0.5 * h);
    let half_inv_h = f32x8::splat(0.5 / h);
    let vdiv_scale = f32x8::splat(div_scale);
    let zero = f32x8::splat(0.0);
    let one = f32x8::splat(1.0);

    for j in 1..NY - 1 {
        let row = j * NX;
        let mut idx = row + 1;
        let end = row + NX - 1;
        while idx < end {
            let fluid_c = load8(fluid_mask, idx);
            let mut d = neg_half_h
                * (load8(u, idx + 1) - load8(u, idx - 1) + load8(v, idx + NX) - load8(v, idx - NX));
            if div_scale != 0.0 {
                d += load8(impulse_div, idx) * vdiv_scale;
            }
            store8(div, idx, d * fluid_c);
            store8(p, idx, zero);
            idx += 8;
        }
    }

    set_bounds(Bound::Scalar, div);
    set_bounds(Bound::Scalar, p);
    lin_solve(Bound::Scalar, p, div, 1.0, 1.0, inv_fluid_neighbors);

    for j in 1..NY - 1 {
        let row = j * NX;
        let mut idx = row + 1;
        let end = row + NX - 1;
        while idx < end {
            let fluid_c = load8(fluid_mask, idx);
            let p_c = load8(p, idx);
            // Solid neighbors hold p = 0; substituting p_c enforces dp/dn = 0 at obstacle faces.
            let p_r = load8(p, idx + 1) + (one - load8(fluid_mask, idx + 1)) * p_c;
            let p_l = load8(p, idx - 1) + (one - load8(fluid_mask, idx - 1)) * p_c;
            let p_d = load8(p, idx + NX) + (one - load8(fluid_mask, idx + NX)) * p_c;
            let p_u = load8(p, idx - NX) + (one - load8(fluid_mask, idx - NX)) * p_c;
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
    fluid_mask: &[f32; CELLS],
) {
    let dt0 = f32x8::splat(DT * GRID_SCALE);
    for j in 1..NY - 1 {
        let row = j * NX;
        let j_f = j as f32;
        let mut i = 1;
        while i < NX - 1 {
            let idx = row + i;
            let bt = backtrace(i as f32, j_f, load8(u, idx), load8(v, idx), dt0);
            store8(d, idx, bilinear_gather(d0, &bt) * load8(fluid_mask, idx));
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
    fluid_mask: &[f32; CELLS],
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
            let fade_mask = vfade * load8(fluid_mask, idx);
            for c in 0..3 {
                let val = bilinear_gather(&ink0[c], &bt) * fade_mask;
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

fn pick_color(rng: &mut fastrand::Rng, step: u64, last_puff: &[u64; PUFF_COLORS.len()]) -> usize {
    let weights = last_puff.map(|last| step - last);
    let total = weights.iter().sum::<u64>();
    if total == 0 {
        // Warmup puffs all happen before the first simulation step.
        return rng.usize(..weights.len());
    }
    let ticket = rng.u64(..total);
    let mut end = 0;
    for (index, weight) in weights.into_iter().enumerate() {
        end += weight;
        if ticket < end {
            return index;
        }
    }
    unreachable!("ticket is below the total weight")
}

fn filled_field(val: f32) -> Box<[f32; CELLS]> {
    vec![val; CELLS].into_boxed_slice().try_into().unwrap()
}

fn zero_field() -> Box<[f32; CELLS]> {
    filled_field(0.0)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn rect_mask(x0: usize, y0: usize, x1: usize, y1: usize) -> Box<[bool; WIDTH * HEIGHT]> {
        let mut mask: Box<[bool; WIDTH * HEIGHT]> = vec![false; WIDTH * HEIGHT]
            .into_boxed_slice()
            .try_into()
            .unwrap();
        for y in y0..y1 {
            for x in x0..x1 {
                mask[y * WIDTH + x] = true;
            }
        }
        mask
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
        // Place bright ink directly around the obstacle after settling it.
        for _ in 0..20 {
            sim.step();
        }
        for y in 18..46 {
            for x in 242..270 {
                if !mask[y * WIDTH + x] {
                    let idx = (y + 1) * NX + (x + 1);
                    sim.ink[1][idx] = 2.0;
                }
            }
        }

        sim.clear_obstacle();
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
        let center_idx = (32 + 1) * NX + (256 + 1);
        assert!(
            sim.ink[1][center_idx] > 0.1,
            "expected ink to be pulled into vacated center, got {}",
            sim.ink[1][center_idx]
        );
        assert!(sim.u.iter().all(|v| v.is_finite()));
        assert!(sim.v.iter().all(|v| v.is_finite()));
    }

    #[test]
    fn warmup_and_first_puff_are_uniform() {
        let mut rng = fastrand::Rng::with_seed(42);
        for step in [0, 1] {
            let mut counts = [0; PUFF_COLORS.len()];
            for _ in 0..6000 {
                counts[pick_color(&mut rng, step, &[0; PUFF_COLORS.len()])] += 1;
            }
            assert!(counts.iter().all(|n| (850..1150).contains(n)));
        }
    }

    #[test]
    fn older_colors_are_favored_but_repeats_remain_possible() {
        let mut rng = fastrand::Rng::with_seed(42);
        let mut last_puff = [0; PUFF_COLORS.len()];
        last_puff[0] = 9;
        // One step since the last puff versus ten for each other color.
        let repeats = (0..5100)
            .filter(|_| pick_color(&mut rng, 10, &last_puff) == 0)
            .count();
        assert!((60..140).contains(&repeats));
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
