import type { Kind } from "./terrain";
import type { MapData } from "./world";

interface Manifest {
  objects: { id: string; kind: Kind; x: number; y: number; w: number; h: number; ax: number; ay: number }[];
}

async function pixels(url: string): Promise<{ px: Uint32Array; w: number; h: number }> {
  const img = await createImageBitmap(await (await fetch(url)).blob());
  const c = new OffscreenCanvas(img.width, img.height);
  const g = c.getContext("2d")!;
  g.drawImage(img, 0, 0);
  const data = g.getImageData(0, 0, img.width, img.height).data;
  return { px: new Uint32Array(data.buffer.slice(0)), w: img.width, h: img.height };
}

/** Load a baked map (see tools/bake_map.py) from public/maps/<name>. */
export async function loadMap(name: string): Promise<MapData> {
  const root = `${import.meta.env.BASE_URL}maps/${name}/`;
  const [manifest, ground, atlas] = await Promise.all([
    fetch(root + "map.json").then((r) => r.json() as Promise<Manifest>),
    pixels(root + "ground.png"),
    pixels(root + "atlas.png"),
  ]);
  const objects = manifest.objects.map((o) => {
    const px = new Uint32Array(o.w * o.h);
    for (let y = 0; y < o.h; y++) for (let x = 0; x < o.w; x++) px[y * o.w + x] = atlas.px[(o.ay + y) * atlas.w + o.ax + x];
    return { kind: o.kind, x: o.x, y: o.y, w: o.w, h: o.h, px };
  });
  return { ground: ground.px, objects };
}
