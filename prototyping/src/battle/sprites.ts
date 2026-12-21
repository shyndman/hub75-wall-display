import { hex, scaleAt, shade } from "./core";
import { RUN_CYCLE } from "./cycles/run";
import type { Frame } from "./frame";

export interface Palette {
  helmet: number;
  skin: number;
  coat: number;
  coatDark: number;
  legs: number;
  boots: number;
  gun: number;
  tracer: number;
  tank: number;
  tankHi: number;
  tankLo: number;
  camo: number | null;
  insignia: number;
  marker: number;
}

export const PALETTES: [Palette, Palette] = [
  // US: warm olive drab.
  {
    helmet: hex("#4a5022"),
    skin: hex("#d8a07a"),
    coat: hex("#6a5630"),
    coatDark: hex("#4a3b20"),
    legs: hex("#4f4428"),
    boots: hex("#2c2216"),
    gun: hex("#3a2a1a"),
    tracer: hex("#ff6a3a"),
    tank: hex("#5c5f33"),
    tankHi: hex("#7d8147"),
    tankLo: hex("#3b3d21"),
    camo: null,
    insignia: hex("#e8e8e0"),
    marker: hex("#b25bd6"),
  },
  // German: cool field grey, whitewashed armour.
  {
    helmet: hex("#2c3432"),
    skin: hex("#d8a07a"),
    coat: hex("#46524f"),
    coatDark: hex("#323a38"),
    legs: hex("#3a4240"),
    boots: hex("#1c1c1c"),
    gun: hex("#211c18"),
    tracer: hex("#d8ff6a"),
    tank: hex("#5d6261"),
    tankHi: hex("#7c8281"),
    tankLo: hex("#3a3e3d"),
    camo: hex("#c4c9c6"),
    insignia: hex("#111111"),
    marker: hex("#e2452c"),
  },
];

export type Pose = "stand" | "aim" | "walk" | "run" | "crouch" | "prone" | "crawl" | "mg" | "climb" | "throw" | "sit" | "build" | "dead" | "tumble";

/** Column of a template the body is centred on: the mean x of helmet and coat pixels. */
const anchors = new Map<string[], number>();
function anchorOf(rows: string[]) {
  let a = anchors.get(rows);
  if (a === undefined) {
    let sum = 0;
    let n = 0;
    rows.forEach((r) => [...r].forEach((c, x) => "hcd".includes(c) && ((sum += x), n++)));
    a = Math.round(n ? sum / n : rows[0].length / 2);
    anchors.set(rows, a);
  }
  return a;
}

/** Draw a baked body-part template (see tools/bake_cycle.py) with feet on row fy. */
function drawTemplate(f: Frame, rows: string[], fx: number, fy: number, facing: number, p: Palette, z: number) {
  const colours: Record<string, number> = { h: p.helmet, s: p.skin, c: p.coat, d: p.coatDark, l: p.legs, b: p.boots, g: p.gun };
  const ax = anchorOf(rows);
  const top = fy - rows.length + 1;
  rows.forEach((r, j) => {
    for (let i = 0; i < r.length; i++) {
      const c = colours[r[i]];
      if (c !== undefined) f.plot(fx + (i - ax) * facing, top + j, c, z);
    }
  });
}

const FLASH_HOT = hex("#fff6c8");
const FLASH = hex("#ffb23a");

/**
 * A soldier whose feet stand at (x, y), drawn from parameters so any pixel
 * height from ~4 (far) to ~11 (front) looks consistent.
 * `phase` drives animation: stride frames for walking (one per quarter
 * stride), seconds for a seated soldier's `habit` (1 eats, 2 smokes).
 * Returns the muzzle position when holding a rifle level (the face when seated).
 */
export function drawSoldier(
  f: Frame,
  x: number,
  y: number,
  lift: number,
  h: number,
  pose: Pose,
  phase: number,
  facing: number,
  p: Palette,
  flash: boolean,
  habit = 0,
): [number, number] {
  const z = y;
  const fx = Math.round(x);
  const fy = Math.round(y) - 1 - Math.round(lift);
  const dark = pose === "dead";
  const coat = dark ? shade(p.coat, 0.72) : p.coat;
  const coatDark = dark ? shade(p.coatDark, 0.72) : p.coatDark;
  const legs = dark ? shade(p.legs, 0.72) : p.legs;

  if (pose === "prone" || pose === "crawl" || pose === "mg" || pose === "dead") {
    const len = Math.max(3, Math.round(h * 0.9));
    const thick = h >= 9 ? 2 : 1;
    const back = fx - facing * Math.floor(len / 2);
    for (let i = 0; i < len; i++) {
      const cx = back + facing * i;
      const t = i / (len - 1);
      const c = t < 0.12 ? p.boots : t < 0.5 ? legs : coat;
      const wiggle = pose === "crawl" && t < 0.5 && Math.sin(phase + i) > 0.6 ? 1 : 0;
      for (let r = 0; r < thick; r++) f.plot(cx, fy - r - wiggle, r === thick - 1 && t >= 0.5 ? coatDark : c, z);
    }
    const head = back + facing * len;
    f.plot(head, fy - thick + 1, p.helmet, z);
    if (thick === 2) f.plot(head, fy, p.skin, z);
    if (pose !== "dead") {
      // An MG is longer, on a bipod.
      const gl = Math.max(2, Math.round(h * (pose === "mg" ? 0.55 : 0.3)));
      for (let i = 1; i <= gl; i++) f.plot(head + facing * i, fy - thick + 1, p.gun, z);
      if (pose === "mg" && thick === 2) f.plot(head + facing * (gl - 1), fy, p.gun, z);
      if (flash) {
        f.plot(head + facing * (gl + 1), fy - thick + 1, FLASH_HOT, z + 0.1);
        f.plot(head + facing * (gl + 2), fy - thick + 1, FLASH, z + 0.1);
      }
      return [head + facing * (gl + 1), fy - thick + 1];
    }
    return [head, fy];
  }

  const run = pose === "run" ? RUN_CYCLE[h] : undefined;
  if (run) {
    drawTemplate(f, run[Math.floor(phase) & 7], fx, fy, facing, p, z);
    return [fx + facing * Math.ceil(h * 0.5), fy - Math.round(h * 0.6)];
  }

  if (pose === "sit") {
    // Back to the cover, legs out, rifle propped beside.
    const headS = h >= 8 ? 2 : 1;
    const tw = h >= 6 ? 2 : 1;
    const col = (i: number) => fx + facing * i;
    const front = col(tw - 1);
    const legLen = Math.max(2, Math.round(h * 0.35));
    const torso = Math.max(2, Math.round(h * 0.38));
    f.line(front, fy, front + facing * legLen, fy, legs, z);
    f.plot(front + facing * legLen, fy, p.boots, z);
    if (h >= 9) f.plot(front + facing * Math.ceil(legLen / 2), fy - 1, legs, z);
    const shoulder = fy - torso;
    for (let r = shoulder; r < fy; r++) for (let i = 0; i < tw; i++) f.plot(col(i), r, i === 0 && tw === 2 ? coatDark : coat, z);
    const headTop = shoulder - headS;
    f.plot(front, headTop, p.helmet, z);
    if (headS === 2) {
      f.plot(col(0), headTop, p.helmet, z);
      f.plot(col(0), headTop + 1, shade(p.helmet, 0.8), z);
      f.plot(front, headTop + 1, p.skin, z);
    }
    f.line(col(0) - facing, fy, col(0) - facing, fy - Math.round(h * 0.6), p.gun, z);
    const face: [number, number] = [front + facing, headTop + headS - 1];
    if (habit === 1 && Math.floor(phase * 1.5) % 3 === 0) {
      f.plot(front + facing, shoulder, coat, z);
      f.plot(face[0], face[1], hex("#c8a060"), z + 0.1);
    }
    if (habit === 2 && Math.sin(phase * 1.3) > 0.3) f.plot(face[0], face[1], hex("#ff6a2a"), z + 0.1);
    return face;
  }

  if (pose === "tumble") {
    const len = Math.max(3, Math.round(h * 0.75));
    const cy = fy - len / 2;
    const dx = Math.cos(phase) * len * 0.5;
    const dy = Math.sin(phase) * len * 0.5;
    f.line(fx - dx, cy - dy, fx + dx, cy + dy, coat, z);
    if (h >= 9) f.line(fx - dx + 1, cy - dy, fx + dx + 1, cy + dy, coatDark, z);
    f.plot(fx + dx, cy + dy, p.helmet, z);
    return [fx, fy];
  }

  const headS = h >= 8 ? 2 : 1;
  const tw = h >= 6 ? 2 : 1;
  const col = (i: number) => fx + facing * i;
  const front = col(tw - 1);
  let legLen = Math.max(1, Math.round(h * 0.4));
  const torso = Math.max(1, h - headS - legLen);
  const crouched = pose === "crouch" || pose === "build";
  if (crouched) legLen = Math.max(1, Math.round(legLen * 0.45));
  // Walk cycle: 0 and 2 are contact frames (feet apart, body dips), 1 and 3 passing.
  const striding = pose === "walk" || pose === "run";
  const frame = Math.floor(phase) & 3;
  const hip = fy - legLen + (striding && frame % 2 === 0 && h >= 8 ? 1 : 0);
  const shoulder = hip - torso + 1;

  // Legs.
  if (crouched) {
    f.line(front, hip + 1, front + facing, hip + 1, legs, z);
    f.line(front + facing, hip + 1, front + facing, fy, legs, z);
    f.plot(front + facing, fy, p.boots, z);
    f.line(col(0), hip + 1, col(0), fy, legs, z);
    f.plot(col(0) - facing, fy, p.boots, z);
  } else if (striding) {
    // The far leg is darker so the alternation reads; it is drawn first.
    const run = pose === "run";
    const far = shade(legs, 0.7);
    const top = hip + 1;
    if (frame % 2 === 0) {
      // Contact: one foot planted ahead, the other pushing off behind.
      const spread = Math.max(1, Math.round((fy - top + 1) * (run ? 0.6 : 0.45)));
      const lead: [number, number] = [front, front + facing * spread];
      const trail: [number, number] = [col(0), col(0) - facing * spread];
      const [first, second] = frame === 0 ? [lead, trail] : [trail, lead];
      f.line(first[0], top, first[1], fy, far, z);
      f.line(second[0], top, second[1], fy, legs, z);
      f.plot(first[1], fy, p.boots, z);
      f.plot(second[1], fy, p.boots, z);
    } else {
      // Passing: weight on a straight leg, the other knee swinging through.
      const knee = top + Math.max(0, Math.floor((fy - top) / 2));
      const kick = run ? 2 : 1;
      const footX = col(0) - facing * (run ? 1 : 0);
      const swingFar = frame === 3;
      const swing = () => {
        f.line(front, top, front + facing, knee, swingFar ? far : legs, z);
        f.line(front + facing, knee, footX, fy - kick, swingFar ? far : legs, z);
        f.plot(footX, fy - kick, p.boots, z);
      };
      const support = () => {
        f.line(col(0), top, col(0), fy, swingFar ? legs : far, z);
        f.plot(col(0), fy, p.boots, z);
      };
      if (swingFar) {
        swing();
        support();
      } else {
        support();
        swing();
      }
    }
  } else if (pose === "climb") {
    f.line(front, hip + 1, front + facing, hip + 1 + Math.floor(legLen / 2), legs, z);
    f.line(col(0), hip + 1, col(0) - facing, fy, legs, z);
    f.plot(col(0) - facing, fy, p.boots, z);
  } else {
    f.line(col(0), hip + 1, col(0), fy, legs, z);
    f.line(front, hip + 1, front, fy, legs, z);
    f.plot(col(0), fy, p.boots, z);
    f.plot(front, fy, p.boots, z);
  }

  // Torso, leaning forward a touch when running.
  const lean = pose === "run" && torso >= 3 ? facing : 0;
  for (let r = shoulder; r <= hip; r++) {
    const dx = r < shoulder + torso / 2 ? lean : 0;
    for (let i = 0; i < tw; i++) f.plot(col(i) + dx, r, i === 0 && tw === 2 ? coatDark : coat, z);
  }

  // Head: helmet over face.
  const headTop = shoulder - headS;
  if (headS === 2) {
    f.plot(col(0) + lean, headTop, p.helmet, z);
    f.plot(col(1) + lean, headTop, p.helmet, z);
    f.plot(col(0) + lean, headTop + 1, shade(p.helmet, 0.8), z);
    f.plot(col(1) + lean, headTop + 1, p.skin, z);
  } else {
    f.plot(front + lean, headTop, p.helmet, z);
  }

  // Rifle.
  const gl = Math.max(2, Math.round(h * 0.45));
  const gunRow = shoulder + (headS === 2 ? 1 : 0);
  if (pose === "build") {
    // Kneeling, heaving a sandbag into place.
    const bag = hex("#9c8558");
    const by = hip - (Math.floor(phase * 2) % 2);
    f.line(front, shoulder + 1, front + facing, by, coat, z);
    f.plot(front + facing * 2, by, bag, z);
    f.plot(front + facing * 2, by + 1, bag, z);
    return [front + facing * 2, by];
  }
  if (pose === "aim" || crouched) {
    for (let i = 1; i <= gl; i++) f.plot(front + facing * i, gunRow, p.gun, z);
    const mx = front + facing * (gl + 1);
    if (flash) {
      f.plot(mx, gunRow, FLASH_HOT, z + 0.1);
      f.plot(mx + facing, gunRow, FLASH, z + 0.1);
      if (h >= 8) {
        f.plot(mx, gunRow - 1, FLASH, z + 0.1);
        f.plot(mx, gunRow + 1, FLASH, z + 0.1);
      }
    }
    return [mx, gunRow];
  }
  if (pose === "throw") {
    f.line(col(0), shoulder, col(0) - facing, shoulder - 2, coat, z);
    f.plot(col(0) - facing, shoulder - 3, p.boots, z);
    return [col(0), shoulder - 3];
  }
  // Running: rifle held across the chest. Otherwise slung on the back, muzzle up.
  if (pose === "run" && h >= 7) f.line(front + facing, hip - 1, front + facing * 2 + lean, shoulder - 1, p.gun, z);
  else if (h >= 7) f.line(col(0) - facing, shoulder - 1, col(0) - facing, hip - 1, p.gun, z);
  else f.plot(col(0) - facing, shoulder, p.gun, z);
  // Arms swing against the legs on contact frames.
  if (striding && h >= 8 && frame % 2 === 0) {
    const ax = frame === 0 ? front + facing : col(0) - facing;
    f.line(frame === 0 ? front : col(0), shoulder + 1, ax, shoulder + 2 + (pose === "run" ? 0 : 1), coatDark, z);
  }
  return [front + facing * 2, gunRow];
}

/** Tiny white "!" above a soldier who is shouting. */
export function drawShout(f: Frame, x: number, top: number, t: number) {
  if (Math.floor(t * 10) % 2) return;
  const c = hex("#ffffff");
  f.plot(x, top - 3, c, 999);
  f.plot(x, top - 2, c, 999);
}

const hash = (a: number, b: number) => {
  let h = (a * 374761393 + b * 668265263) | 0;
  h = (h ^ (h >>> 13)) * 1274126177;
  return (h ^ (h >>> 16)) >>> 0;
};

export interface TankLook {
  facing: number;
  turretFacing: number;
  recoil: number;
  tread: number;
  dead: boolean;
  turretGone: boolean;
  elev: number;
  flash: boolean;
  /** Pixels the hull rides up while climbing an obstacle. */
  lift: number;
}

/**
 * Tank at ground point (x, y). Drawn by sampling a part layout in tank-local
 * units for each screen pixel, so it scales cleanly with depth.
 */
export function drawTank(f: Frame, x: number, y: number, p: Palette, look: TankLook): [number, number] {
  const k = scaleAt(y);
  // Up on top of something it is crushing: draw over it.
  const z = y + (look.lift > 0.5 ? 3 : 0);
  const fy = Math.round(y) - 1 - Math.round(look.lift);
  const len = 40 * k;
  const tall = 16 * k;
  const x0 = Math.floor(x - len / 2 - 22 * k);
  const x1 = Math.ceil(x + len / 2 + 22 * k);
  const dim = look.dead ? 0.42 : 1;
  const col = (c: number) => (dim === 1 ? c : shade(c, dim));

  for (let sy = fy - Math.ceil(tall); sy <= fy; sy++) {
    for (let sx = x0; sx <= x1; sx++) {
      const row = (fy - sy) / k;
      const lx = ((sx - x) * look.facing) / k;
      let c = 0;

      if (row < 4 && Math.abs(lx) <= (row < 1 ? 15 : 18)) {
        // Tracks with road wheels rolling past.
        const wheel = (Math.floor(lx - look.tread + 100) % 5 + 5) % 5;
        c = row >= 1 && row < 3 && wheel === 0 ? hex("#55524a") : hex("#25231f");
      } else if (row >= 4 && row < 8) {
        const frontEdge = row < 6 ? 17 : row < 7 ? 15 : 12;
        if (lx >= -19 && lx <= frontEdge) {
          c = row >= 7 ? p.tankHi : row < 5 ? p.tankLo : p.tank;
          if (p.camo && hash(Math.floor(lx / 3), Math.floor(row / 2)) % 3 === 0) c = p.camo;
          if (k > 0.55 && row >= 5 && row < 6.5 && lx > -4 && lx < -1) c = p.insignia;
        }
      }

      if (!look.turretGone && row >= 8) {
        const tx = ((sx - x) * look.turretFacing) / k + look.recoil * 0.3;
        if (row < 12 && tx >= -8 && tx <= (row < 11 ? 7 : 5)) {
          c = row >= 11 ? p.tankHi : p.tank;
          if (p.camo && hash(Math.floor(tx / 3) + 7, Math.floor(row / 2)) % 3 === 0) c = p.camo;
        } else if (row >= 12 && row < 13.5 && tx >= -5 && tx <= -2) {
          c = p.tankLo;
        }
      }

      if (c) f.plot(sx, sy, col(c), z);
    }
  }

  // Barrel, angled by elevation, pulled back by recoil.
  if (look.turretGone) return [x, fy];
  const bl = (16 - look.recoil) * k;
  const bx0 = x + look.turretFacing * 7 * k;
  const by0 = fy - 9.5 * k;
  const bx1 = bx0 + look.turretFacing * bl * Math.cos(look.elev);
  const by1 = by0 - bl * Math.sin(look.elev);
  f.line(bx0, by0, bx1, by1, col(p.tankLo), z + 0.05);
  if (k > 0.7) f.line(bx0, by0 + 1, bx1 - look.turretFacing, by1 + 1, col(p.tankLo), z + 0.05);
  if (look.flash) {
    f.plot(bx1 + look.turretFacing, by1, FLASH_HOT, z + 0.1);
    f.plot(bx1 + look.turretFacing * 2, by1, FLASH, z + 0.1);
    f.plot(bx1 + look.turretFacing, by1 - 1, FLASH, z + 0.1);
    f.plot(bx1 + look.turretFacing, by1 + 1, FLASH, z + 0.1);
  }
  return [bx1, by1];
}

/** Field gun with shield, wheel and trail. Returns the muzzle point. */
export function drawGun(f: Frame, x: number, y: number, facing: number, elev: number, recoil: number, p: Palette, dead: boolean): [number, number] {
  const k = scaleAt(y);
  const z = y;
  const fy = Math.round(y) - 1;
  const dim = dead ? 0.45 : 1;
  const metal = shade(p.tank, dim);
  const dark = shade(hex("#222222"), dim);

  f.line(x, fy - 2 * k, x - facing * 13 * k, fy, dark, z - 0.2);
  const r = Math.max(1.5, 3 * k);
  for (let j = -Math.ceil(r); j <= r; j++)
    for (let i = -Math.ceil(r); i <= r; i++) {
      const d = Math.hypot(i, j);
      if (d <= r) f.plot(x + i, fy - r + j, d > r - 1.2 ? dark : metal, z);
    }
  f.rect(Math.round(x + facing * 2 * k), Math.round(fy - 9 * k), Math.max(1, Math.round(2 * k)), Math.max(2, Math.round(7 * k)), metal, z + 0.1);

  const bl = (15 - recoil * 3) * k;
  const bx0 = x + facing * 1 * k;
  const by0 = fy - 5 * k;
  const bx1 = bx0 + facing * bl * Math.cos(elev);
  const by1 = by0 - bl * Math.sin(elev);
  f.line(bx0, by0, bx1, by1, shade(p.tankLo, dim), z + 0.05);
  if (k > 0.7) f.line(bx0, by0 + 1, bx1, by1 + 1, shade(p.tankLo, dim), z + 0.05);
  return [bx1, by1];
}
