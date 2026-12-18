import { H, HORIZON, W, bodyH, clamp, dirOf, groundDist, hex, mix, rnd, scaleAt, type Team } from "./core";
import type { Frame } from "./frame";
import { WALK_TOP } from "./terrain";
import type { Soldier } from "./units";
import type { World } from "./world";

interface Look {
  /** Length in pixels during the overhead pass. */
  len: number;
  /** Fuselage centre row and half-height at its widest. */
  cy: number;
  r: number;
  /** Wing root, as fractions of length from the nose. */
  wing: [number, number];
  /** Row the near wing's tip reaches, hanging down into the picture. */
  tip: number;
  /** Over-the-top speed and far-pass speed, pixels per second. */
  speed: number;
  farSpeed: number;
}

const LOOKS: Record<"fighter" | "transport", Look> = {
  transport: { len: 200, cy: 14, r: 8, wing: [0.27, 0.49], tip: H + 14, speed: 110, farSpeed: 22 },
  fighter: { len: 120, cy: 11, r: 6, wing: [0.2, 0.46], tip: H + 10, speed: 190, farSpeed: 34 },
};

/** Underside colours: US neutral grey, German pale blue. */
const BELLY: [number, number] = [hex("#8c9092"), hex("#90a8ba")];
const BELLY_DARK: [number, number] = [hex("#474b4e"), hex("#4a5866")];
const OUTLINE = hex("#24262a");
const STRIPE_W = hex("#e6e6e0");
const STRIPE_B = hex("#1a1a1a");
const PROP = hex("#d8d8d0");
const STAR_BLUE = hex("#23305a");

/**
 * A plane. It is first seen far off, a speck crossing the sky above the
 * horizon; it turns out of sight, then comes back low right over the camera:
 * a huge belly filling the top of the screen. Fighters strafe on that pass;
 * transports drop supply crates.
 */
export class Plane {
  x: number;
  done = false;
  private phase: "far" | "gap" | "over" = "far";
  private gapT = rnd(5, 9);
  private readonly look: Look;
  private readonly farY = rnd(5, 9);
  private drops: number[];
  private shotT = 0;
  private strafing = false;

  constructor(
    readonly kind: "fighter" | "transport",
    readonly team: Team,
    /** Direction of the overhead pass; the far pass goes the other way. */
    readonly facing: number,
    /** Ground row strafed, or where crates come down. */
    readonly groundY: number,
    readonly x0: number,
    readonly x1: number,
  ) {
    this.look = LOOKS[kind];
    this.x = facing > 0 ? W + 10 : -10;
    // A stick of two crates, in the order the plane reaches them.
    this.drops = kind === "transport" ? [x0, x1].sort((a, b) => (a - b) * facing) : [];
  }

  /** Screen x of a point `n` (0 nose, 1 tail) along the fuselage. */
  private at(n: number) {
    return this.x + this.facing * (0.5 - n) * this.look.len;
  }

  /** Fuselage half-height and centre row at `n`. */
  private section(n: number): [number, number] {
    const { r, cy } = this.look;
    const nose = this.kind === "fighter" ? 0.1 : 0.08;
    let h = r;
    if (n < nose) h = r * Math.sqrt(n / nose) * (this.kind === "fighter" ? 1.1 : 1);
    else if (n > 0.6) h = r * (1 - 0.7 * ((n - 0.6) / 0.4));
    const lift = n > 0.6 ? ((n - 0.6) / 0.4) * r * 0.6 : 0;
    return [h, cy - lift];
  }

  update(dt: number, w: World) {
    const L = this.look;
    if (this.phase === "far") {
      this.x -= this.facing * L.farSpeed * dt;
      if (this.x < -12 || this.x > W + 12) this.phase = "gap";
      return;
    }
    if (this.phase === "gap") {
      if ((this.gapT -= dt) <= 0) {
        this.phase = "over";
        this.x = this.facing > 0 ? -L.len / 2 - 10 : W + L.len / 2 + 10;
      }
      return;
    }

    this.x += this.facing * L.speed * dt;
    if ((this.facing > 0 && this.at(1) > W + 10) || (this.facing < 0 && this.at(1) < -10)) this.done = true;
    const onscreen = this.at(0) > -20 && this.at(0) < W + 20;
    if (onscreen || (this.at(1) > -20 && this.at(1) < W + 20)) w.shake = Math.max(w.shake, this.kind === "fighter" ? 0.35 : 0.25);

    if (this.kind === "transport") {
      // Crates go out of the cargo door near the tail.
      const door = this.at(0.72);
      const [h, c] = this.section(0.72);
      while (this.drops.length && (door - this.drops[0]) * this.facing >= 0) {
        this.drops.shift();
        const y = this.groundY + rnd(-2, 2);
        w.crates.push(new Crate(this.team, door, clamp(y, WALK_TOP, H - 2), Math.max(4, y - (c + h))));
      }
      return;
    }

    // Wing guns hit the ground well ahead of the nose, walking up the line.
    const aim = this.at(0) + this.facing * 30;
    const lo = Math.min(this.x0, this.x1);
    const hi = Math.max(this.x0, this.x1);
    this.strafing = aim >= lo && aim <= hi;
    if (!this.strafing) return;
    this.shotT -= dt;
    while (this.shotT <= 0) {
      this.shotT += 0.04;
      w.strafeHit(aim + rnd(-1.5, 1.5), clamp(this.groundY + rnd(-1.5, 1.5), WALK_TOP, H - 1), this.team);
    }
  }

  draw(f: Frame, w: World) {
    if (this.phase === "far") this.drawFar(f);
    else if (this.phase === "over") this.drawBelly(f, w);
  }

  /** A distant silhouette in profile; ruins in front of it hide it. */
  private drawFar(f: Frame) {
    const dir = -this.facing;
    const c = hex("#3c4046");
    const x = Math.round(this.x);
    const y = Math.round(this.farY);
    const len = this.kind === "transport" ? 9 : 5;
    for (let i = 0; i < len; i++) f.blend(x - dir * i, y, c, 0.8, 1);
    f.blend(x - dir * (len - 1), y - 1, c, 0.8, 1);
    if (this.kind === "transport") f.blend(x - dir * (len - 1), y - 2, c, 0.6, 1);
    f.blend(x - dir * Math.floor(len * 0.4), y + 1, c, 0.5, 1);
  }

  private drawBelly(f: Frame, w: World) {
    const L = this.look;
    const base = BELLY[this.team];
    const dark = BELLY_DARK[this.team];
    const Z = 999;
    this.drawShadow(f, w);

    const [cw, bw] = [this.section(L.wing[0]), this.section(L.wing[1])];
    const root = Math.round(Math.max(cw[1] + cw[0], bw[1] + bw[0]));
    const tailRoot = Math.round(this.section(0.9)[1] + this.section(0.9)[0]);

    // Near wing and tailplane hang down toward the camera, widening as they come closer.
    this.drawSurface(f, L.wing[0], L.wing[1], root - 2, L.tip, 0.9, base, dark);
    this.drawSurface(f, 0.84, 0.97, tailRoot - 1, tailRoot + Math.round((L.tip - root) * 0.3), 0.5, base, dark);
    // The far wing and tailplane run up off the top of the screen.
    this.drawSurface(f, L.wing[0], L.wing[1], Math.round(cw[1] - cw[0]) + 1, -12, -0.3, base, dark);
    this.drawSurface(f, 0.86, 0.96, Math.round(this.section(0.9)[1] - this.section(0.9)[0]) + 1, -6, -0.2, base, dark);

    const x0 = Math.floor(Math.min(this.at(0), this.at(1)));
    const x1 = Math.ceil(Math.max(this.at(0), this.at(1)));
    for (let sx = Math.max(0, x0); sx <= Math.min(W - 1, x1); sx++) {
      const n = 0.5 - (sx - this.x) / (this.facing * L.len);
      if (n < 0 || n > 1) continue;
      const [h, c] = this.section(n);
      const top = Math.round(c - h);
      const bot = Math.round(c + h);

      // Fuselage: rounded belly, darker toward the far side, outlined below.
      for (let y = top; y <= bot; y++) {
        const t = (y - top) / Math.max(1, bot - top);
        // Round belly: dark where it curves away, a soft sheen from the snow below.
        let col = mix(dark, base, Math.min(1, 0.15 + Math.sin(t * Math.PI * 0.85) * 1.0));
        if (t > 0.5 && t < 0.7) col = mix(col, hex("#ffffff"), 0.14);
        if (y === bot || y === top) col = OUTLINE;
        f.plot(sx, y, col, Z);
      }

      // Panel lines.
      if (Math.round(n * L.len) % 18 === 0) for (let y = top + 1; y < bot; y++) f.blend(sx, y, OUTLINE, 0.25, Z);

      // Markings: invasion stripes on the US belly, a yellow cowling on the German fighter.
      if (this.team === 0 && n > 0.62 && n < 0.74) {
        const band = Math.floor(((n - 0.62) / 0.12) * 5);
        for (let y = top + 1; y < bot; y++) f.plot(sx, y, band % 2 ? STRIPE_B : STRIPE_W, Z);
      }
      if (this.team === 1 && this.kind === "fighter" && n < 0.1) {
        for (let y = Math.round(c); y < bot; y++) f.plot(sx, y, hex("#c8a030"), Z);
      }
    }
    if (this.team === 1) this.drawCross(f, this.at(0.75), this.section(0.75)[1], Math.round(L.r * 0.6));

    // National insignia on the near wing.
    const insX = this.at((L.wing[0] + L.wing[1]) / 2 + 0.01);
    const insY = Math.round(root + (L.tip - root) * 0.5);
    const insR = Math.round((L.tip - root) * 0.12);
    if (this.team === 0) this.drawStar(f, insX, insY, insR);
    else this.drawCross(f, insX, insY, insR);

    // Engines: the transport's on the near wing, the fighter's in its nose.
    const flick = Math.floor(w.t * 40) % 2;
    const prop = (px: number, y0: number, y1: number) => {
      for (let y = y0; y <= y1; y++) {
        const edge = 1 - Math.abs((y - (y0 + y1) / 2) / ((y1 - y0) / 2));
        f.blend(px, y, PROP, 0.3 + 0.25 * edge, Z);
        f.blend(px + this.facing, y, PROP, (flick ? 0.25 : 0.12) * edge, Z);
        f.blend(px - this.facing, y, PROP, (flick ? 0.12 : 0.25) * edge, Z);
      }
    };
    if (this.kind === "transport") {
      const ny = Math.round(root + (L.tip - root) * 0.3);
      const n0 = L.wing[0] - 0.07;
      const n1 = L.wing[0] + 0.13;
      for (let sx = Math.round(Math.min(this.at(n0), this.at(n1))); sx <= Math.max(this.at(n0), this.at(n1)); sx++) {
        const n = 0.5 - (sx - this.x) / (this.facing * L.len);
        const along = (n - n0) / (n1 - n0);
        const hh = Math.round(5.5 * Math.sqrt(Math.min(1, along * 5)) * (along > 0.6 ? 1 - (along - 0.6) * 1.8 : 1));
        for (let y = ny - hh; y <= ny + hh; y++) f.plot(sx, y, y === ny + hh || y === ny - hh ? OUTLINE : mix(dark, base, 0.45 + 0.3 * ((y - ny + hh) / (2 * hh + 1))), Z);
      }
      prop(Math.round(this.at(n0)) - this.facing, ny - 16, ny + 16);
    } else {
      prop(Math.round(this.at(0)) + this.facing, L.cy - 15, L.cy + 15);
    }

    // Guns flash along the near wing's leading edge.
    if (this.strafing && Math.floor(w.t * 25) % 2) {
      for (const s of [0.35, 0.45, 0.55]) {
        const gy = Math.round(root + (L.tip - root) * s);
        const gx = this.at(L.wing[0] + 0.02 * s) + this.facing * 2;
        f.plot(gx, gy, hex("#fff4c0"), Z);
        f.plot(gx + this.facing, gy, hex("#ffb040"), Z);
        f.plot(gx + this.facing * 2, gy, hex("#ff8020"), Z);
        w.lights.add(gx, gy, 16, hex("#ffc060"), 1.3);
      }
    }
  }

  /**
   * A wing or tailplane seen from below, rooted on row y0 and reaching row y1
   * (up or down). `grow` widens its chord toward the tip (perspective).
   */
  private drawSurface(f: Frame, n0: number, n1: number, y0: number, y1: number, grow: number, base: number, dark: number) {
    const L = this.look;
    const step = y1 > y0 ? 1 : -1;
    const span = Math.abs(y1 - y0);
    for (let y = y0; y !== y1 + step; y += step) {
      if (y < 0 || y >= H) continue;
      const s = Math.abs(y - y0) / Math.max(1, span);
      // Tapers to a rounded tip; the leading edge sweeps back a little.
      const tipRound = s > 0.85 ? Math.sqrt(Math.max(0, 1 - (s - 0.85) / 0.15)) : 1;
      const chord = (n1 - n0) * (1 + grow * s) * (1 - 0.35 * s) * tipRound;
      const le = n0 + (n1 - n0) * 0.15 * s;
      const a = this.at(le);
      const b = this.at(le + chord);
      const lo = Math.round(Math.min(a, b));
      const hi = Math.round(Math.max(a, b));
      for (let sx = lo; sx <= hi; sx++) {
        const edge = sx === lo || sx === hi || (s > 0.97 && step > 0);
        const along = (sx - lo) / Math.max(1, hi - lo);
        let col = mix(dark, base, 0.45 + 0.35 * s * (step > 0 ? 1 : 0.4));
        if (Math.round(along * L.len * chord) % 9 === 0) col = mix(col, OUTLINE, 0.2);
        f.plot(sx, y, edge ? OUTLINE : col, 999);
      }
    }
  }

  private drawStar(f: Frame, cx: number, cy: number, r: number) {
    // Five-pointed white star in a blue disc.
    const pts: [number, number][] = [];
    for (let k = 0; k < 10; k++) {
      const ang = -Math.PI / 2 + (k * Math.PI) / 5;
      const rad = (k % 2 ? 0.38 : 0.95) * r;
      pts.push([Math.cos(ang) * rad, Math.sin(ang) * rad]);
    }
    const inStar = (x: number, y: number) => {
      let inside = false;
      for (let i = 0, j = pts.length - 1; i < pts.length; j = i++) {
        const [xi, yi] = pts[i];
        const [xj, yj] = pts[j];
        if (yi > y !== yj > y && x < ((xj - xi) * (y - yi)) / (yj - yi) + xi) inside = !inside;
      }
      return inside;
    };
    for (let j = -r; j <= r; j++)
      for (let i = -r; i <= r; i++) {
        if (Math.hypot(i, j) > r + 0.3) continue;
        f.plot(cx + i, cy + j, inStar(i, j + 0.3) ? STRIPE_W : STAR_BLUE, 999);
      }
  }

  private drawCross(f: Frame, cx: number, cy: number, size: number) {
    const r = Math.max(2, size);
    for (let d = -r - 1; d <= r + 1; d++) {
      for (const [x, y] of [
        [cx + d, cy],
        [cx, cy + d],
      ])
        f.plot(x, y, Math.abs(d) === r + 1 ? STRIPE_W : STRIPE_B, 999);
      for (const s of [-1, 1]) {
        if (Math.abs(d) > r) continue;
        f.plot(cx + d, cy + s, STRIPE_W, 999);
        f.plot(cx + s, cy + d, STRIPE_W, 999);
      }
    }
    for (let d = -r; d <= r; d++) {
      f.plot(cx + d, cy, STRIPE_B, 999);
      f.plot(cx, cy + d, STRIPE_B, 999);
    }
  }

  /** A huge soft shadow sweeping across the field: fuselage and wing. */
  private drawShadow(f: Frame, w: World) {
    const a = 0.2 * (1 - w.darkness);
    if (a < 0.03) return;
    const L = this.look;
    const sx = (n: number) => this.at(n) + 30;
    const sy = 52;
    const black = hex("#000000");
    const lo = Math.min(sx(0), sx(1));
    const hi = Math.max(sx(0), sx(1));
    for (let x = Math.floor(lo); x <= hi; x++) for (let y = sy - 3; y <= sy + 3; y++) f.blend(x, y, black, a, 999);
    const w0 = Math.min(sx(L.wing[0]), sx(L.wing[1]));
    const w1 = Math.max(sx(L.wing[0]), sx(L.wing[1]));
    for (let y = HORIZON + 4; y < H; y++) {
      const shear = (y - sy) * 0.4 * this.facing;
      for (let x = Math.floor(w0 + shear); x <= w1 + shear; x++) if (y < sy - 3 || y > sy + 3) f.blend(x, y, black, a * 0.85, 999);
    }
  }
}

/** A supply crate floating down under a parachute, then fetched by a soldier. */
export class Crate {
  landed = false;
  taken = false;
  private runner: Soldier | null = null;

  constructor(
    readonly team: Team,
    public x: number,
    readonly y: number,
    public z: number,
  ) {}

  update(dt: number, w: World) {
    if (!this.landed) {
      this.z -= 5 * dt;
      this.x += w.wind * 0.4 * dt;
      if (this.z <= 0) {
        this.z = 0;
        this.landed = true;
        for (let i = 0; i < 6; i++) w.particles.add({ kind: "spark", x: this.x, y: this.y, z: 0, vx: rnd(-8, 8), vz: rnd(5, 12), c: hex("#eef2f4"), life: 0.5 });
      }
      return;
    }
    if (!this.runner?.alive) {
      this.runner =
        w.soldiers
          .filter((s) => s.team === this.team && s.alive && s.role === "rifle" && !s.raid)
          .sort((a, b) => groundDist(a.x, a.y, this.x, this.y) - groundDist(b.x, b.y, this.x, this.y))[0] ?? null;
      this.runner?.goTo({ x: this.x - dirOf(this.team), y: this.y });
    }
    if (this.runner && groundDist(this.runner.x, this.runner.y, this.x, this.y) < 2.5) {
      this.taken = true;
      for (const s of w.soldiers) {
        if (s.team !== this.team || !s.alive) continue;
        s.grenades = Math.max(s.grenades, 2);
        if (s.leader) s.markers = Math.max(s.markers, 1);
      }
    }
  }

  draw(f: Frame) {
    const sy = this.y - this.z;
    const k = scaleAt(this.y);
    const bw = 2 + Math.round(k * 2);
    const bh = 2 + Math.round(k);
    const box = hex("#6b4a2a");
    const band = hex("#4a3018");
    for (let j = 0; j < bh; j++) for (let i = 0; i < bw; i++) f.plot(this.x + i, sy - j, i === Math.floor(bw / 2) ? band : box, this.y);
    if (this.landed) return;
    const silk = hex("#e8e4d8");
    const cw = 4 + Math.round(k * 5);
    const lift = bh + 3 + Math.round(k * 4);
    for (let i = -Math.floor(cw / 2); i <= Math.ceil(cw / 2) + bw - 2; i++) f.plot(this.x + i, sy - lift, silk, 999);
    for (let i = -Math.floor(cw / 2) + 1; i <= Math.ceil(cw / 2) + bw - 3; i++) f.plot(this.x + i, sy - lift - 1, silk, 999);
    f.line(this.x - Math.floor(cw / 2), sy - lift + 1, this.x, sy - bh + 1, hex("#a8a49a"), 999);
    f.line(this.x + Math.ceil(cw / 2) + bw - 2, sy - lift + 1, this.x + bw - 1, sy - bh + 1, hex("#a8a49a"), 999);
  }
}

type DogPose = "run" | "stand" | "sit" | "sniff";

/** The American side's dog. Follows a soldier around. Nothing ever hurts him. */
export class Dog {
  x: number;
  y: number;
  facing = 1;
  private phase = 0;
  private pose: DogPose = "stand";
  private owner: Soldier | null = null;
  private dest: { x: number; y: number } | null = null;
  private wanderT = 3;
  private sniffT = 0;

  constructor(x: number, y: number) {
    this.x = x;
    this.y = y;
  }

  update(dt: number, w: World) {
    if (!this.owner?.alive) {
      const men = w.soldiers.filter((s) => s.team === 0 && s.alive && s.role !== "crew");
      this.owner = men.find((s) => s.leader) ?? men[0] ?? null;
    }
    const o = this.owner;
    this.sniffT -= dt;
    if (o) {
      const heel = { x: o.x - o.facing * 3, y: clamp(o.y + 1, WALK_TOP, H - 1) };
      if (groundDist(this.x, this.y, heel.x, heel.y) > 8) this.dest = heel;
      else if ((this.wanderT -= dt) <= 0) {
        // Wander off for a sniff around, never far.
        this.wanderT = rnd(4, 10);
        this.dest = { x: clamp(o.x + rnd(-9, 9), 2, W - 2), y: clamp(o.y + rnd(-3, 3), WALK_TOP, H - 1) };
      }
    }

    const d = this.dest;
    if (d) {
      const dx = d.x - this.x;
      const dy = d.y - this.y;
      const dist = Math.hypot(dx, dy * 1.5);
      if (dist < 0.6) {
        this.dest = null;
        if (Math.random() < 0.5) this.sniffT = rnd(1, 2.5);
      } else {
        const speed = (dist > 12 ? 13 : 6) * (0.35 + 0.65 * scaleAt(this.y));
        const step = Math.min(speed * dt, dist);
        const ny = this.y + (dy / dist) * step * 0.7;
        if (!w.terrain.blocked(this.x + (dx / dist) * step, ny)) {
          this.x += (dx / dist) * step;
          this.y = clamp(ny, WALK_TOP, H - 1);
        } else {
          this.y = clamp(this.y + (dy >= 0 ? 0.5 : -0.5), WALK_TOP, H - 1);
        }
        this.phase += step / Math.max(1, bodyH(this.y) * 0.15);
        this.facing = Math.sign(dx) || this.facing;
      }
    }

    if (this.dest) this.pose = "run";
    else if (this.sniffT > 0) this.pose = "sniff";
    else if (o && o.pose === "sit") this.pose = "sit";
    else this.pose = "stand";
  }

  draw(f: Frame) {
    const h = bodyH(this.y);
    const z = this.y;
    const fx = Math.round(this.x);
    const fy = Math.round(this.y) - 1;
    const fur = hex("#7a5230");
    const light = hex("#b88a58");
    const dark = hex("#2a1e14");
    const len = Math.max(3, Math.round(h * 0.45));
    const legH = Math.max(1, Math.round(h * 0.15));
    const back = fx - this.facing * Math.floor(len / 2);
    const col = (i: number) => back + this.facing * i;
    const sit = this.pose === "sit";

    // Body: the rear sits on the ground when sitting.
    for (let i = 0; i < len; i++) {
      const row = sit ? fy - Math.round((i / (len - 1)) * legH) : fy - legH;
      f.plot(col(i), row, i === len - 1 ? light : fur, z);
      if (h >= 9 && !sit) f.plot(col(i), row - 1, fur, z);
    }
    const top = sit ? fy - legH - 1 : fy - legH - (h >= 9 ? 2 : 1);
    // Head, ear and nose at the front; tail up at the back.
    const headRow = this.pose === "sniff" ? fy - legH + 1 : top;
    f.plot(col(len), headRow, fur, z);
    f.plot(col(len), headRow - 1, dark, z);
    f.plot(col(len + 1), headRow, dark, z);
    f.plot(col(0) - this.facing, top - (Math.floor(this.phase * 2) % 2), fur, z);

    if (sit) {
      f.line(col(len - 1), fy - legH, col(len - 1), fy, fur, z);
      return;
    }
    // Legs: a two-frame gallop while running.
    const stride = this.pose === "run" && Math.floor(this.phase) % 2 === 1 ? 1 : 0;
    for (const i of [0, len - 1]) {
      const off = i === 0 ? -stride : stride;
      f.line(col(i), fy - legH + 1, col(i) + this.facing * off, fy, fur, z);
    }
  }
}
