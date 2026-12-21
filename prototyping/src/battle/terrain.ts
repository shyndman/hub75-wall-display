import { H, HORIZON, W, bodyH, chance, clamp, hex, mix, rnd } from "./core";

export type Kind =
  | "building"
  | "wall"
  | "fence"
  | "sandbags"
  | "wire"
  | "hedge"
  | "hedgehog"
  | "rubble"
  | "crater"
  | "debris"
  | "tree"
  | "wreck";

/** How much of a bullet an object stops (porous things let some through). */
export const COVER: Record<Kind, number> = {
  building: 1,
  wall: 1,
  sandbags: 1,
  rubble: 0.85,
  wreck: 1,
  hedge: 0.55,
  hedgehog: 0.45,
  fence: 0.35,
  tree: 0.35,
  wire: 0.05,
  debris: 0,
  crater: 0,
};

/** Footprint depth in ground rows. */
const THICK: Record<Kind, number> = {
  building: 5,
  wall: 2,
  sandbags: 2,
  rubble: 2,
  wreck: 3,
  hedge: 2,
  hedgehog: 1,
  fence: 1,
  tree: 1,
  wire: 1,
  debris: 0,
  crater: 0,
};

/**
 * Low obstacles stand this tall relative to a soldier at the same depth. Their
 * painted column height also includes how far they recede, which would make a
 * waist-high wall read as a cliff.
 */
const HEIGHT_CAP: Partial<Record<Kind, number>> = {
  wall: 0.62,
  sandbags: 0.55,
  rubble: 0.5,
  hedge: 0.7,
  fence: 0.6,
  hedgehog: 0.6,
  wire: 0.4,
  wreck: 1.1,
};

/** Only these stop a walker; everything else gets climbed over. */
const IMPASSABLE: Partial<Record<Kind, true>> = { building: true, wreck: true };

/** Extra path cost per obstacle cell climbed over. */
const CLIMB_COST = 12;

/** Soldiers keep to the ground nearer than this row. */
export const WALK_TOP = 22;

/** Things a tank rolls straight over. */
export const CRUSHABLE: Partial<Record<Kind, true>> = {
  fence: true,
  wire: true,
  hedge: true,
  debris: true,
  tree: true,
  sandbags: true,
  rubble: true,
};

/**
 * The ground row each pixel's surface stands on. Surfaces are taken as upright,
 * so a vertical run of pixels stands on the row of its bottom pixel. A low
 * obstacle can only be so tall, so pixels higher above their run's bottom than
 * that belong to a part of it receding behind, standing that height below them.
 */
function surfaceDepths(kind: Kind, y: number, w: number, h: number, px: Uint32Array) {
  const out = new Int16Array(w * h).fill(-1);
  const cap = HEIGHT_CAP[kind];
  for (let cx = 0; cx < w; cx++) {
    let bottom = -1;
    for (let cy = h - 1; cy >= 0; cy--) {
      const i = cy * w + cx;
      if (!(px[i] >>> 24)) {
        bottom = -1;
        continue;
      }
      if (bottom < 0) bottom = y + cy;
      out[i] = cap ? Math.min(bottom, Math.round(y + cy + cap * bodyH(bottom))) : bottom;
    }
  }
  return out;
}

export class MapObject {
  /** Per-pixel ground row (depth), fixed at creation so damage never shifts what is left. */
  readonly depth: Int16Array;
  readonly colH: Uint8Array;
  mass = 0;
  mass0: number;
  collapsed = false;
  burning = 0;
  constructor(
    readonly kind: Kind,
    readonly x: number,
    readonly y: number,
    readonly w: number,
    readonly h: number,
    readonly px: Uint32Array,
    flatDepth?: number,
  ) {
    this.depth = flatDepth === undefined ? surfaceDepths(kind, y, w, h, px) : new Int16Array(w * h).fill(flatDepth);
    this.colH = new Uint8Array(w);
    this.recompute();
    this.mass0 = this.mass;
  }

  /** Bottom row of the object's bounding box. */
  get foot() {
    return this.y + this.h;
  }

  recompute() {
    let mass = 0;
    for (let cx = 0; cx < this.w; cx++) {
      let n = 0;
      for (let cy = 0; cy < this.h; cy++) if (this.px[cy * this.w + cx] >>> 24) n++;
      this.colH[cx] = n;
      mass += n;
    }
    this.mass = mass;
  }
}

/** A sandbag wall being built: its object, finished look, and the order bags go down. */
export interface SandbagJob {
  obj: MapObject;
  plan: Uint32Array;
  bags: number[][];
  next: number;
}

const SANDBAG = hex("#9c8558");
const SANDBAG_LIGHT = hex("#b8a070");
const SANDBAG_SEAM = hex("#6e5c3c");

export interface Hit {
  x: number;
  y: number;
  z: number;
  obj: MapObject | null;
}

const DIRT = hex("#5b4a3a");
const SCORCH = hex("#2a2622");

export class Terrain {
  readonly ground: Uint32Array;
  readonly objects: MapObject[];
  /** Raw obstacle height (pixels) standing on each ground cell. */
  readonly height = new Float32Array(W * H);
  /** Object index owning each ground cell, -1 for open ground. */
  readonly owner = new Int16Array(W * H);
  /** Ground cells inside a crater: prone soldiers there are in cover. */
  readonly crater = new Uint8Array(W * H);
  /** Cover spots per team: cells just on that team's side of an obstacle. */
  spots: [Int32Array, Int32Array] = [new Int32Array(0), new Int32Array(0)];
  private dirty = true;

  constructor(ground: Uint32Array, objects: MapObject[]) {
    this.ground = ground;
    this.objects = objects;
  }

  markDirty() {
    this.dirty = true;
  }

  rebuild() {
    if (!this.dirty) return;
    this.dirty = false;
    this.height.fill(0);
    this.owner.fill(-1);

    // Every pixel stands on its own ground row; how far above it the pixel is
    // gives the obstacle's height there.
    this.objects.forEach((o, k) => {
      const thick = THICK[o.kind];
      if (!thick) return;
      for (let cy = 0; cy < o.h; cy++) {
        for (let cx = 0; cx < o.w; cx++) {
          const p = cy * o.w + cx;
          if (!(o.px[p] >>> 24)) continue;
          const x = o.x + cx;
          if (x < 0 || x >= W) continue;
          const d = o.depth[p];
          const above = d - (o.y + cy) + 1;
          for (let t = 0; t < thick; t++) {
            const gy = d - t;
            if (gy < HORIZON || gy >= H) continue;
            const i = gy * W + x;
            if (above > this.height[i]) {
              this.height[i] = above;
              this.owner[i] = k;
            }
          }
        }
      }
    });

    for (const team of [0, 1] as const) {
      const side = team === 0 ? -1 : 1;
      const found = new Set<number>();
      for (let y = WALK_TOP; y < H; y++) {
        for (let x = 2; x < W - 2; x++) {
          const i = y * W + x;
          if (this.crater[i]) found.add(i);
          const k = this.owner[i];
          if (k < 0 || this.height[i] < 2 || COVER[this.objects[k].kind] < 0.35) continue;
          for (const off of [1, 2]) {
            const j = i + side * off;
            if (this.height[j] === 0) found.add(j);
          }
        }
      }
      this.spots[team] = Int32Array.from(found);
    }
  }

  /** Effective cover height at a cell (raw height times how much it stops). */
  coverAt(i: number) {
    const k = this.owner[i];
    return k < 0 ? 0 : this.height[i] * COVER[this.objects[k].kind];
  }

  /** Best cover in front of (x, y) for someone facing `dir`, in pixels of height. */
  coverFacing(x: number, y: number, dir: number) {
    const xi = Math.round(x);
    const yi = Math.round(y);
    let best = 0;
    for (let d = 1; d <= 4; d++) {
      for (let dy = -1; dy <= 0; dy++) {
        const cx = xi + dir * d;
        const cy = yi + dy;
        if (cx < 0 || cx >= W || cy < 0 || cy >= H) continue;
        best = Math.max(best, this.coverAt(cy * W + cx));
      }
    }
    return best;
  }

  /**
   * March a straight shot across the ground. `z` is height above the ground.
   * Cells within `skip` of the start are ignored (the shooter's own cover).
   * With `porous`, see-through objects stop the shot only by chance.
   */
  trace(ax: number, ay: number, az: number, bx: number, by: number, bz: number, skip: number, porous: boolean): Hit | null {
    const steps = Math.ceil(Math.max(Math.abs(bx - ax), Math.abs(by - ay)));
    for (let s = 1; s <= steps; s++) {
      const t = s / steps;
      const x = ax + (bx - ax) * t;
      const y = ay + (by - ay) * t;
      if (Math.hypot(x - ax, y - ay) < skip) continue;
      const xi = Math.round(x);
      const yi = Math.round(y);
      if (xi < 0 || xi >= W || yi < 0 || yi >= H) continue;
      const i = yi * W + xi;
      const k = this.owner[i];
      if (k < 0) continue;
      const z = az + (bz - az) * t;
      if (this.height[i] <= z) continue;
      const obj = this.objects[k];
      const stop = COVER[obj.kind];
      if (porous ? chance(stop) : stop >= 0.5) return { x: xi, y: yi, z, obj };
    }
    return null;
  }

  /**
   * Blast or chew pixels out of an object around a screen point.
   * Returns colours of removed pixels, for debris.
   */
  carve(o: MapObject, sx: number, sy: number, r: number, power = 1): number[] {
    const removed: number[] = [];
    const lx = sx - o.x;
    const ly = sy - o.y;
    const ri = Math.ceil(r * 1.3);
    for (let cy = Math.max(0, Math.floor(ly - ri)); cy < Math.min(o.h, ly + ri); cy++) {
      for (let cx = Math.max(0, Math.floor(lx - ri)); cx < Math.min(o.w, lx + ri); cx++) {
        const i = cy * o.w + cx;
        const c = o.px[i];
        if (!(c >>> 24)) continue;
        const d = Math.hypot(cx - lx, (cy - ly) * 0.9) / r;
        const n = Math.random() * 0.4;
        if (d + n < 0.9 * power) {
          removed.push(c);
          o.px[i] = 0;
        } else if (d < 1.25 && chance(0.6)) {
          o.px[i] = mix(c, SCORCH, 0.45);
        }
      }
    }
    if (removed.length) {
      o.recompute();
      this.dirty = true;
    }
    return removed;
  }

  /** Remove the top of a wrecked object so it slumps into a rubble stub. */
  collapse(o: MapObject): number[] {
    const removed: number[] = [];
    for (let cx = 0; cx < o.w; cx++) {
      const keep = Math.max(1, Math.round(o.colH[cx] * rnd(0.15, 0.4)));
      let seen = 0;
      for (let cy = o.h - 1; cy >= 0; cy--) {
        const i = cy * o.w + cx;
        if (!(o.px[i] >>> 24)) continue;
        if (++seen > keep) {
          removed.push(o.px[i]);
          o.px[i] = 0;
        }
      }
    }
    o.collapsed = true;
    o.recompute();
    this.dirty = true;
    return removed;
  }

  /**
   * Press an object flat under a tank: in columns [sx0, sx1], pixels standing on
   * ground rows [gy0, gy1] are removed, except the bottom row as a rubble stub.
   */
  flatten(o: MapObject, sx0: number, sx1: number, gy0: number, gy1: number): number[] {
    const removed: number[] = [];
    for (let cx = Math.max(0, sx0 - o.x); cx <= Math.min(o.w - 1, sx1 - o.x); cx++) {
      for (let cy = 0; cy < o.h; cy++) {
        const i = cy * o.w + cx;
        const d = o.depth[i];
        if (!(o.px[i] >>> 24) || d < gy0 || d > gy1 || d === o.y + cy) continue;
        removed.push(o.px[i]);
        o.px[i] = 0;
      }
    }
    if (removed.length) {
      o.recompute();
      this.dirty = true;
    }
    return removed;
  }

  /**
   * Lay out a sandbag wall standing on ground row y, running `len` pixels from
   * x in direction `dir`. It starts empty; placeBag adds it bag by bag.
   */
  startSandbags(x: number, y: number, dir: number, len: number, height: number): SandbagJob {
    const x0 = dir > 0 ? x : x - len + 1;
    const plan = new Uint32Array(len * height);
    const bags: number[][] = [];
    const bw = len >= 6 ? 3 : 2;
    for (let r = 0; r < height; r++) {
      const cy = height - 1 - r;
      const row: number[][] = [];
      for (let start = r % 2 ? -Math.floor(bw / 2) : 0; start < len; start += bw) {
        const bag: number[] = [];
        for (let i = Math.max(0, start); i < Math.min(len, start + bw); i++) {
          const k = cy * len + i;
          plan[k] = i === start + bw - 1 ? SANDBAG_SEAM : r === height - 1 ? SANDBAG_LIGHT : SANDBAG;
          bag.push(k);
        }
        if (bag.length) row.push(bag);
      }
      // Bags go down starting from the builder's end.
      bags.push(...(dir > 0 ? row : row.reverse()));
    }
    const obj = new MapObject("sandbags", x0, y - height + 1, len, height, new Uint32Array(len * height), y);
    this.objects.push(obj);
    this.dirty = true;
    return { obj, plan, bags, next: 0 };
  }

  /** Put down the next bag; returns true once the wall is finished. */
  placeBag(job: SandbagJob) {
    const bag = job.bags[job.next++];
    if (bag) {
      for (const k of bag) job.obj.px[k] = job.plan[k];
      job.obj.recompute();
      job.obj.mass0 = Math.max(job.obj.mass0, job.obj.mass);
      this.dirty = true;
    }
    return job.next >= job.bags.length;
  }

  /** Scorched hole in the ground, flattened by perspective. */
  stampCrater(x: number, y: number, r: number) {
    const rx = Math.max(1.5, r);
    const ry = Math.max(1, r * 0.38);
    for (let j = Math.floor(-ry * 1.8); j <= ry * 1.8; j++) {
      for (let i = Math.floor(-rx * 1.8); i <= rx * 1.8; i++) {
        const gx = Math.round(x + i);
        const gy = Math.round(y + j);
        if (gx < 0 || gx >= W || gy <= HORIZON || gy >= H) continue;
        const k = gy * W + gx;
        const d = Math.hypot(i / rx, j / ry);
        const c = this.ground[k];
        if (d < 0.65) {
          this.ground[k] = mix(c, SCORCH, clamp(0.85 - d * 0.4 + rnd(-0.1, 0.1), 0, 1));
          this.crater[k] = 1;
        } else if (d < 1) {
          this.ground[k] = mix(c, DIRT, rnd(0.4, 0.75));
          this.crater[k] = 1;
        } else if (d < 1.8 && chance(0.35 * (1.8 - d))) {
          this.ground[k] = mix(c, DIRT, rnd(0.3, 0.7));
        }
      }
    }
    this.dirty = true;
  }

  /** Leave a little mark on the ground (settled debris, blood, scorch). */
  speck(x: number, y: number, c: number, a = 1) {
    const gx = Math.round(x);
    const gy = Math.round(y);
    if (gx < 0 || gx >= W || gy <= HORIZON || gy >= H) return;
    const k = gy * W + gx;
    this.ground[k] = mix(this.ground[k], c, a);
  }

  groundColour(x: number, y: number) {
    const gx = clamp(Math.round(x), 0, W - 1);
    const gy = clamp(Math.round(y), 0, H - 1);
    return this.ground[gy * W + gx];
  }

  /** Can a soldier not step onto this cell? (Off the map sideways is fine.) */
  blocked(x: number, y: number) {
    const xi = Math.round(x);
    const yi = Math.round(y);
    if (yi < WALK_TOP || yi >= H) return true;
    if (xi < 0 || xi >= W) return false;
    return !this.walkable(yi * W + xi);
  }

  private prev = new Int32Array(W * H);
  private cost = new Float32Array(W * H);
  private closed = new Uint8Array(W * H);
  private heap = new Int32Array(W * H * 2);
  private heapF = new Float32Array(W * H * 2);

  private walkable(i: number) {
    const k = this.owner[i];
    if (k < 0 || !IMPASSABLE[this.objects[k].kind]) return true;
    const y = (i / W) | 0;
    return this.height[i] <= bodyH(y) * 0.8;
  }

  /**
   * A* route over walkable ground (octile costs), one waypoint per cell.
   * Ends off-map are clamped to the edge column, then the real end appended;
   * a target inside a building is swapped for the nearest walkable cell.
   */
  path(sx: number, sy: number, tx: number, ty: number): { x: number; y: number }[] | null {
    const cx = (x: number) => clamp(Math.round(x), 0, W - 1);
    const cy = (y: number) => clamp(Math.round(y), WALK_TOP, H - 1);
    const start = cy(sy) * W + cx(sx);
    const offMap = tx < 0 || tx >= W;
    if (offMap) {
      // Leave the map through the nearest open cell on the edge column.
      const ex = tx < 0 ? 0 : W - 1;
      for (let r = 0; r < H; r++) {
        const up = cy(ty) - r;
        const down = cy(ty) + r;
        if (up >= WALK_TOP && this.walkable(up * W + ex)) {
          ty = up;
          break;
        }
        if (down < H && this.walkable(down * W + ex)) {
          ty = down;
          break;
        }
      }
    }
    let goal = cy(ty) * W + cx(tx);
    if (!this.walkable(goal)) {
      // Nearest walkable cell to a target inside a building.
      let found = -1;
      for (let r = 1; r < 12 && found < 0; r++)
        for (let dy = -r; dy <= r && found < 0; dy++)
          for (let dx = -r; dx <= r; dx++) {
            const x = cx(tx) + dx;
            const y = cy(ty) + dy;
            if (x < 0 || x >= W || y < WALK_TOP || y >= H) continue;
            if (this.walkable(y * W + x)) {
              found = y * W + x;
              break;
            }
          }
      if (found < 0) return null;
      goal = found;
    }

    const gx = goal % W;
    const gy = (goal - gx) / W;
    const h = (i: number) => {
      const dx = Math.abs((i % W) - gx);
      const dy = Math.abs(((i / W) | 0) - gy);
      return Math.max(dx, dy) + 0.41 * Math.min(dx, dy);
    };
    const { prev, cost, closed, heap, heapF } = this;
    prev.fill(-1);
    cost.fill(Infinity);
    closed.fill(0);
    let n = 0;
    const push = (i: number, f: number) => {
      let k = n++;
      while (k > 0) {
        const p = (k - 1) >> 1;
        if (heapF[p] <= f) break;
        heap[k] = heap[p];
        heapF[k] = heapF[p];
        k = p;
      }
      heap[k] = i;
      heapF[k] = f;
    };
    const pop = () => {
      const top = heap[0];
      const li = heap[--n];
      const lf = heapF[n];
      let k = 0;
      for (;;) {
        let c = 2 * k + 1;
        if (c >= n) break;
        if (c + 1 < n && heapF[c + 1] < heapF[c]) c++;
        if (heapF[c] >= lf) break;
        heap[k] = heap[c];
        heapF[k] = heapF[c];
        k = c;
      }
      heap[k] = li;
      heapF[k] = lf;
      return top;
    };

    cost[start] = 0;
    prev[start] = start;
    push(start, h(start));
    while (n > 0 && n < heap.length - 8) {
      const i = pop();
      if (closed[i]) continue;
      closed[i] = 1;
      if (i === goal) break;
      const x = i % W;
      const y = (i - x) / W;
      for (let dy = -1; dy <= 1; dy++) {
        const ny = y + dy;
        if (ny < WALK_TOP || ny >= H) continue;
        for (let dx = -1; dx <= 1; dx++) {
          const nx = x + dx;
          if ((dx === 0 && dy === 0) || nx < 0 || nx >= W) continue;
          const j = ny * W + nx;
          if (closed[j] || !this.walkable(j)) continue;
          // No squeezing diagonally past a solid corner.
          if (dx && dy && (!this.walkable(y * W + nx) || !this.walkable(ny * W + x))) continue;
          // Climbing over a wall is slow and exposed: go around when it's not far.
          const c = cost[i] + (dx && dy ? 1.41 : 1) + (this.height[j] > 0.5 ? CLIMB_COST : 0);
          if (c >= cost[j]) continue;
          cost[j] = c;
          prev[j] = i;
          push(j, c + h(j));
        }
      }
    }
    if (prev[goal] < 0) return null;

    const cells: number[] = [];
    for (let i = goal; i !== start; i = prev[i]) cells.push(i);
    cells.reverse();
    const pts = cells.map((i) => ({ x: i % W, y: (i / W) | 0 }));
    // Finish on the exact target unless it sits inside something solid.
    if (offMap || goal === cy(ty) * W + cx(tx)) pts.push({ x: tx, y: ty });
    return pts;
  }

  heightAt(x: number, y: number) {
    const xi = Math.round(x);
    const yi = Math.round(y);
    if (xi < 0 || xi >= W || yi < 0 || yi >= H) return 0;
    return this.height[yi * W + xi];
  }

  kindAt(x: number, y: number): Kind | null {
    const xi = Math.round(x);
    const yi = Math.round(y);
    if (xi < 0 || xi >= W || yi < 0 || yi >= H) return null;
    const k = this.owner[yi * W + xi];
    return k < 0 ? null : this.objects[k].kind;
  }

  objectAt(x: number, y: number): MapObject | null {
    const xi = Math.round(x);
    const yi = Math.round(y);
    if (xi < 0 || xi >= W || yi < 0 || yi >= H) return null;
    const k = this.owner[yi * W + xi];
    return k < 0 ? null : this.objects[k];
  }
}

