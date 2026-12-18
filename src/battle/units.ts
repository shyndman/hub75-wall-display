import { H, W, bodyH, chance, clamp, dirOf, groundDist, hex, rnd, scaleAt, type Team } from "./core";
import type { Frame } from "./frame";
import { PALETTES, drawGun, drawShout, drawSoldier, drawTank, type Pose } from "./sprites";
import { CRUSHABLE, WALK_TOP } from "./terrain";
import type { World } from "./world";

export type OrderKind = "advance" | "hold" | "retreat" | "contact" | "incoming";

export interface Order {
  id: number;
  kind: OrderKind;
  team: Team;
  squad: number;
  x: number;
  y: number;
  hops: number;
}

type State = "move" | "cover" | "pinned" | "retreat" | "crew" | "dying" | "flying" | "dead" | "fled";
type Role = "rifle" | "mg" | "crew";

const BLOOD = hex("#6e1414");

export class Soldier {
  x: number;
  y: number;
  facing: number;
  state: State = "move";
  pose: Pose = "walk";
  phase = rnd(0, 6);
  leader = false;
  hp = 1;
  supp = 0;
  dest: { x: number; y: number } | null = null;
  private route: { x: number; y: number }[] = [];
  private routeFor: { x: number; y: number } | null = null;
  target: Soldier | null = null;
  tankThreat: Tank | null = null;
  order: OrderKind = "advance";
  orderId = 0;
  relay: Order | null = null;
  relayAt = 0;
  shoutT = 0;
  contactT = -99;
  holdT = 0;
  idleT = 0;
  stuckT = 0;
  peekT = 0;
  throwT = 0;
  diveT = 0;
  flashT = 0;
  fireCd = rnd(0.8, 2.5);
  burst = 0;
  thinkT = rnd(0, 0.3);
  lift = 0;
  grenades = 2;
  markers = 1;
  deadT = 0;
  fly = { vx: 0, vy: 0, vz: 0, z: 0, spin: 0 };
  gun: Gun | null = null;
  private avoid = chance(0.5) ? 1 : -1;
  private lastOrderT = -99;
  private pendingThrow: { x: number; y: number; marker: boolean } | null = null;

  constructor(
    readonly team: Team,
    readonly squad: number,
    readonly role: Role,
    x: number,
    y: number,
  ) {
    this.x = x;
    this.y = y;
    this.facing = dirOf(team);
    if (role === "crew") this.state = "crew";
  }

  get alive() {
    return this.state !== "dead" && this.state !== "dying" && this.state !== "flying" && this.state !== "fled";
  }

  get h() {
    return bodyH(this.y);
  }

  /** How much of the body shows: 1 standing, less crouched or prone. */
  get exposure() {
    switch (this.pose) {
      case "crouch":
        return 0.62;
      case "prone":
      case "crawl":
      case "dead":
        return 0.3;
      default:
        return 1;
    }
  }

  get eyeZ() {
    return this.h * this.exposure * 0.9 + this.lift;
  }

  get moving() {
    return this.dest !== null;
  }

  hit(w: World, by: Team) {
    if (!this.alive) return;
    if (--this.hp > 0) return;
    this.state = "dying";
    this.dest = null;
    this.deadT = 0;
    w.onDeath(this, by);
    for (let i = 0; i < 2; i++) w.terrain.speck(this.x + rnd(-1, 1), this.y + rnd(-0.4, 0.4), BLOOD, 0.75);
  }

  blast(w: World, by: Team, vx: number, vz: number) {
    if (!this.alive) return;
    this.state = "flying";
    this.dest = null;
    this.fly = { vx, vy: rnd(-3, 3), vz, z: 0.5, spin: rnd(8, 16) * Math.sign(vx || 1) };
    w.onDeath(this, by);
  }

  /** A shout reached this soldier. */
  hear(o: Order, w: World) {
    if (!this.alive || this.state === "crew") return;
    if (o.kind === "incoming") {
      this.diveT = rnd(1.8, 2.6);
      return;
    }
    if (o.kind === "contact") {
      this.contactT = w.t;
      return;
    }
    if (o.squad !== this.squad || o.id <= this.orderId) return;
    this.orderId = o.id;
    this.order = o.kind;
    this.lastOrderT = w.t;
    if (o.hops < 3) {
      this.relay = { ...o, hops: o.hops + 1 };
      this.relayAt = w.t + rnd(0.35, 0.7);
    }
    if (o.kind === "retreat") this.beginRetreat(w);
  }

  update(dt: number, w: World) {
    if (this.state === "dead" || this.state === "fled") return;
    this.phase += dt * (this.pose === "run" ? 14 : 9);

    if (this.state === "flying") {
      const f = this.fly;
      f.vz -= 90 * dt;
      this.x += f.vx * dt;
      this.y = clamp(this.y + f.vy * dt, 14, H - 1);
      f.z += f.vz * dt;
      this.phase += f.spin * dt;
      this.pose = "tumble";
      this.lift = f.z;
      if (f.z <= 0) {
        this.lift = 0;
        this.state = "dead";
        this.pose = "dead";
        this.facing = Math.sign(f.vx) || 1;
        w.terrain.speck(this.x, this.y, BLOOD, 0.7);
      }
      return;
    }
    if (this.state === "dying") {
      this.deadT += dt;
      this.pose = this.deadT < 0.3 ? "crouch" : "dead";
      this.lift = Math.max(0, this.lift - dt * 20);
      if (this.deadT > 0.3) this.state = "dead";
      return;
    }

    this.supp = Math.max(0, this.supp - dt * (this.inCover(w) ? 0.3 : 0.2));
    this.flashT -= dt;
    this.shoutT -= dt;
    this.peekT -= dt;
    this.diveT -= dt;

    if (this.throwT > 0) {
      this.throwT -= dt;
      if (this.throwT <= 0 && this.pendingThrow) {
        const p = this.pendingThrow;
        w.throwGrenade(this, p.x, p.y, p.marker);
        this.pendingThrow = null;
      }
    }

    if (this.relay && w.t >= this.relayAt) {
      w.shout(this, this.relay, 40);
      this.relay = null;
    }

    if ((this.thinkT -= dt) <= 0) {
      this.thinkT = rnd(0.22, 0.32);
      if (this.state === "crew") this.thinkCrew(w);
      else this.think(w);
    }

    this.fire(dt, w);
    this.move(dt, w);
    this.choosePose(w);
  }

  inCover(w: World) {
    return w.terrain.coverFacing(this.x, this.y, dirOf(this.team)) >= this.h * 0.3 || w.terrain.crater[Math.round(this.y) * W + Math.round(this.x)] === 1;
  }

  private perceive(w: World) {
    let best: Soldier | null = null;
    let bestD = 1e9;
    const range = 220 * w.visibility;
    for (const e of w.soldiers) {
      if (e.team === this.team || !e.alive) continue;
      const d = groundDist(this.x, this.y, e.x, e.y) - (e.flashT > -1 ? 40 : 0);
      if (d > range || d >= bestD) continue;
      if (!w.canSee(this, e.x, e.y, e.h * e.exposure)) continue;
      best = e;
      bestD = d;
    }
    this.target = best;

    this.tankThreat = null;
    for (const t of w.tanks) {
      if (t.team === this.team || t.dead) continue;
      if (groundDist(this.x, this.y, t.x, t.y) < 34) this.tankThreat = t;
    }

    if (best) {
      if (w.t - this.contactT > 4) w.shout(this, { id: 0, kind: "contact", team: this.team, squad: this.squad, x: best.x, y: best.y, hops: 3 }, 45);
      this.contactT = w.t;
      this.idleT = 0;
    }
  }

  private think(w: World) {
    this.perceive(w);

    if (this.leader) this.lead(w);
    if (this.state === "retreat") {
      if (!this.dest) this.beginRetreat(w);
      return;
    }

    // Pinned: hug the ground until the fire slackens.
    if (this.supp > 0.85 && this.state !== "pinned") {
      this.state = "pinned";
      this.dest = this.inCover(w) ? null : this.findCover(w, -6, 10, 6);
    }
    if (this.state === "pinned") {
      if (this.supp < 0.35) this.state = "cover";
      return;
    }

    // Grenades at close targets, satchels at tanks.
    if (this.throwT <= 0 && this.grenades > 0) {
      if (this.tankThreat && w.canSee(this, this.tankThreat.x, this.tankThreat.y, 4) && chance(0.35)) {
        this.startThrow(this.tankThreat.x, this.tankThreat.y, false);
      } else if (this.target && groundDist(this.x, this.y, this.target.x, this.target.y) < 32 && chance(0.12)) {
        this.startThrow(this.target.x, this.target.y, false);
      }
    }

    if (this.state === "move") {
      // Under heavy fire in the open: dive for the nearest cover.
      if (this.supp > 0.5 && !this.inCover(w)) {
        const c = this.findCover(w, -4, 14, 6);
        if (c) this.dest = c;
      }
      if (!this.dest) {
        this.state = "cover";
        this.holdT = 0;
      }
      return;
    }

    // In cover.
    this.holdT += 0.27;
    if (!this.target) this.idleT += 0.27;
    if (!this.target && !this.inCover(w) && this.holdT > 1) {
      const c = this.findCover(w, -6, 12, 6);
      if (c && groundDist(c.x, c.y, this.x, this.y) > 1.5) {
        this.goTo(c);
        return;
      }
    }

    // Long quiet: go looking for the enemy where they were last heard of.
    if (this.idleT > 12 && this.order !== "retreat") {
      const prey = w.nearestEnemy(this.team, this.x, this.y);
      if (prey) {
        this.idleT = 0;
        const back = -dirOf(this.team) * rnd(25, 45);
        this.goTo({ x: clamp(prey.x + back, 6, W - 6), y: clamp(prey.y + rnd(-4, 4), WALK_TOP, H - 2) });
        return;
      }
    }

    const advance = this.order === "advance" || this.idleT > 7;
    const overwatch = this.role === "mg" && this.target !== null;
    if (advance && !overwatch && this.supp < 0.35 && this.holdT > rnd(1.2, 2.8)) {
      const c = this.findCover(w, 20, 85, 10);
      if (c) this.goTo(c);
      else this.goTo({ x: clamp(this.x + dirOf(this.team) * rnd(15, 30), 6, W - 6), y: clamp(this.y + rnd(-4, 4), WALK_TOP, H - 2) });
    }
  }

  private lead(w: World) {
    if (w.t - this.lastOrderT < 1) return;
    const squad = w.soldiers.filter((s) => s.team === this.team && s.squad === this.squad && s.alive && s.role !== "crew");
    const total = w.squadSize(this.team, this.squad);
    let kind: OrderKind = this.order;

    if (squad.length / total <= 0.35) kind = "retreat";
    else if (this.order !== "retreat") {
      const supp = squad.reduce((a, s) => a + s.supp, 0) / squad.length;
      kind = supp > 0.55 ? "hold" : "advance";
    }

    if (kind !== this.order || (kind === "advance" && w.t - this.lastOrderT > 9)) {
      this.issue(w, kind);
    }

    // Mark a dug-in or bunched-up enemy for the guns.
    const t = this.target;
    if (t && this.markers > 0 && this.throwT <= 0 && w.artilleryReady(this.team)) {
      const d = groundDist(this.x, this.y, t.x, t.y);
      const bunched = w.soldiers.filter((e) => e.team === t.team && e.alive && groundDist(e.x, e.y, t.x, t.y) < 18).length;
      if (d > 30 && d < 120 && (t.inCover(w) || bunched >= 3) && chance(0.5)) {
        this.markers--;
        this.startThrow(t.x, t.y, true);
      }
    }

    if (t && w.darkness > 0.5 && chance(0.06)) w.fireFlare(this);
  }

  issue(w: World, kind: OrderKind) {
    this.order = kind;
    this.lastOrderT = w.t;
    const o: Order = { id: w.nextOrderId(), kind, team: this.team, squad: this.squad, x: this.x, y: this.y, hops: 0 };
    this.orderId = o.id;
    w.shout(this, o, 55);
    if (kind === "retreat") this.beginRetreat(w);
  }

  private thinkCrew(w: World) {
    this.perceive(w);
    const g = this.gun;
    if (!g || g.dead) {
      // Gun gone: the crew fights as riflemen.
      this.state = "cover";
      return;
    }
    this.facing = g.facing;
  }

  private startThrow(x: number, y: number, marker: boolean) {
    if (!marker) this.grenades--;
    this.throwT = 0.45;
    this.facing = Math.sign(x - this.x) || this.facing;
    this.pendingThrow = { x, y, marker };
  }

  beginRetreat(w: World) {
    this.state = "retreat";
    const c = this.findCover(w, -90, -25, 12);
    const home = this.team === 0 ? -14 : W + 14;
    this.dest = c && chance(0.4) ? c : { x: home, y: clamp(this.y + rnd(-6, 6), 20, H - 2) };
  }

  private goTo(p: { x: number; y: number }) {
    this.dest = p;
    this.state = "move";
    this.holdT = 0;
    this.stuckT = 0;
  }

  /** Best cover spot ahead of (or behind, with negative range) this soldier. */
  findCover(w: World, minAdv: number, maxAdv: number, dyMax: number): { x: number; y: number } | null {
    const dir = dirOf(this.team);
    const spots = w.terrain.spots[this.team];
    let best = -1e9;
    let bx = 0;
    let by = 0;
    for (let k = 0; k < spots.length; k++) {
      const i = spots[k];
      const sx = i % W;
      const sy = (i - sx) / W;
      const adv = (sx - this.x) * dir;
      if (adv < minAdv || adv > maxAdv) continue;
      const dy = Math.abs(sy - this.y);
      if (dy > dyMax || sx < 3 || sx > W - 4) continue;
      const cover = Math.min(1.4, w.terrain.coverFacing(sx, sy, dir) / bodyH(sy)) + (w.terrain.crater[i] ? 0.5 : 0);
      let score = cover * 2 + (adv / Math.max(1, Math.abs(maxAdv))) * 0.5 - dy * 0.05 + rnd(0, 0.5);
      for (const f of w.soldiers) {
        if (f === this || f.team !== this.team || !f.alive) continue;
        const fx = f.dest ? f.dest.x : f.x;
        const fy = f.dest ? f.dest.y : f.y;
        if (Math.abs(fx - sx) < 3 && Math.abs(fy - sy) < 2) score -= 2;
      }
      if (score > best) {
        best = score;
        bx = sx;
        by = sy;
      }
    }
    return best > -1e9 ? { x: bx, y: by } : null;
  }

  private fire(dt: number, w: World) {
    this.fireCd -= dt;
    const t = this.target;
    if (!t || !t.alive || this.moving || this.throwT > 0 || this.diveT > 0) return;
    if (this.state === "pinned" && !chance(0.02)) return;
    if (this.state === "crew" && this.gun && !this.gun.dead) return;
    if (this.fireCd > 0) return;

    // Behind tall cover, pop up first.
    const cover = w.terrain.coverFacing(this.x, this.y, dirOf(this.team));
    if (cover > this.h * 0.5 && this.peekT <= 0) {
      this.peekT = rnd(0.9, 1.5);
      this.fireCd = 0.3;
      return;
    }

    this.facing = Math.sign(t.x - this.x) || this.facing;
    w.fireBullet(this, t);
    this.flashT = 0.07;
    if (this.role === "mg") {
      if (this.burst <= 0) this.burst = Math.floor(rnd(4, 8));
      this.burst--;
      this.fireCd = this.burst > 0 ? 0.09 : rnd(1.4, 2.4);
    } else {
      this.fireCd = rnd(1.6, 3) * (1 + this.supp);
    }
  }

  private move(dt: number, w: World) {
    const d = this.dest;
    const ground = w.terrain.heightAt(this.x, this.y);
    const climb = this.h * 0.8;
    this.lift += (Math.min(ground, climb) * 0.8 - this.lift) * Math.min(1, dt * 10);
    if (!d) return;
    const next = this.route[0];
    const strayed = this.route.length > 1 && !!next && Math.abs(next.x - this.x) + Math.abs(next.y - this.y) > 3;
    if (this.routeFor !== d || strayed) {
      this.routeFor = d;
      this.route = w.terrain.path(this.x, this.y, d.x, d.y) ?? [d];
    }
    const wp = this.route[0] ?? d;

    const dx = wp.x - this.x;
    const dy = wp.y - this.y;
    const dist = Math.hypot(dx, dy * 1.5);
    if (dist < 0.7 && this.route.length > 1) {
      this.route.shift();
      return;
    }
    if (dist < 0.7) {
      this.dest = null;
      if (this.state === "retreat" && (this.x < -8 || this.x > W + 8)) this.state = "fled";
      else if (this.state === "retreat") this.state = "cover";
      return;
    }

    const s = scaleAt(this.y);
    const run = this.state === "retreat" || this.supp > 0.15 || this.contactT > w.t - 5;
    let speed = (run ? 17 : 11) * (0.35 + 0.65 * s);
    if (this.state === "pinned") speed *= 0.3;
    if (w.terrain.kindAt(this.x, this.y) === "wire") speed *= 0.3;
    if (ground > 1) speed *= 0.45;
    const step = Math.min(speed * dt, dist);
    const nx = this.x + (dx / dist) * step;
    const ny = this.y + (dy / dist) * step * 0.6;

    // Something solid landed on us (a wreck, rubble): always allow stepping out.
    if (!w.terrain.blocked(nx, ny) || w.terrain.blocked(this.x, this.y)) {
      this.x = nx;
      this.y = ny;
      this.stuckT = Math.max(0, this.stuckT - dt * 0.5);
    } else {
      // Off the route somehow: nudge sideways and plan again.
      const side = this.avoid * (step + 0.35);
      if (!w.terrain.blocked(this.x, this.y + side)) this.y += side;
      else if (!w.terrain.blocked(this.x, this.y - side)) {
        this.avoid = -this.avoid;
        this.y -= side;
      }
      this.routeFor = null;
      this.stuckT += dt;
      if (this.stuckT > 1.5) {
        this.stuckT = 0;
        this.dest = { x: this.x + (dx > 0 ? 6 : -6), y: clamp(this.y + this.avoid * 6, 20, H - 2) };
        this.routeFor = null;
      }
    }
    this.y = clamp(this.y, WALK_TOP, H - 1);
    this.facing = Math.sign(dx) || this.facing;
  }

  private choosePose(w: World) {
    if (this.throwT > 0) {
      this.pose = "throw";
      return;
    }
    if (this.moving) {
      if (this.state === "pinned") this.pose = "crawl";
      else if (this.lift > 1) this.pose = "climb";
      else this.pose = this.state === "retreat" || this.supp > 0.15 || this.contactT > w.t - 5 ? "run" : "walk";
      return;
    }
    if (this.target) this.facing = Math.sign(this.target.x - this.x) || this.facing;
    if (this.state === "crew") {
      this.pose = this.gun && this.gun.recoil > 0.3 ? "crouch" : "stand";
      return;
    }
    if (this.diveT > 0 || this.state === "pinned") {
      this.pose = "prone";
      return;
    }
    const cover = w.terrain.coverFacing(this.x, this.y, dirOf(this.team));
    const inCrater = w.terrain.crater[Math.round(this.y) * W + Math.round(this.x)] === 1;
    if (this.peekT > 0) this.pose = "aim";
    else if (cover >= this.h * 0.3) this.pose = "crouch";
    else if (inCrater || this.supp > 0.3) this.pose = "prone";
    else this.pose = this.target ? "crouch" : "stand";
  }

  draw(f: Frame, w: World) {
    if (this.state === "fled") return;
    const p = PALETTES[this.team];
    if (this.lift < 1 && this.pose !== "dead") {
      const shadow = hex("#000000");
      for (let i = -1; i <= 1; i++) f.blend(this.x + i, this.y, shadow, i === 0 ? 0.3 : 0.15, this.y - 0.4);
    }
    const [mx, my] = drawSoldier(f, this.x, this.y, this.lift, this.h, this.pose, this.phase, this.facing, p, this.flashT > 0);
    if (this.flashT > 0) w.lights.add(mx, my, 10, hex("#ffc870"), 1.2);
    if (this.shoutT > 0) drawShout(f, Math.round(this.x), Math.round(this.y - this.lift - this.h), this.shoutT);
  }
}

export class Tank {
  x: number;
  y: number;
  facing: number;
  turretFacing: number;
  hp = 8;
  dead = false;
  turretGone = false;
  recoil = 0;
  tread = 0;
  elev = 0.04;
  cd = rnd(3, 5);
  mgCd = 1;
  mgBurst = 0;
  aimT = 0;
  idleT = 0;
  burnT = 0;
  flashT = 0;
  thinkT = 0;
  target: Soldier | Tank | Gun | null = null;
  mgTarget: Soldier | null = null;
  private laneY: number;

  constructor(
    readonly team: Team,
    x: number,
    y: number,
  ) {
    this.x = x;
    this.y = y;
    this.laneY = y;
    this.facing = dirOf(team);
    this.turretFacing = this.facing;
  }

  get k() {
    return scaleAt(this.y);
  }

  get muzzleZ() {
    return 9.5 * this.k;
  }

  damage(w: World, dmg: number, by: Team) {
    if (this.dead) return;
    this.hp -= dmg;
    for (let i = 0; i < 8; i++)
      w.particles.add({ kind: "spark", x: this.x + rnd(-6, 6) * this.k, y: this.y, z: rnd(3, 8) * this.k, vx: rnd(-30, 30), vz: rnd(10, 40), c: hex("#ffe08a"), life: 0.5 });
    if (this.hp <= 0) w.destroyTank(this, by);
  }

  update(dt: number, w: World) {
    if (this.dead) {
      this.burnT += dt;
      return;
    }
    this.recoil = Math.max(0, this.recoil - dt * 8);
    this.flashT -= dt;
    this.cd -= dt;
    this.mgCd -= dt;

    if ((this.thinkT -= dt) <= 0) {
      this.thinkT = 0.4;
      this.pickTargets(w);
      this.idleT = this.target ? 0 : this.idleT + 0.4;
    }

    const k = this.k;
    const t = this.target;
    let speed = 0;
    if (t && this.cd < 1.5) {
      this.aimT += dt;
    } else {
      this.aimT = 0;
      const friends = w.soldiers.filter((s) => s.team === this.team && s.alive && s.role !== "crew");
      const front = friends.length ? friends.reduce((a, s) => a + s.x, 0) / friends.length : this.x + this.facing * 40;
      const goal = clamp(front + this.facing * 18, 30, W - 30);
      const prey = this.idleT > 15 ? w.nearestEnemy(this.team, this.x, this.y) : null;
      const gap = (prey ? clamp(prey.x - this.facing * 60, 30, W - 30) : goal) - this.x;
      if (Math.abs(gap) > 3) {
        speed = Math.sign(gap) * 7 * (0.3 + 0.7 * k);
        if (this.hp <= 3 && t instanceof Tank) speed = -this.facing * 3 * k;
      }
    }

    if (speed) {
      const ahead = this.x + Math.sign(speed) * 22 * k;
      let blocked = false;
      for (let dy = 0; dy < 3; dy++) {
        const kind = w.terrain.kindAt(ahead, this.y - dy);
        if (kind === "building" || kind === "wreck" || kind === "hedgehog") blocked = true;
      }
      if (blocked) {
        this.y += (this.y > this.laneY - 2 ? -1 : 1) * 3 * dt;
        speed *= 0.3;
      } else {
        this.y += clamp(this.laneY - this.y, -1, 1) * dt;
      }
      this.y = clamp(this.y, 26, H - 2);
      this.crush(w, ahead);
      this.x += speed * dt;
      this.tread += (speed * dt) / k;
      if (chance(dt * 8)) w.particles.add({ kind: "chunk", x: this.x - this.facing * 18 * k, y: this.y, z: 1, vx: -speed * 2, vz: rnd(8, 20), c: hex("#eef2f4"), life: 1 });
    }

    this.turretFacing = t ? Math.sign(t.x - this.x) || this.facing : this.facing;
    if (t && this.aimT > 1.1 && this.cd <= 0) {
      w.fireShell(this, t);
      this.cd = rnd(4, 6.5);
      this.recoil = 4;
      this.flashT = 0.09;
      this.aimT = 0;
    }

    const m = this.mgTarget;
    if (m && m.alive && this.mgCd <= 0) {
      if (this.mgBurst <= 0) this.mgBurst = Math.floor(rnd(5, 10));
      this.mgBurst--;
      this.mgCd = this.mgBurst > 0 ? 0.08 : rnd(1.2, 2.2);
      w.fireBullet(this, m);
    }
  }

  private pickTargets(w: World) {
    const range = 300 * w.visibility;
    let best: Soldier | Tank | Gun | null = null;
    let bestScore = 1e9;
    const z = this.muzzleZ;
    for (const e of w.tanks) {
      if (e.team === this.team || e.dead) continue;
      const d = groundDist(this.x, this.y, e.x, e.y);
      if (d < range && w.canSeeFrom(this.x, this.y, z, e.x, e.y, 6 * e.k) && d - 120 < bestScore) {
        best = e;
        bestScore = d - 120;
      }
    }
    let mg: Soldier | null = null;
    let mgD = 1e9;
    for (const e of w.soldiers) {
      if (e.team === this.team || !e.alive) continue;
      const d = groundDist(this.x, this.y, e.x, e.y);
      if (d > range || !w.canSeeFrom(this.x, this.y, z, e.x, e.y, e.h * e.exposure)) continue;
      if (d < 170 && d < mgD) {
        mg = e;
        mgD = d;
      }
      const dug = e.inCover(w) ? -40 : 0;
      if (d + dug < bestScore) {
        best = e;
        bestScore = d + dug;
      }
    }
    for (const g of w.guns) {
      if (g.team === this.team || g.dead) continue;
      const d = groundDist(this.x, this.y, g.x, g.y);
      if (d < range && d - 60 < bestScore && w.canSeeFrom(this.x, this.y, z, g.x, g.y, 4)) {
        best = g;
        bestScore = d - 60;
      }
    }
    this.target = best;
    this.mgTarget = mg;
  }

  /** Roll over fences, wire, sandbags and low walls in the tank's path. */
  private crush(w: World, ahead: number) {
    const k = this.k;
    for (let dy = 0; dy < 3; dy++) {
      const o = w.terrain.objectAt(ahead, this.y - dy);
      if (!o) continue;
      const col = Math.round(ahead) - o.x;
      const lowWall = (o.kind === "wall" || o.kind === "rubble") && (o.colH[col] ?? 99) < 12 * k;
      if (!CRUSHABLE[o.kind] && !lowWall) continue;
      const base = o.base[col] ?? o.foot;
      const bits = w.terrain.carve(o, ahead, base - 3 * k, 4 * k, 1.4);
      for (const c of bits.slice(0, 12)) {
        w.particles.add({ kind: "chunk", x: ahead + rnd(-2, 2), y: this.y + rnd(-1, 1), z: rnd(1, 5) * k, vx: rnd(-15, 15), vy: rnd(-3, 3), vz: rnd(10, 35), c, life: 3, stamp: true });
      }
      if (bits.length && lowWall) w.shake = Math.max(w.shake, 0.4);
    }
  }

  draw(f: Frame, w: World) {
    const [mx, my] = drawTank(f, this.x, this.y, PALETTES[this.team], {
      facing: this.facing,
      turretFacing: this.turretFacing,
      recoil: this.recoil,
      tread: this.tread,
      dead: this.dead,
      turretGone: this.turretGone,
      elev: this.elev,
      flash: this.flashT > 0,
    });
    if (this.flashT > 0) w.lights.add(mx, my, 30, hex("#ffc060"), 2);
    if (this.mgCd > 0.06 && this.mgBurst > 0) w.lights.add(mx, my + 2, 8, hex("#ffc060"), 0.8);
  }
}

export class Gun {
  hp = 3;
  dead = false;
  recoil = 0;
  elev = 0.55;
  cd = 0;
  readyAt = 0;
  mission: { x: number; y: number; n: number } | null = null;
  readonly facing: number;
  crew: Soldier[] = [];

  constructor(
    readonly team: Team,
    readonly x: number,
    readonly y: number,
  ) {
    this.facing = dirOf(team);
  }

  get manned() {
    return !this.dead && this.crew.some((c) => c.alive);
  }

  damage(w: World, dmg: number) {
    if (this.dead) return;
    this.hp -= dmg;
    if (this.hp <= 0) {
      this.dead = true;
      this.mission = null;
      w.burn(this.x, this.y, 0, 18);
    }
  }

  update(dt: number, w: World) {
    this.recoil = Math.max(0, this.recoil - dt * 2.5);
    if (!this.mission || !this.manned) return;
    const goal = clamp(0.35 + Math.abs(this.mission.x - this.x) / 900, 0.35, 1.1);
    this.elev += (goal - this.elev) * Math.min(1, dt * 3);
    if ((this.cd -= dt) > 0) return;
    const m = this.mission;
    w.fireArtillery(this, m.x + rnd(-9, 9) * scaleAt(m.y), clamp(m.y + rnd(-4, 4), 16, H - 2));
    this.recoil = 1;
    this.cd = rnd(0.9, 1.4);
    if (--m.n <= 0) {
      this.mission = null;
      this.readyAt = w.t + 22;
    }
  }

  draw(f: Frame, w: World) {
    const [mx, my] = drawGun(f, this.x, this.y, this.facing, this.elev, this.recoil, PALETTES[this.team], this.dead);
    if (this.recoil > 0.85) w.lights.add(mx, my, 36, hex("#ffc060"), 2.2);
  }
}
