// Shared constants and helpers for the battle simulation.
// World coordinates are panel pixels: x across, y = the screen row of a unit's feet.

export const W = 512;
export const H = 64;
/** Screen row where the ground meets the sky. */
export const HORIZON = 12;

export type Team = 0 | 1;

export const clamp = (v: number, a: number, b: number) => (v < a ? a : v > b ? b : v);
export const rnd = (a = 0, b = 1) => a + Math.random() * (b - a);
export const chance = (p: number) => Math.random() < p;
export const pick = <T>(a: readonly T[]): T => a[Math.floor(Math.random() * a.length)];

/** Perspective: 1 at the front edge, shrinking toward the horizon. */
export const scaleAt = (y: number) => clamp((y - HORIZON) / (H - 1 - HORIZON), 0.12, 1);
/** Standing soldier height in pixels at a depth. */
export const bodyH = (y: number) => Math.round(4.5 + 8 * scaleAt(y));
/** Direction a team advances in. */
export const dirOf = (team: Team) => (team === 0 ? 1 : -1);

/** Distance on the ground plane; depth rows count more since they are compressed. */
export const groundDist = (ax: number, ay: number, bx: number, by: number) => Math.hypot(ax - bx, (ay - by) * 2.2);

// Colours are packed ABGR, matching a little-endian Uint32 view of ImageData.
export const rgb = (r: number, g: number, b: number) =>
  (0xff000000 | (clamp(b | 0, 0, 255) << 16) | (clamp(g | 0, 0, 255) << 8) | clamp(r | 0, 0, 255)) >>> 0;
export const hex = (s: string) => rgb(parseInt(s.slice(1, 3), 16), parseInt(s.slice(3, 5), 16), parseInt(s.slice(5, 7), 16));
export const cr = (c: number) => c & 255;
export const cg = (c: number) => (c >>> 8) & 255;
export const cb = (c: number) => (c >>> 16) & 255;
export const shade = (c: number, f: number) => rgb(cr(c) * f, cg(c) * f, cb(c) * f);
export const mix = (a: number, b: number, t: number) =>
  rgb(cr(a) + (cr(b) - cr(a)) * t, cg(a) + (cg(b) - cg(a)) * t, cb(a) + (cb(b) - cb(a)) * t);
