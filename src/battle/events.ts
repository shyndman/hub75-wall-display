import { H, W, bodyH, clamp, dirOf, groundDist, hex, rnd, scaleAt, type Team } from "./core";
import { WALK_TOP } from "./terrain";
import type { Frame } from "./frame";
import type { Soldier } from "./units";
import type { World } from "./world";

const PLANE_BODY: [number, number] = [hex("#4b5332"), hex("#50585a")];
const PLANE_MARK: [number, number] = [hex("#e8e8e0"), hex("#111111")];

/**
 * A plane crossing the sky. Fighters dip and strafe a strip of the enemy line;
 * transports drop a supply crate on a parachute.
 */
export class Plane {
  x: number;
  y: number;
  done = false;
  private dropped = false;
  private shotT = 0;
  private strafing = false;

  constructor(
    readonly kind: "fighter" | "transport",
    readonly team: Team,
    readonly facing: number,
    /** Ground row strafed, or the row its shadow runs along. */
    readonly groundY: number,
    readonly x0: number,
    readonly x1: number,
  ) {
    this.x = facing > 0 ? -30 : W + 30;
    this.y = kind === "fighter" ? 4 : 3;
  }

  update(dt: number, w: World) {
    this.x += this.facing * (this.kind === "fighter" ? 150 : 65) * dt;
    if ((this.facing > 0 && this.x > W + 40) || (this.facing < 0 && this.x < -40)) this.done = true;
    const lo = Math.min(this.x0, this.x1);
    const hi = Math.max(this.x0, this.x1);

    if (this.kind === "transport") {
      if (!this.dropped && this.x >= lo && this.x <= hi) {
        this.dropped = true;
        w.crates.push(new Crate(this.team, this.x, this.groundY, this.groundY - this.y - 2));
      }
      return;
    }

    // Guns open a little ahead of the plane, so the impacts walk up to it.
    const aim = this.x + this.facing * 14;
    this.strafing = aim >= lo && aim <= hi;
    this.y += ((this.strafing ? 7 : 4) - this.y) * Math.min(1, dt * 3);
    if (!this.strafing) return;
    this.shotT -= dt;
    while (this.shotT <= 0) {
      this.shotT += 0.045;
      w.strafeHit(aim + rnd(-1, 1), clamp(this.groundY + rnd(-1.5, 1.5), WALK_TOP, H - 1), this.team);
    }
  }

  draw(f: Frame, w: World) {
    const fx = Math.round(this.x);
    const fy = Math.round(this.y);
    const body = PLANE_BODY[this.team];
    const dark = hex("#2a2c2a");
    const sx = (i: number) => fx + i * this.facing;
    const big = this.kind === "transport";
    const len = big ? 8 : 5;

    for (let i = -len; i <= len; i++) f.plot(sx(i), fy, body, 999);
    if (big) for (let i = -len + 2; i <= len - 1; i++) f.plot(sx(i), fy - 1, body, 999);
    f.plot(sx(len + 1), fy, Math.floor(w.t * 30) % 2 ? dark : hex("#9a9a90"), 999);
    f.plot(sx(-len), fy - 1, body, 999);
    f.plot(sx(-len), fy - 2, body, 999);
    if (big) f.plot(sx(-len), fy - 3, body, 999);
    f.plot(sx(big ? 3 : 1), fy - 1, hex("#8aa0b0"), 999);
    for (let i = -1; i <= 1; i++) f.plot(sx(i), fy + 1, dark, 999);
    f.plot(sx(-2), fy, PLANE_MARK[this.team], 999);
    if (this.strafing && Math.floor(w.t * 20) % 2) {
      f.plot(sx(2), fy + 1, hex("#ffe08a"), 999);
      w.lights.add(sx(3), fy + 1, 10, hex("#ffc060"), 1);
    }

    // Its shadow races across the snow below.
    const s = scaleAt(this.groundY);
    const shx = this.x - this.facing * 6;
    for (let i = -Math.round(len * s * 1.6); i <= len * s * 1.6; i++) f.blend(shx + i, this.groundY, hex("#000000"), 0.22, 999);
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
    const box = hex("#6b4a2a");
    f.plot(this.x, sy, box, this.y);
    f.plot(this.x + 1, sy, box, this.y);
    f.plot(this.x, sy - 1, box, this.y);
    f.plot(this.x + 1, sy - 1, box, this.y);
    if (this.landed) return;
    const silk = hex("#e8e4d8");
    for (let i = -2; i <= 3; i++) f.plot(this.x + i, sy - 6, silk, 999);
    for (let i = -1; i <= 2; i++) f.plot(this.x + i, sy - 7, silk, 999);
    f.blend(this.x - 1, sy - 4, silk, 0.6, 999);
    f.blend(this.x + 2, sy - 4, silk, 0.6, 999);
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
