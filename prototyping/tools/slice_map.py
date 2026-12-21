"""Cut a map's painted layers into individual objects.

The layers come from an image model, which often paints the same object into
more than one layer and sprinkles loose splinters around objects. This script:

1. Drops copies: a component in a lower-priority layer that mostly sits on
   pixels an earlier layer already owns is a copy, so its overlapping pixels go.
   Elsewhere, pixels matching the owner's colour are dropped as copies too.
2. Groups the remaining pixels into objects.
3. Folds small loose fragments into the nearest real object, so a house keeps
   the debris lying around its base.
4. Writes one transparent PNG per object plus objects.json.

Usage: python3 tools/slice_map.py art/snow
"""

import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as ndi

# Earlier layers own an object when it is painted into several.
PRIORITY = ["buildings", "walls-fences", "sandbags-wire", "craters-rubble", "trees-debris"]
ALPHA_ON = 128
SAME_COLOUR = 40  # max per-channel difference for "same pixel"
COPY_FRACTION = 0.5  # component this much on owned pixels is a copy
GROUP_RADIUS = 5  # fragments this close become one object
MIN_AREA = 121  # one panel pixel at 11x; smaller blobs are specks
FRAGMENT_AREA = 1500  # objects smaller than this may be folded into a neighbour...
FRAGMENT_HEIGHT = 45  # ...unless taller than this (thin trees stay themselves)
FRAGMENT_REACH = 14  # ...and only when this close to it

COLOURS = {
    "buildings": (220, 40, 40),
    "walls-fences": (40, 80, 220),
    "sandbags-wire": (200, 140, 0),
    "craters-rubble": (30, 150, 30),
    "trees-debris": (160, 0, 160),
}


def load(path: Path) -> np.ndarray:
    return np.array(Image.open(path).convert("RGBA"))


def dedupe(layers: dict[str, np.ndarray]) -> dict[str, np.ndarray]:
    """Return each layer with pixels already owned by an earlier layer cleared."""
    h, w, _ = next(iter(layers.values())).shape
    owner_rgb = np.zeros((h, w, 3), int)
    owned = np.zeros((h, w), bool)
    out = {}

    for name in PRIORITY:
        img = layers[name].copy()
        on = img[..., 3] >= ALPHA_ON

        # Whole-component copies: the model redraws them with drifting colours.
        lab, n = ndi.label(ndi.binary_dilation(on, iterations=GROUP_RADIUS))
        lab = lab * on
        copy = np.zeros(n + 1, bool)
        if n:
            area = ndi.sum(on, lab, range(1, n + 1))
            on_owned = ndi.sum(on & owned, lab, range(1, n + 1))
            copy[1:] = on_owned > COPY_FRACTION * area
        drop = on & owned & copy[lab]

        # Elsewhere, only pixels matching the owner's colour are copies.
        same = np.abs(img[..., :3].astype(int) - owner_rgb).max(-1) <= SAME_COLOUR
        drop |= on & owned & same
        keep = on & ~drop

        # Copies wobble at the edges; small slivers hugging a dropped copy go too.
        near_drop = ndi.binary_dilation(drop, iterations=4)
        lab, n = ndi.label(keep)
        if n:
            area = ndi.sum(keep, lab, range(1, n + 1))
            touches = ndi.maximum(near_drop, lab, range(1, n + 1)).astype(bool)
            sliver = np.zeros(n + 1, bool)
            sliver[1:] = touches & (area < 400)
            keep &= ~sliver[lab]

        img[..., 3] = np.where(keep, img[..., 3], 0)
        out[name] = img
        owner_rgb = np.where(keep[..., None], img[..., :3].astype(int), owner_rgb)
        owned |= keep

    return out


def group(layers: dict[str, np.ndarray], cuts: list[dict]) -> list[dict]:
    """Connected groups of pixels per layer, as full-canvas masks.

    A cut is a rectangle whose pixels are grouped apart from the rest of their
    layer, for objects the model painted touching each other.
    """
    found = []
    for name in PRIORITY:
        on = layers[name][..., 3] >= ALPHA_ON
        regions = []
        rest = on.copy()
        for cut in cuts:
            if cut["layer"] != name:
                continue
            x0, y0, x1, y1 = cut["rect"]
            region = np.zeros_like(on)
            region[y0:y1, x0:x1] = True
            regions.append(rest & region)
            rest &= ~region
        regions.append(rest)

        for region in regions:
            lab, _ = ndi.label(ndi.binary_dilation(region, iterations=GROUP_RADIUS))
            lab = lab * region
            for i, sl in enumerate(ndi.find_objects(lab), 1):
                if sl is None:
                    continue
                mask = lab[sl] == i
                area = int(mask.sum())
                if area < MIN_AREA:
                    continue
                found.append(dict(layer=name, sl=sl, mask=mask, area=area))
    return found


def fold_fragments(objs: list[dict], shape: tuple[int, int]) -> list[dict]:
    """Merge small loose fragments into the nearest larger object."""
    big = [o for o in objs if not is_fragment(o)]
    owner = np.full(shape, -1, int)
    for k, o in enumerate(big):
        owner[o["sl"]][o["mask"]] = k

    # Distance from every pixel to the nearest big-object pixel, and which one it is.
    dist, (iy, ix) = ndi.distance_transform_edt(owner < 0, return_indices=True)
    nearest = owner[iy, ix]

    pieces: list[list[dict]] = [[o] for o in big]
    loose = []
    for o in objs:
        if not is_fragment(o):
            continue
        d = np.where(o["mask"], dist[o["sl"]], np.inf)
        y, x = np.unravel_index(np.argmin(d), d.shape)
        if d[y, x] <= FRAGMENT_REACH:
            pieces[nearest[o["sl"]][y, x]].append(o)
        else:
            loose.append([o])

    return [merge(p, shape) for p in pieces + loose]


def is_fragment(o: dict) -> bool:
    height = o["sl"][0].stop - o["sl"][0].start
    return o["area"] < FRAGMENT_AREA and height <= FRAGMENT_HEIGHT


def merge(parts: list[dict], shape: tuple[int, int]) -> dict:
    full = np.zeros(shape, np.uint8)
    for p in parts:
        full[p["sl"]][p["mask"]] = PRIORITY.index(p["layer"]) + 1
    sl = ndi.find_objects((full > 0).astype(np.uint8))[0]
    return dict(layer=parts[0]["layer"], sl=sl, layers_of=full[sl])


def export(layers: dict[str, np.ndarray], objs: list[dict], out: Path) -> list[dict]:
    """Write one PNG per object and return manifest entries."""
    out.mkdir(parents=True, exist_ok=True)
    for f in out.glob("*.png"):
        f.unlink()

    objs.sort(key=lambda o: (o["sl"][1].start, o["sl"][0].start))
    manifest = []
    for n, o in enumerate(objs):
        sl, lo = o["sl"], o["layers_of"]
        rgba = np.zeros((*lo.shape, 4), np.uint8)
        for k, name in enumerate(PRIORITY, 1):
            m = lo == k
            rgba[m] = layers[name][sl][m]

        oid = f"{n:03d}-{o['layer']}"
        Image.fromarray(rgba).save(out / f"{oid}.png")
        manifest.append(
            dict(
                id=oid,
                layer=o["layer"],
                x=sl[1].start,
                y=sl[0].start,
                w=sl[1].stop - sl[1].start,
                h=sl[0].stop - sl[0].start,
            )
        )
    return manifest


def debug_sheet(ground: np.ndarray, out: Path, manifest: list[dict], path: Path) -> None:
    sheet = Image.fromarray(ground).convert("RGBA")
    for m in manifest:
        sheet.alpha_composite(Image.open(out / f"{m['id']}.png"), (m["x"], m["y"]))

    d = ImageDraw.Draw(sheet)
    for m in manifest:
        c = COLOURS[m["layer"]]
        d.rectangle([m["x"], m["y"], m["x"] + m["w"], m["y"] + m["h"]], outline=c, width=3)
        label = m["id"][:3]
        d.text((m["x"] + 3, m["y"] + 2), label, fill=c, font_size=22, stroke_width=2, stroke_fill="white")
    sheet.convert("RGB").save(path)


def main(root: Path) -> None:
    src = root / "layers"
    ground = load(src / "ground.webp")
    layers = dedupe({name: load(src / f"{name}.webp") for name in PRIORITY})

    cuts_file = root / "cuts.json"
    cuts = json.loads(cuts_file.read_text()) if cuts_file.exists() else []
    objs = fold_fragments(group(layers, cuts), ground.shape[:2])
    out = root / "objects"
    manifest = export(layers, objs, out)
    (root / "objects.json").write_text(json.dumps(manifest, indent=1))

    debug_sheet(ground, out, manifest, Path("/tmp") / f"{root.name}-objects.png")
    print(f"{len(manifest)} objects")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
