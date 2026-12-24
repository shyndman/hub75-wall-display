//! Tempo-modulated ink puff emitter with elapsed-step colour weighting.
//!
//! Spawns swirling radial ink puffs into the fluid solver's source buffers at
//! variable cadence driven by an asymmetric random walk, biasing palette picks
//! toward colours that have been off-screen longest without scanning pixels.

use std::f32::consts::TAU;

use crate::obstacle::ObstacleField;
use crate::sim::{CELLS, HEIGHT, NX, NY, WIDTH};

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
const TEMPO_LOW_BIAS_THRESHOLD: f32 = 0.15;
const TEMPO_HIGH_BIAS_THRESHOLD: f32 = 0.85;
const TEMPO_ACCEL_MIN_SCALE: f32 = 0.3;
const TEMPO_ACCEL_SCALE_SPAN: f32 = 0.7;

const PUFF_COLORS: [[f32; 3]; 6] = [
    [255.0, 80.0, 0.0],  // orange
    [0.0, 200.0, 255.0], // cyan
    [255.0, 0.0, 150.0], // magenta
    [255.0, 255.0, 0.0], // yellow
    [0.0, 255.0, 80.0],  // lime
    [0.0, 15.0, 145.0],  // navy
];

/// Stateful puff scheduler owning the RNG, tempo walk, and per-colour recency clock.
pub(crate) struct PuffEmitter {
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

impl PuffEmitter {
    /// Creates a seeded emitter starting at step 0 with uniform colour timestamps.
    pub(crate) fn new(seed: u64) -> Self {
        let mut rng = fastrand::Rng::with_seed(seed);
        let swirl_sign = if rng.bool() { 1.0 } else { -1.0 };
        let tempo = rng.f32();
        let mut emitter = Self {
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
        emitter.reroll_tempo_accel();
        emitter
    }

    /// Advances the step clock and tempo walk, spawning a puff whenever due.
    pub(crate) fn step(
        &mut self,
        u0: &mut [f32; CELLS],
        v0: &mut [f32; CELLS],
        ink0: &mut [Box<[f32; CELLS]>; 3],
        obstacle: &ObstacleField,
    ) {
        self.step_count += 1;
        self.advance_tempo();

        self.until_puff -= 1.0;
        if self.until_puff <= 0.0 {
            self.emit_puff(u0, v0, ink0, obstacle);
            let base = MAX_STEPS_BETWEEN_PUFFS
                * (MIN_STEPS_BETWEEN_PUFFS / MAX_STEPS_BETWEEN_PUFFS).powf(self.tempo);
            let jitter = 1.0 + (self.rng.f32() * 2.0 - 1.0) * PUFF_JITTER;
            self.until_puff = base * jitter;
        }
    }

    /// Injects one swirling coloured puff at a random interior location.
    pub(crate) fn emit_puff(
        &mut self,
        u0: &mut [f32; CELLS],
        v0: &mut [f32; CELLS],
        ink0: &mut [Box<[f32; CELLS]>; 3],
        obstacle: &ObstacleField,
    ) {
        let cx = self.random_axis_coord(WIDTH);
        let cy = self.random_axis_coord(HEIGHT);
        self.emit_puff_at(cx, cy, u0, v0, ink0, obstacle);
    }

    /// Injects one swirling coloured puff centered at grid coordinates `(cx, cy)`.
    pub(crate) fn emit_puff_at(
        &mut self,
        cx: isize,
        cy: isize,
        u0: &mut [f32; CELLS],
        v0: &mut [f32; CELLS],
        ink0: &mut [Box<[f32; CELLS]>; 3],
        obstacle: &ObstacleField,
    ) {
        let radius = (PUFF_MIN_RADIUS + self.rng.f32() * PUFF_RADIUS_SPAN).floor() as isize;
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
                if !obstacle.is_fluid(idx) {
                    continue;
                }
                let falloff = (1.0 - dist / radius_f) * PUFF_DENSITY;
                for c in 0..3 {
                    ink0[c][idx] += (color[c] * falloff) / 255.0;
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
                u0[idx] += (nx - ny * swirl) * speed;
                v0[idx] += (ny + nx * swirl) * speed;
            }
        }
    }

    #[cfg(test)]
    pub(crate) fn delay_next_puff(&mut self, steps: f32) {
        self.until_puff = steps;
    }

    fn random_axis_coord(&mut self, extent: usize) -> isize {
        let span = extent as f32;
        1 + (span * 0.5 + (self.rng.f32() - 0.5) * span * PUFF_SPAWN_SPAN).floor() as isize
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
        let dir = if self.tempo < TEMPO_LOW_BIAS_THRESHOLD {
            1.0
        } else if self.tempo > TEMPO_HIGH_BIAS_THRESHOLD {
            -1.0
        } else if self.rng.bool() {
            1.0
        } else {
            -1.0
        };
        let mag =
            (TEMPO_ACCEL_MIN_SCALE + self.rng.f32() * TEMPO_ACCEL_SCALE_SPAN) * TEMPO_MAX_ACCEL;
        self.tempo_accel = dir * mag;
        self.tempo_phase_steps = self.rng.u32(TEMPO_MIN_PHASE_STEPS..=TEMPO_MAX_PHASE_STEPS);
    }
}

/// Selects a puff colour weighted directly by elapsed simulation steps since each
/// colour was last spawned, falling back to a uniform draw when all weights are
/// zero (warmup puffs before the first simulation step).
fn pick_color(rng: &mut fastrand::Rng, step: u64, last_puff: &[u64; PUFF_COLORS.len()]) -> usize {
    let weights = last_puff.map(|last| step - last);
    let total = weights.iter().sum::<u64>();
    if total == 0 {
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

#[cfg(test)]
mod tests {
    use super::*;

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
}
