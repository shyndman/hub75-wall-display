import { H, W, chance, clamp, dirOf, groundDist, hex, mix, pick, rnd, scaleAt, type Team } from "./core";
import { Command } from "./command";
import { Crate, Dog, Plane } from "./events";
import { Frame } from "./frame";
import { Lights, Particles, Shockwaves, Snowfall, ambientAt, present } from "./fx";
import { PALETTES, drawTank } from "./sprites";
import { MapObject, Terrain, type Hit, type Kind } from "./terrain";
import { Gun, Soldier, Tank, type Order } from "./units";

interface Tracer {
  x0: number;
  y0: number;
  z0: number;
  x1: number;
  y1: number;
  z1: number;
  t: number;
  dur: number;
  c: number;
  bright: boolean;
  arrive: () => void;
}

interface Grenade {
  x: number;
  y: number;
  z: number;
  vx: number;
  vy: number;
  vz: number;
  fuse: number;
  marker: boolean;
  team: Team;
  landed: boolean;
}

interface ArtyShell {
  team: Team;
  x0: number;
  y0: number;
  tx: number;
  ty: number;
  t: number;
  flight: number;
  facing: number;
  warned: boolean;
}

interface Flare {
  x: number;
  y: number;
  z: number;
  vx: number;
  vz: number;
  t: number;
}

interface Emitter {
  x: number;
  y: number;
  z: number;
  t: number;
  life: number;
  smoke: number | null;
  fire: boolean;
}

interface TimedLight {
  x: number;
  y: number;
  r: number;
  c: number;
  i: number;
  age: number;
  life: number;
}

interface Ring {
  x: number;
  y: number;
  r: number;
  age: number;
}

interface Delivery {
  to: Soldier;
  order: Order;
  at: number;
}

export interface MapData {
  ground: Uint32Array;
  objects: { kind: Kind; x: number; y: number; w: number; h: number; px: Uint32Array }[];
}

const DAY_LENGTH = 1800;
const MAX_WAVES = 5;
const SMOKE = [hex("#3b3836"), hex("#57524e"), hex("#78726c")];
const DIRT = hex("#4e3e30");

export class World {
  t = 0;
  terrain!: Terrain;
  soldiers: Soldier[] = [];
  tanks: Tank[] = [];
  guns: Gun[] = [];
  readonly particles = new Particles();
  readonly lights = new Lights();
  private readonly waves = new Shockwaves();
  private readonly snow = new Snowfall();
  private readonly frame = new Frame();
  private readonly scratch = new Frame();
  private tracers: Tracer[] = [];
  private grenades: Grenade[] = [];
  private shells: ArtyShell[] = [];
  private flares: Flare[] = [];
  private emitters: Emitter[] = [];
  private timed: TimedLight[] = [];
  private rings: Ring[] = [];
  private deliveries: Delivery[] = [];
  private later: { at: number; fn: () => void }[] = [];
  private squadSizes = new Map<number, number>();
  private orderIds = 0;
  private squadIds = 0;
  private respawnAt: [number, number] = [-1, -1];
  private markerOut: [boolean, boolean] = [false, false];
  private flareReadyAt: [number, number] = [0, 0];
  private wavesFought = 0;
  private fade = 0;
  private resetting = false;
  kills: [number, number] = [0, 0];
  shake = 0;
  visibility = 1;
  darkness = 0;
  wind = 3;
  readonly commands: [Command, Command] = [new Command(0), new Command(1)];
  planes: Plane[] = [];
  crates: Crate[] = [];
  dog = new Dog(-10, 50);
  private nextAir = 0;
  private lastFlareT = -99;

  constructor(private readonly data: MapData) {
    this.reset();
  }

  private reset() {
    const objects = this.data.objects
      .filter((o) => o.kind !== "crater")
      .map((o) => new MapObject(o.kind, o.x, o.y, o.w, o.h, o.px.slice()));
    this.terrain = new Terrain(this.data.ground.slice(), objects);
    // Baked craters are ground decals, and cover for anyone lying in them.
    for (const o of this.data.objects) {
      if (o.kind !== "crater") continue;
      for (let cy = 0; cy < o.h; cy++)
        for (let cx = 0; cx < o.w; cx++) {
          const c = o.px[cy * o.w + cx];
          const x = o.x + cx;
          const y = o.y + cy;
          if (!(c >>> 24) || x < 0 || x >= W || y >= H) continue;
          this.terrain.ground[y * W + x] = c;
          this.terrain.crater[y * W + x] = 1;
        }
    }
    this.terrain.markDirty();
    this.terrain.rebuild();

    this.soldiers = [];
    this.tanks = [];
    this.tracers = [];
    this.grenades = [];
    this.shells = [];
    this.flares = [];
    this.emitters = [];
    this.deliveries = [];
    this.later = [];
    this.particles.list.length = 0;
    this.respawnAt = [-1, -1];
    this.markerOut = [false, false];
    this.wavesFought = 0;
    this.planes = [];
    this.crates = [];
    this.dog = new Dog(-10, 50);
    this.nextAir = this.t + rnd(150, 300);

    this.guns = [new Gun(0, 10, 61), new Gun(1, W - 11, 61)];
    for (const g of this.guns) {
      for (const [dx, dy] of [
        [-6, -2],
        [-3, 2],
      ]) {
        const c = new Soldier(g.team, -1, "crew", g.x + dx * g.facing, g.y + dy);
        c.gun = g;
        c.dest = null;
        g.crew.push(c);
        this.soldiers.push(c);
      }
    }
    this.spawnArmy(0, true);
    this.spawnArmy(1, true);
  }

  private spawnArmy(team: Team, first: boolean) {
    this.commands[team].deploy(this);
    const dir = dirOf(team);
    const edge = team === 0 ? -6 : W + 6;
    for (let q = 0; q < 2; q++) {
      const squad = ++this.squadIds;
      const lane: [number, number] = q === 0 ? [28, 44] : [45, 62];
      this.squadSizes.set(squad, 5);
      // Leader, two riflemen, and an MG team (gunner + assistant).
      const roles = ["rifle", "rifle", "mg", "ammo", "rifle"] as const;
      const squadMen = roles.map((role, j) => {
        const s = new Soldier(team, squad, role, edge - dir * rnd(0, first ? 30 : 50), rnd(...lane));
        s.leader = j === 0;
        s.dest = { x: (team === 0 ? 0 : W) + dir * rnd(30, 75), y: clamp(s.y + rnd(-3, 3), lane[0], lane[1]) };
        return s;
      });
      squadMen[2].partner = squadMen[3];
      squadMen[3].partner = squadMen[2];
      this.soldiers.push(...squadMen);
    }
    if (!this.tanks.some((t) => t.team === team && !t.dead)) {
      this.tanks.push(new Tank(team, team === 0 ? -28 : W + 28, rnd(40, 54)));
    }
  }

  /** One-line state readout, for debugging fast-forwarded runs. */
  summary() {
    const side = (team: Team) => {
      const mine = this.soldiers.filter((s) => s.team === team && s.alive && s.role !== "crew");
      const xs = mine.map((s) => Math.round(s.x)).sort((a, b) => a - b);
      const states = mine.reduce<Record<string, number>>((a, s) => ((a[s.state] = (a[s.state] ?? 0) + 1), a), {});
      return `T${team} n=${mine.length} x=[${xs[0]}..${xs[xs.length - 1]}] ${JSON.stringify(states)} kills=${this.kills[team]}`;
    };
    return `t=${this.t.toFixed(0)} waves=${this.wavesFought} tanks=${this.tanks.map((t) => `${t.team}:${Math.round(t.x)}hp${t.hp}`).join(",")} | ${side(0)} | ${side(1)}`;
  }

  /** Closest living enemy soldier or tank: what a patrol goes hunting for. */
  nearestEnemy(team: Team, x: number, y: number): { x: number; y: number } | null {
    let best: { x: number; y: number } | null = null;
    let bestD = 1e9;
    for (const e of [...this.soldiers, ...this.tanks]) {
      if (e.team === team || (e instanceof Soldier ? !e.alive || e.role === "crew" : e.dead)) continue;
      const d = groundDist(x, y, e.x, e.y);
      if (d < bestD) {
        best = e;
        bestD = d;
      }
    }
    return best;
  }

  squadSize(_team: Team, squad: number) {
    return this.squadSizes.get(squad) ?? 5;
  }

  nextOrderId() {
    return ++this.orderIds;
  }

  canSee(s: Soldier, tx: number, ty: number, topZ: number) {
    return this.terrain.trace(s.x, s.y, s.eyeZ, tx, ty, topZ, 3, false) === null;
  }

  canSeeFrom(x: number, y: number, z: number, tx: number, ty: number, tz: number) {
    return this.terrain.trace(x, y, z, tx, ty, tz, 5, false) === null;
  }

  artilleryReady(team: Team) {
    const g = this.guns.find((g) => g.team === team);
    return !!g && g.manned && !g.mission && this.t >= g.readyAt && !this.markerOut[team];
  }

  shout(from: Soldier, order: Order, radius: number) {
    from.shoutT = 0.7;
    this.rings.push({ x: from.x, y: from.y - from.h * 0.6, r: radius, age: 0 });
    for (const s of this.soldiers) {
      if (s === from || s.team !== from.team || !s.alive) continue;
      if (groundDist(s.x, s.y, from.x, from.y) <= radius) this.deliveries.push({ to: s, order, at: this.t + rnd(0.15, 0.45) });
    }
  }

  onDeath(s: Soldier, by: Team) {
    this.kills[by]++;
    for (const f of this.soldiers) {
      if (f.team === s.team && f.alive && groundDist(f.x, f.y, s.x, s.y) < 35) f.fear = Math.min(1, f.fear + 0.3);
    }
    // The assistant takes over the gun.
    if (s.role === "mg" && s.partner?.alive) {
      s.partner.role = "mg";
      s.partner.mgSetup = 0;
      s.partner.partner = null;
    }
    if (!s.leader) return;
    s.leader = false;
    this.later.push({
      at: this.t + 1.5,
      fn: () => {
        const heir = this.soldiers
          .filter((m) => m.team === s.team && m.squad === s.squad && m.alive)
          .sort((a, b) => groundDist(a.x, a.y, s.x, s.y) - groundDist(b.x, b.y, s.x, s.y))[0];
        if (heir) {
          heir.leader = true;
          heir.markers = 1;
          heir.issue(this, heir.order);
        }
      },
    });
  }

  fireBullet(shooter: Soldier | Tank, target: Soldier) {
    const isTank = shooter instanceof Tank;
    const team = shooter.team;
    const sz = isTank ? shooter.muzzleZ - 1 : shooter.eyeZ;
    const aimZ = target.lift + rnd(0.15, 0.95) * target.h * target.exposure;
    const dist = groundDist(shooter.x, shooter.y, target.x, target.y);
    const base = isTank ? 0.04 : shooter.role === "mg" ? 0.025 : 0.045;
    const acc = base * clamp(1.25 - dist / 230, 0.12, 1) * (isTank ? 1 : 1 - shooter.supp * 0.5) * (target.moving ? 0.7 : 1);

    const hit = this.terrain.trace(shooter.x, shooter.y, sz, target.x, target.y, aimZ, 3, true);
    let end: { x: number; y: number; z: number };
    let arrive: () => void;
    if (hit) {
      end = hit;
      arrive = () => this.chip(hit);
    } else if (chance(acc)) {
      end = { x: target.x, y: target.y, z: aimZ };
      arrive = () => target.hit(this, team);
    } else {
      const past = Math.sign(target.x - shooter.x) * rnd(0, 14);
      end = { x: target.x + past + rnd(-2, 2), y: target.y + rnd(-1.5, 1.5), z: 0 };
      arrive = () => this.puff(end.x, end.y);
    }

    const heavy = isTank || shooter.role === "mg";
    for (const e of this.soldiers) {
      if (e.team === team || !e.alive || groundDist(e.x, e.y, target.x, target.y) > 9) continue;
      e.supp = Math.min(1.2, e.supp + (heavy ? 0.1 : 0.05) * (e.inCover(this) ? 0.6 : 1));
      e.fear = Math.min(1, e.fear + (heavy ? 0.04 : 0.02));
    }

    const mz = isTank ? sz : sz - 0.5;
    const mx = shooter.x + (isTank ? shooter.turretFacing * 22 * shooter.k : shooter.facing * shooter.h * 0.5);
    this.tracers.push({
      x0: mx,
      y0: shooter.y,
      z0: mz,
      x1: end.x,
      y1: end.y,
      z1: end.z,
      t: 0,
      dur: Math.max(0.03, dist / 420),
      c: PALETTES[team].tracer,
      bright: heavy || chance(0.3),
      arrive,
    });
  }

  /** Shooting at where the enemy was last seen, not at anyone in particular. */
  fireAt(s: Soldier, x: number, y: number) {
    const sz = s.eyeZ;
    const hit = this.terrain.trace(s.x, s.y, sz, x, y, rnd(0, 3), 3, true);
    const end = hit ?? { x, y, z: 0 };
    for (const e of this.soldiers) {
      if (e.team !== s.team && e.alive && groundDist(e.x, e.y, x, y) < 10) e.supp = Math.min(1.2, e.supp + 0.04);
    }
    this.tracers.push({
      x0: s.x + s.facing * s.h * 0.5,
      y0: s.y,
      z0: sz - 0.5,
      x1: end.x,
      y1: end.y,
      z1: end.z,
      t: 0,
      dur: Math.max(0.03, groundDist(s.x, s.y, x, y) / 420),
      c: PALETTES[s.team].tracer,
      bright: s.role === "mg" || chance(0.3),
      arrive: () => (hit ? this.chip(hit) : this.puff(end.x, end.y)),
    });
  }

  /** One round of a strafing run hits the ground: friend or foe, it doesn't care. */
  strafeHit(x: number, y: number, team: Team) {
    const g = this.terrain.groundColour(x, y);
    // A spurt of dirt and snow, and a spark you can see at night.
    for (let i = 0; i < 5; i++)
      this.particles.add({ kind: "chunk", x, y, z: 0, vx: rnd(-8, 8), vy: rnd(-2, 2), vz: rnd(25, 45), c: chance(0.5) ? mix(g, hex("#ffffff"), 0.3) : DIRT, life: 1.5, stamp: chance(0.3) });
    this.particles.add({ kind: "spark", x, y, z: 0.5, vx: rnd(-6, 6), vz: rnd(5, 15), c: hex("#ffe8a0"), life: 0.2 });
    this.timed.push({ x, y, r: 6, c: hex("#ffd080"), i: 1.4, age: 0, life: 0.08 });
    const o = this.terrain.objectAt(x, y);
    if (o && chance(0.5)) this.terrain.carve(o, x, y - rnd(0, 4), 1, 0.8);
    for (const s of this.soldiers) {
      if (!s.alive) continue;
      const d = groundDist(s.x, s.y, x, y);
      if (d < 2 && !s.inCover(this) && chance(0.3)) s.hit(this, team);
      else if (d < 12) {
        s.supp = Math.min(1.2, s.supp + 0.15);
        s.fear = Math.min(1, s.fear + 0.05);
        s.diveT = Math.max(s.diveT, 1.5);
      }
    }
    for (const t of this.tanks) if (groundDist(t.x, t.y, x, y) < 10 * t.k && chance(0.1)) t.damage(this, 0.3, team);
  }

  /** Now and then a plane: a fighter strafing the enemy line, or a supply drop. */
  private scheduleAir() {
    if (this.t < this.nextAir) return;
    this.nextAir = this.t + rnd(420, 720);
    const team: Team = chance(0.5) ? 0 : 1;
    const dir = dirOf(team);
    const foes = this.soldiers.filter((s) => s.team !== team && s.alive && s.role !== "crew");
    const friends = this.soldiers.filter((s) => s.team === team && s.alive && s.role !== "crew");
    if (foes.length && chance(0.6)) {
      const t = pick(foes);
      this.planes.push(new Plane("fighter", team, dir, t.y, t.x - dir * 35, t.x + dir * 25));
    } else if (friends.length) {
      const f = pick(friends);
      // Crates come down in the near field, where a plane that big would drop them.
      const y = rnd(46, H - 3);
      this.planes.push(new Plane("transport", team, chance(0.5) ? 1 : -1, y, f.x - dir * 16, f.x - dir * 2));
    }
  }

  /** A bullet strikes cover: stone chips and the odd pixel knocked loose. */
  private chip(hit: Hit) {
    const o = hit.obj;
    if (!o) return;
    const sy = hit.y - hit.z;
    const col = Math.round(hit.x) - o.x;
    const row = Math.round(sy) - o.y;
    const c = col >= 0 && col < o.w && row >= 0 && row < o.h ? o.px[row * o.w + col] : 0;
    if (chance(0.25)) this.terrain.carve(o, hit.x, sy, 0.8, 0.7);
    for (let i = 0; i < 3; i++)
      this.particles.add({ kind: "spark", x: hit.x, y: hit.y + rnd(0, 1), z: hit.z, vx: rnd(-14, 14), vz: rnd(4, 18), c: c >>> 24 ? c : hex("#cfcfcf"), life: 0.4 });
  }

  private puff(x: number, y: number) {
    const g = this.terrain.groundColour(x, y);
    for (let i = 0; i < 3; i++) this.particles.add({ kind: "spark", x, y, z: 0, vx: rnd(-6, 6), vz: rnd(6, 16), c: mix(g, hex("#ffffff"), 0.4), life: 0.35 });
  }

  fireShell(tank: Tank, target: Soldier | Tank | Gun) {
    const k = tank.k;
    const tf = tank.turretFacing;
    const mx = tank.x + tf * 23 * k;
    const z0 = tank.muzzleZ;
    let tx = target.x;
    let ty = target.y;
    let tz = 2;
    let direct = false;
    if (target instanceof Tank) {
      tz = 5 * target.k;
      direct = chance(0.3);
    } else if (target instanceof Soldier) {
      tz = target.h * 0.4;
      if (target.inCover(this)) {
        tx = target.x + Math.sign(tank.x - target.x) * 2;
        tz = 2;
      }
    }
    const dist = groundDist(tank.x, tank.y, tx, ty);
    if (!direct) {
      tx += rnd(-1, 1) * (dist / 35);
      ty = clamp(ty + rnd(-1, 1) * (dist / 160), 16, H - 1);
    }
    if (target instanceof Tank && !direct) {
      tx += tf * rnd(15, 40);
      tz = 0;
    }
    const hit = this.terrain.trace(mx, tank.y, z0, tx, ty, tz, 6, false);
    const end = hit ?? { x: tx, y: ty, z: tz };
    const team = tank.team;

    this.tracers.push({
      x0: mx,
      y0: tank.y,
      z0,
      x1: end.x,
      y1: end.y,
      z1: end.z,
      t: 0,
      dur: Math.max(0.04, dist / 700),
      c: hex("#fff2b0"),
      bright: true,
      arrive: () => {
        if (!hit && direct && target instanceof Tank) {
          target.damage(this, 3, team);
          this.explode(end.x, end.y, end.z, 1, team, false);
        } else {
          this.explode(end.x, end.y, end.z, target instanceof Soldier ? 1.2 : 1.6, team, true);
        }
      },
    });

    for (let i = 0; i < 5; i++)
      this.particles.add({ kind: "smoke", x: mx + tf * rnd(0, 4), y: tank.y, z: z0, vx: tf * rnd(5, 15), vz: rnd(1, 4), r: rnd(1, 2) * k, grow: 2, c: pick(SMOKE), a: 0.7, life: rnd(1.5, 3) });
    for (let i = 0; i < 10; i++)
      this.particles.add({ kind: "chunk", x: mx + rnd(-4, 4) * k, y: tank.y + rnd(-1, 1), z: 0, vx: tf * rnd(5, 25), vz: rnd(5, 15), c: hex("#eef2f4"), life: 1 });
    this.timed.push({ x: mx, y: tank.y - z0, r: 40, c: hex("#ffc060"), i: 2.2, age: 0, life: 0.12 });
    this.shake = Math.max(this.shake, 0.5);
  }

  fireArtillery(g: Gun, tx: number, ty: number) {
    const k = scaleAt(g.y);
    const mx = g.x + g.facing * 13 * k * Math.cos(g.elev);
    const my = g.y - 1 - 5 * k - 13 * k * Math.sin(g.elev);
    this.shells.push({ team: g.team, x0: mx, y0: my, tx, ty, t: 0, flight: rnd(2.3, 2.8), facing: g.facing, warned: false });
    for (let i = 0; i < 8; i++)
      this.particles.add({ kind: "smoke", x: mx + rnd(-2, 2), y: g.y, z: g.y - my, vx: g.facing * rnd(4, 14), vz: rnd(2, 6), r: rnd(1, 2.5), grow: 2.5, c: pick(SMOKE), a: 0.75, life: rnd(2, 4) });
    for (let i = 0; i < 6; i++) this.particles.add({ kind: "fire", x: mx + g.facing * rnd(0, 3), y: g.y, z: g.y - my, vx: g.facing * rnd(10, 30), vz: rnd(-3, 3), r: 1.5, c: 0, life: rnd(0.1, 0.25) });
    this.timed.push({ x: mx, y: my, r: 60, c: hex("#ffc060"), i: 2.6, age: 0, life: 0.15 });
    this.shake = Math.max(this.shake, 0.8);
  }

  throwGrenade(s: Soldier, tx: number, ty: number, marker: boolean) {
    const z0 = s.h * 0.9 + s.lift;
    const dist = groundDist(s.x, s.y, tx, ty);
    const T = clamp(dist / 40, 0.5, 1.4);
    const g = 60;
    tx += rnd(-2, 2);
    ty += rnd(-1, 1);
    this.grenades.push({
      x: s.x,
      y: s.y,
      z: z0,
      vx: (tx - s.x) / T,
      vy: (ty - s.y) / T,
      vz: (0.5 * g * T * T - z0) / T,
      fuse: marker ? 1e9 : T + rnd(0.5, 1),
      marker,
      team: s.team,
      landed: false,
    });
    if (marker) this.markerOut[s.team] = true;
  }

  /** Up goes a flare, unless one is still burning or went up recently. */
  fireFlare(s: Soldier) {
    if (this.t < this.flareReadyAt[s.team] || this.t < this.lastFlareT + 60 || this.flares.length) return;
    this.flareReadyAt[s.team] = this.t + 60;
    this.lastFlareT = this.t;
    this.flares.push({ x: s.x, y: s.y, z: s.h, vx: dirOf(s.team) * rnd(3, 7), vz: 42, t: 0 });
  }

  burn(x: number, y: number, z: number, life: number) {
    this.emitters.push({ x, y, z, t: 0, life, smoke: null, fire: true });
  }

  destroyTank(t: Tank, by: Team) {
    t.dead = true;
    this.kills[by]++;
    const k = t.k;
    t.turretGone = chance(0.5);
    this.explode(t.x, t.y, 5 * k, 2.4, by, false);
    if (t.turretGone) {
      for (let i = 0; i < 30; i++)
        this.particles.add({ kind: "chunk", x: t.x + rnd(-5, 5) * k, y: t.y, z: 10 * k, vx: rnd(-20, 20), vy: rnd(-2, 2), vz: rnd(30, 70), c: pick([PALETTES[t.team].tank, PALETTES[t.team].tankLo, hex("#1a1a1a")]), life: 5, stamp: true });
    }
    this.burn(t.x, t.y, 6 * k, 45);

    // The hulk becomes terrain: cover, and something more to blow apart.
    const s = this.scratch;
    s.px.fill(0);
    s.z.fill(-1);
    drawTank(s, t.x, t.y, PALETTES[t.team], { facing: t.facing, turretFacing: t.turretFacing, recoil: 0, tread: t.tread, dead: true, turretGone: t.turretGone, elev: -0.15, flash: false, lift: 0 });
    let x0 = W;
    let y0 = H;
    let x1 = -1;
    let y1 = -1;
    for (let i = 0; i < W * H; i++) {
      if (s.z[i] < 0) continue;
      const x = i % W;
      const y = (i - x) / W;
      x0 = Math.min(x0, x);
      x1 = Math.max(x1, x);
      y0 = Math.min(y0, y);
      y1 = Math.max(y1, y);
    }
    if (x1 >= 0) {
      const w = x1 - x0 + 1;
      const h = y1 - y0 + 1;
      const px = new Uint32Array(w * h);
      for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) if (s.z[(y0 + y) * W + x0 + x] >= 0) px[y * w + x] = s.px[(y0 + y) * W + x0 + x];
      this.terrain.objects.push(new MapObject("wreck", x0, y0, w, h, px, Math.round(t.y)));
      this.terrain.markDirty();
    }
    this.tanks = this.tanks.filter((x) => x !== t);
  }

  /**
   * An explosion at ground point (x, y), z above the ground. Carves objects,
   * scars the ground, throws debris and people, and bends the picture.
   */
  explode(x: number, y: number, z: number, power: number, team: Team, crater: boolean) {
    const s = scaleAt(y);
    const R = power * (3 + 5 * s);
    const sy = y - z;
    this.timed.push({ x, y: sy, r: 16 * power + 10, c: hex("#ffcf7a"), i: 2.4, age: 0, life: 0.3 });
    this.waves.add(x, sy, power);
    this.shake = Math.max(this.shake, power * 0.55);

    for (let i = 0; i < 10 * power; i++)
      this.particles.add({ kind: "fire", x: x + rnd(-1, 1) * R * 0.3, y, z: z + rnd(0, R * 0.4), vx: rnd(-1, 1) * 12 * power, vz: rnd(4, 26) * power * 0.5, r: rnd(1, 2.4) * s * power, c: 0, life: rnd(0.2, 0.55) });
    const g = this.terrain.groundColour(x, y);
    for (let i = 0; i < 12 * power; i++) {
      const c = chance(0.5) ? mix(g, hex("#ffffff"), rnd(0, 0.3)) : mix(DIRT, g, rnd(0, 0.4));
      this.particles.add({ kind: "chunk", x, y, z: z + 0.5, vx: rnd(-1, 1) * 28 * power, vy: rnd(-1, 1) * 5 * power, vz: rnd(18, 65) * power * 0.6, c, life: 4, stamp: chance(0.35) });
    }
    for (let i = 0; i < 3 * power; i++)
      this.particles.add({ kind: "smoke", x: x + rnd(-1, 1) * R * 0.5, y, z: z + rnd(0, R * 0.5), vx: rnd(-4, 4), vz: rnd(3, 9), r: rnd(1, 2) * s * power, grow: 0.9 * power, c: pick(SMOKE), a: 0.6, life: rnd(2, 4.5) });

    if (crater && z < 2) {
      const k = this.terrain.kindAt(x, y);
      if (k !== "building" && k !== "wreck") this.terrain.stampCrater(x, y, R * 0.5);
    }

    for (const o of this.terrain.objects) {
      if (x + R < o.x || x - R > o.x + o.w || sy + R < o.y || sy - R > o.foot) continue;
      // Only parts of the object standing near the blast's ground row are hit.
      const col = clamp(Math.round(x) - o.x, 0, o.w - 1);
      let near = Infinity;
      for (let cy = 0; cy < o.h; cy++) if (o.px[cy * o.w + col] >>> 24) near = Math.min(near, Math.abs(o.depth[cy * o.w + col] - y));
      if (near > R * 0.6 + 5) continue;
      const bits = this.terrain.carve(o, x, sy - R * 0.2, R * 0.8, 1);
      if (!bits.length) continue;
      for (let i = 0; i < Math.min(40, bits.length); i++) {
        this.particles.add({ kind: "chunk", x: x + rnd(-1, 1) * R * 0.5, y: y + rnd(-1, 1), z: z + rnd(0, R), vx: rnd(-1, 1) * 30 * power, vy: rnd(-4, 4), vz: rnd(15, 55) * power * 0.6, c: pick(bits), life: 4, stamp: chance(0.5) });
      }
      if (o.kind === "building" && power >= 2 && chance(0.35)) this.burn(x, y, Math.max(z, R * 0.5), rnd(20, 40));
      if ((o.kind === "building" || o.kind === "wall" || o.kind === "wreck") && !o.collapsed && o.mass < o.mass0 * 0.42) this.collapse(o);
    }

    for (const u of this.soldiers) {
      if (u.state === "fled" || u.state === "flying") continue;
      const d = groundDist(u.x, u.y, x, y);
      if (u.state === "dead" || u.state === "dying") {
        if (d < R * 0.7) {
          u.state = "flying";
          u.fly = { vx: Math.sign(u.x - x || 1) * rnd(8, 20) * power, vy: 0, vz: rnd(15, 30) * power * 0.5, z: 0.5, spin: rnd(6, 12) };
        }
        continue;
      }
      if (d < R * 0.45) {
        u.blast(this, team, Math.sign(u.x - x || 1) * rnd(12, 26) * power, rnd(22, 40) * power * 0.5);
      } else if (d < R * 0.8 && !u.inCover(this) && chance(0.35)) {
        u.hit(this, team);
      } else if (d < R * 3.5) {
        u.supp = Math.min(1.2, u.supp + (1 - d / (R * 3.5)) * 1.1);
        u.fear = Math.min(1, u.fear + (1 - d / (R * 3.5)) * 0.5);
        u.diveT = Math.max(u.diveT, 1);
      }
    }
    for (const t of this.tanks) if (groundDist(t.x, t.y, x, y) < R * 1.1 + 6 * t.k) t.damage(this, power >= 2 ? 3 : 1, team);
    for (const gun of this.guns) if (groundDist(gun.x, gun.y, x, y) < R * 1.2) gun.damage(this, power >= 2 ? 2 : 1);
  }

  /** A wrecked building or wall slumps into a rubble stub in a cloud of dust. */
  private collapse(o: MapObject) {
    const bits = this.terrain.collapse(o);
    for (let i = 0; i < Math.min(160, bits.length); i++) {
      this.particles.add({ kind: "chunk", x: o.x + rnd(0, o.w), y: o.foot + rnd(-2, 0), z: rnd(1, o.h * 0.8), vx: rnd(-8, 8), vy: rnd(-1, 1), vz: rnd(-5, 15), c: pick(bits), life: 4, stamp: chance(0.5) });
    }
    const dust = mix(pick(bits.length ? bits : SMOKE), hex("#d8d4cc"), 0.5);
    for (let i = 0; i < o.w / 2; i++)
      this.particles.add({ kind: "smoke", x: o.x + rnd(0, o.w), y: o.foot, z: rnd(0, o.h * 0.5), vx: rnd(-6, 6), vz: rnd(1, 5), r: rnd(1.5, 2.5), grow: 1.6, c: dust, a: 0.55, life: rnd(3, 6) });
    this.shake = Math.max(this.shake, 1.2);
  }

  update(dt: number) {
    this.t += dt;
    this.wind = 3 + 3 * Math.sin(this.t * 0.04);
    const amb = ambientAt(this.t / DAY_LENGTH + 0.12);
    const lum = (amb[0] + amb[1] + amb[2]) / 3;
    this.darkness = 1 - lum;
    this.visibility = this.flares.length ? 1 : clamp(0.3 + lum * 0.75, 0.3, 1);
    this.terrain.rebuild();

    for (let i = this.deliveries.length - 1; i >= 0; i--) {
      const d = this.deliveries[i];
      if (this.t < d.at) continue;
      d.to.hear(d.order, this);
      this.deliveries.splice(i, 1);
    }
    for (let i = this.later.length - 1; i >= 0; i--) {
      if (this.t < this.later[i].at) continue;
      const fn = this.later[i].fn;
      this.later.splice(i, 1);
      fn();
    }

    for (const c of this.commands) c.update(this);
    for (const s of this.soldiers) s.update(dt, this);
    for (const t of this.tanks) t.update(dt, this);
    for (const g of this.guns) g.update(dt, this);
    this.updateProjectiles(dt);
    this.scheduleAir();
    for (const p of this.planes) p.update(dt, this);
    this.planes = this.planes.filter((p) => !p.done);
    for (const c of this.crates) c.update(dt, this);
    this.crates = this.crates.filter((c) => !c.taken);
    this.dog.update(dt, this);
    this.updateEmitters(dt);
    this.particles.update(dt, this.wind, this.terrain);
    this.waves.update(dt);
    this.snow.update(dt, this.wind);
    this.timed = this.timed.filter((l) => (l.age += dt) < l.life);
    this.rings = this.rings.filter((r) => (r.age += dt) < 0.5);
    this.shake = Math.max(0, this.shake - dt * 3);

    this.manageWaves(dt);
  }

  private manageWaves(dt: number) {
    for (const team of [0, 1] as const) {
      const active = this.soldiers.some((s) => s.team === team && s.alive && s.role !== "crew");
      if (!active && this.respawnAt[team] < 0) {
        this.respawnAt[team] = this.t + 60;
        this.wavesFought++;
      }
      if (this.respawnAt[team] >= 0 && this.t >= this.respawnAt[team] && !this.resetting) {
        this.respawnAt[team] = -1;
        this.spawnArmy(team, false);
      }
    }

    // Keep the list bounded: old bodies melt into the snow for good.
    const dead = this.soldiers.filter((s) => s.state === "dead");
    if (dead.length > 60) {
      const old = dead.slice(0, dead.length - 60);
      const s = this.scratch;
      s.begin(this.terrain.ground);
      for (const d of old) d.draw(s, this);
      this.terrain.ground.set(s.px);
      this.soldiers = this.soldiers.filter((x) => !old.includes(x));
    }
    this.soldiers = this.soldiers.filter((s) => s.state !== "fled");

    const ruined = this.terrain.objects.reduce((a, o) => a + (o.mass0 - o.mass), 0) / this.terrain.objects.reduce((a, o) => a + o.mass0, 1);
    if (!this.resetting && (this.wavesFought >= MAX_WAVES || ruined > 0.45)) this.resetting = true;
    if (this.resetting) {
      this.fade += dt / 3;
      if (this.fade >= 1) {
        this.resetting = false;
        this.reset();
      }
    } else {
      this.fade = Math.max(0, this.fade - dt / 2);
    }
  }

  private updateProjectiles(dt: number) {
    for (const tr of this.tracers) {
      tr.t += dt;
      if (tr.t >= tr.dur) tr.arrive();
    }
    this.tracers = this.tracers.filter((tr) => tr.t < tr.dur);

    for (const g of this.grenades) {
      g.fuse -= dt;
      g.vz -= 60 * dt;
      g.x += g.vx * dt;
      g.y = clamp(g.y + g.vy * dt, 15, H - 1);
      g.z += g.vz * dt;
      if (g.z <= 0) {
        g.z = 0;
        g.vz = -g.vz * 0.3;
        g.vx *= 0.4;
        g.vy *= 0.4;
        if (!g.landed) {
          g.landed = true;
          if (g.marker) this.markTarget(g);
        }
      }
      if (g.fuse <= 0) this.explode(g.x, g.y, g.z, 1, g.team, true);
    }
    this.grenades = this.grenades.filter((g) => g.fuse > 0 && !(g.marker && g.landed));

    for (const sh of this.shells) {
      sh.t += dt;
      if (!sh.warned && sh.t > sh.flight - 1.1) {
        sh.warned = true;
        for (const s of this.soldiers) if (s.alive && groundDist(s.x, s.y, sh.tx, sh.ty) < 26) s.diveT = rnd(1.6, 2.4);
      }
      if (sh.t >= sh.flight) this.explode(sh.tx, sh.ty, 0, 2.6, sh.team, true);
    }
    this.shells = this.shells.filter((sh) => sh.t < sh.flight);

    for (const f of this.flares) {
      f.t += dt;
      f.vz = Math.max(-3, f.vz - 32 * dt);
      f.z += f.vz * dt;
      f.x += f.vx * dt;
      if (chance(dt * 6)) this.particles.add({ kind: "spark", x: f.x, y: f.y, z: f.z, vx: rnd(-3, 3), vz: -5, c: hex("#fff2c0"), life: 0.8 });
    }
    this.flares = this.flares.filter((f) => f.t < 10 && f.z > 0);
  }

  /** Coloured smoke marks the spot; the battery fires a few seconds later. */
  private markTarget(g: Grenade) {
    this.emitters.push({ x: g.x, y: g.y, z: 0, t: 0, life: 9, smoke: PALETTES[g.team].marker, fire: false });
    this.later.push({
      at: this.t + 1.5,
      fn: () => {
        this.markerOut[g.team] = false;
        const gun = this.guns.find((x) => x.team === g.team);
        if (gun && gun.manned) gun.mission = { x: g.x, y: g.y, n: 3 };
      },
    });
  }

  private updateEmitters(dt: number) {
    for (const e of this.emitters) {
      e.t += dt;
      const fade = Math.min(1, (e.life - e.t) / 6);
      const s = scaleAt(e.y);
      if (e.fire && chance(dt * 30 * fade))
        this.particles.add({ kind: "fire", x: e.x + rnd(-2, 2) * s, y: e.y, z: e.z + rnd(0, 2) * s, vx: rnd(-2, 2), vz: rnd(6, 14) * s, r: rnd(1, 1.8) * s, c: 0, life: rnd(0.3, 0.7) });
      if (chance(dt * (e.smoke ? 8 : 6) * fade))
        this.particles.add({
          kind: "smoke",
          x: e.x + rnd(-1, 1),
          y: e.y,
          z: e.z + 2 * s,
          vx: rnd(-1, 1),
          vz: rnd(4, 9) * s,
          r: rnd(0.8, 1.4) * s,
          grow: e.smoke ? 1.2 : 0.8,
          c: e.smoke ?? pick(SMOKE),
          a: e.smoke ? 0.65 : 0.5,
          life: rnd(3, 6),
        });
    }
    this.emitters = this.emitters.filter((e) => e.t < e.life);
  }

  render(out: Uint32Array) {
    const f = this.frame;
    const L = this.lights;
    L.list = [];
    f.begin(this.terrain.ground);

    for (const o of this.terrain.objects) {
      for (let cy = 0; cy < o.h; cy++) {
        for (let cx = 0; cx < o.w; cx++) {
          const c = o.px[cy * o.w + cx];
          if (c >>> 24) f.plot(o.x + cx, o.y + cy, c, o.depth[cy * o.w + cx]);
        }
      }
    }
    for (const g of this.guns) g.draw(f, this);
    for (const t of this.tanks) t.draw(f, this);
    for (const s of this.soldiers) s.draw(f, this);
    this.dog.draw(f);
    for (const c of this.crates) c.draw(f);
    this.particles.draw(f, L);
    for (const p of this.planes) p.draw(f, this);

    for (const tr of this.tracers) {
      const u = tr.t / tr.dur;
      const x = tr.x0 + (tr.x1 - tr.x0) * u;
      const y = tr.y0 + (tr.y1 - tr.y0) * u;
      const z = tr.z0 + (tr.z1 - tr.z0) * u;
      const len = Math.hypot(tr.x1 - tr.x0, tr.y1 - tr.y0) || 1;
      const ux = (tr.x1 - tr.x0) / len;
      const uy = (tr.y1 - tr.y0 - (tr.z1 - tr.z0)) / len;
      const tail = tr.bright ? 4 : 2;
      for (let i = 0; i < tail; i++) f.blend(x - ux * i, y - z - uy * i, tr.c, (tr.bright ? 1 : 0.55) * (1 - i / tail), y);
      if (tr.bright) L.add(x, y - z, 6, tr.c, 0.5);
    }
    for (const g of this.grenades) f.plot(g.x, g.y - g.z, hex("#1a1a14"), g.y + 0.3);
    for (const sh of this.shells) {
      if (sh.t < 0.45) {
        const u = sh.t / 0.45;
        const x = sh.x0 + sh.facing * u * 25;
        const y = sh.y0 - u * 60;
        f.blend(x, y, hex("#ffe8a0"), 1, 999);
        f.blend(x - sh.facing, y + 2, hex("#ffe8a0"), 0.4, 999);
      }
      const left = sh.flight - sh.t;
      if (left < 0.3) {
        const u = 1 - left / 0.3;
        const x = sh.tx - sh.facing * (1 - u) * 18;
        const y = sh.ty - (1 - u) * 70;
        f.blend(x, y, hex("#ffffff"), 1, 999);
        f.blend(x - sh.facing, y - 3, hex("#ffffff"), 0.5, 999);
        f.blend(x - sh.facing * 2, y - 6, hex("#ffffff"), 0.25, 999);
      }
    }
    for (const fl of this.flares) {
      const y = fl.y - fl.z;
      f.plot(fl.x, y, hex("#ffffff"), 999);
      f.disc(fl.x, y, 2.5, hex("#fff4d0"), 0.5, 999);
      L.add(fl.x, y, 150, hex("#fff0d0"), 1.1);
    }
    for (const e of this.emitters) {
      if (!e.fire) continue;
      const fade = Math.min(1, (e.life - e.t) / 6);
      L.add(e.x, e.y - e.z - 2, 26 * scaleAt(e.y) + 10, hex("#ff9a40"), (1 + Math.sin(this.t * 23 + e.x) * 0.25) * fade);
    }
    for (const r of this.rings) {
      const rad = r.r * (r.age / 0.5);
      const a = 0.28 * (1 - r.age / 0.5);
      const n = Math.max(12, Math.round(rad * 3));
      for (let i = 0; i < n; i++) {
        const ang = (i / n) * Math.PI * 2;
        f.blend(r.x + Math.cos(ang) * rad, r.y + Math.sin(ang) * rad * 0.3, hex("#ffffff"), a, 999);
      }
    }
    this.snow.draw(f);
    for (const l of this.timed) L.add(l.x, l.y, l.r, l.c, l.i * (1 - l.age / l.life));

    const amb = ambientAt(this.t / DAY_LENGTH + 0.12);
    const k = 1 - this.fade;
    const sx = this.shake > 0.05 ? Math.round(rnd(-1, 1) * this.shake) : 0;
    const sy = this.shake > 0.05 ? Math.round(rnd(-1, 1) * this.shake * 0.6) : 0;
    if (k < 1) for (const l of L.list) ((l.R *= k), (l.G *= k), (l.B *= k));
    present(f, out, [amb[0] * k, amb[1] * k, amb[2] * k], L, this.waves, sx, sy);
  }
}

