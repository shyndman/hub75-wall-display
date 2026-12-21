import { W, chance, clamp, dirOf, groundDist, rnd, type Team } from "./core";
import type { World } from "./world";

export type Posture = "deploy" | "fortify" | "hold" | "attack";

/**
 * A side's overall plan. Squads still act on local orders; this only sets the
 * mood: walk up to a line, dig in, wait (for minutes), and now and then attack.
 */
export class Command {
  posture: Posture = "deploy";
  /** The x the side digs in on; squads don't advance past it unless attacking. */
  line: number;
  private until = 0;
  private strengthAtAttack = 0;
  private nextRaid = 0;
  private nextFlare = 0;

  constructor(readonly team: Team) {
    this.line = team === 0 ? 150 : W - 150;
  }

  /** A fresh army arrives: start over from deploying. */
  deploy(w: World) {
    this.posture = "deploy";
    this.line = this.team === 0 ? 150 : W - 150;
    this.until = w.t + 150;
  }

  update(w: World) {
    const dir = dirOf(this.team);
    const men = w.soldiers.filter((s) => s.team === this.team && s.alive && s.role !== "crew");
    if (!men.length) return;

    switch (this.posture) {
      case "deploy":
        if (w.t > this.until || men.every((s) => (s.x - this.line) * dir > -25)) {
          this.posture = "fortify";
          this.until = w.t + rnd(180, 260);
          this.assignBuilders(w);
        }
        break;
      case "fortify":
        if (w.t > this.until) {
          this.posture = "hold";
          this.until = w.t + rnd(360, 600);
        }
        break;
      case "hold":
        if (w.t > this.until && w.commands.every((c) => c.posture !== "attack" && c.posture !== "deploy")) {
          this.posture = "attack";
          this.strengthAtAttack = men.length;
          this.until = w.t + rnd(150, 240);
        } else if (w.t > this.until) {
          this.until = w.t + rnd(20, 60);
        }
        this.planRaid(w);
        break;
      case "attack": {
        const enemy = w.commands[this.team === 0 ? 1 : 0];
        const through = men.some((s) => (s.x - enemy.line) * dir > 0);
        if (men.length <= this.strengthAtAttack * 0.6 || w.t > this.until || through) {
          // Dig in wherever the attack got to.
          const xs = men.map((s) => s.x).sort((a, b) => a - b);
          this.line = clamp(xs[Math.floor(xs.length / 2)], 40, W - 40);
          this.posture = "hold";
          this.until = w.t + rnd(420, 720);
        }
        break;
      }
    }

    // At night, nervous sentries put up a flare now and then.
    if (w.darkness > 0.5 && w.t > this.nextFlare) {
      this.nextFlare = w.t + rnd(45, 110);
      const s = men[Math.floor(Math.random() * men.length)];
      w.fireFlare(s);
    }
  }

  /** Riflemen without decent cover build sandbag walls; MG assistants build nests. */
  private assignBuilders(w: World) {
    for (const s of w.soldiers) {
      if (s.team !== this.team || !s.alive) continue;
      if ((s.role === "rifle" && !s.leader) || s.role === "ammo") s.wantsToBuild = true;
    }
  }

  /** On quiet nights, send two steady men to crawl over and throw grenades. */
  private planRaid(w: World) {
    if (w.darkness < 0.5 || w.t < this.nextRaid) return;
    this.nextRaid = w.t + rnd(150, 300);
    if (!chance(0.5)) return;
    const men = w.soldiers.filter((s) => s.team === this.team && s.alive && s.role === "rifle" && !s.leader && s.fear < 0.4 && !s.raid);
    if (men.length < 2) return;
    const a = men[Math.floor(Math.random() * men.length)];
    const b = men.filter((s) => s !== a).sort((p, q) => groundDist(p.x, p.y, a.x, a.y) - groundDist(q.x, q.y, a.x, a.y))[0];
    const prey = w.soldiers
      .filter((e) => e.team !== this.team && e.alive && e.role !== "crew")
      .sort((p, q) => groundDist(p.x, p.y, a.x, a.y) - groundDist(q.x, q.y, a.x, a.y))[0];
    if (!prey) return;
    for (const s of [a, b]) s.raid = { x: prey.x, y: prey.y, stage: "go", t: w.t, home: { x: s.x, y: s.y } };
  }
}
