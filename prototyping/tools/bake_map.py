"""Shrink a sliced map to panel resolution (512x64) for the battle engine.

Reads <root>/layers/ground.webp, <root>/objects.json and <root>/objects/*.png
(made by slice_map.py) and writes into public/maps/<name>/:

- ground.png: the empty field at 512x64
- atlas.png:  every object at panel scale, shelf-packed
- map.json:   per object its kind, panel position and atlas rectangle

Objects are box-filtered on the full canvas's 11x11 grid, so they land on the
same panel pixels as the ground, and their alpha is made binary (LED pixels are
either lit or not).

Usage: python3 tools/bake_map.py art/snow
"""

import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

PANEL_W, PANEL_H = 512, 64

# The image model's layer names map to what an object does in battle.
KIND_BY_LAYER = {
    "buildings": "building",
    "walls-fences": "wall",
    "sandbags-wire": "sandbags",
    "craters-rubble": "rubble",
    "trees-debris": "debris",
}


def box_down(rgba: np.ndarray, f: int) -> np.ndarray:
    """Premultiplied box filter by an integer factor; returns RGBA uint8 with binary alpha."""
    h, w, _ = rgba.shape
    a = rgba[..., 3:4].astype(float) / 255
    pre = rgba[..., :3].astype(float) * a
    pre = pre.reshape(h // f, f, w // f, f, 3).mean((1, 3))
    a = a.reshape(h // f, f, w // f, f, 1).mean((1, 3))

    rgb = np.where(a > 0, pre / np.maximum(a, 1e-6), 0)
    out = np.zeros((h // f, w // f, 4), np.uint8)
    out[..., :3] = np.clip(rgb, 0, 255)
    out[..., 3] = np.where(a[..., 0] >= 0.42, 255, 0)
    return out


def classify(o: dict, small: np.ndarray, full: np.ndarray) -> str:
    kind = KIND_BY_LAYER[o["layer"]]
    on = full[..., 3] > 127
    rgb = full[..., :3][on].astype(int)
    warm = np.mean(rgb[:, 0] - rgb[:, 2] > 18) if len(rgb) else 0
    wood = np.mean((rgb[:, 0] - rgb[:, 2] > 8) & (rgb.sum(1) < 260)) if len(rgb) else 0

    if kind == "rubble":
        # Craters are cool grey snow rings; rubble mounds are brown brick.
        return "rubble" if warm > 0.12 else "crater"
    if kind == "debris":
        tall = small.shape[0] >= 6 and small.shape[0] > 1.6 * small.shape[1]
        return "tree" if tall else "debris"
    if kind == "wall":
        return "fence" if wood > 0.35 else "wall"
    if kind == "sandbags":
        grey = np.mean(np.abs(rgb[:, 0] - rgb[:, 2]) < 14) if len(rgb) else 0
        return "wire" if grey > 0.5 or on.mean() < 0.25 else "sandbags"
    return kind


def main(root: Path) -> None:
    f = 11
    ground = Image.open(root / "layers" / "ground.webp").convert("RGB")
    assert ground.size == (PANEL_W * f, PANEL_H * f), ground.size
    out = Path("public/maps") / root.name
    out.mkdir(parents=True, exist_ok=True)

    g = np.array(ground).astype(float).reshape(PANEL_H, f, PANEL_W, f, 3).mean((1, 3))
    Image.fromarray(g.astype(np.uint8)).save(out / "ground.png")

    kinds_file = root / "kinds.json"
    kinds = json.loads(kinds_file.read_text()) if kinds_file.exists() else {}

    objects = []
    for o in json.loads((root / "objects.json").read_text()):
        img = np.array(Image.open(root / "objects" / f"{o['id']}.png").convert("RGBA"))
        x0, y0 = (o["x"] // f) * f, (o["y"] // f) * f
        x1 = -(-(o["x"] + o["w"]) // f) * f
        y1 = -(-(o["y"] + o["h"]) // f) * f
        canvas = np.zeros((y1 - y0, x1 - x0, 4), np.uint8)
        canvas[o["y"] - y0 : o["y"] - y0 + o["h"], o["x"] - x0 : o["x"] - x0 + o["w"]] = img
        small = box_down(canvas, f)

        ys, xs = np.nonzero(small[..., 3])
        if len(ys) < 2:
            continue
        small = small[ys.min() : ys.max() + 1, xs.min() : xs.max() + 1]
        objects.append(
            dict(
                id=o["id"],
                kind=kinds.get(o["id"]) or classify(o, small, img),
                x=x0 // f + int(xs.min()),
                y=y0 // f + int(ys.min()),
                img=small,
            )
        )

    # Shelf-pack into a 256-wide atlas.
    objects.sort(key=lambda o: -o["img"].shape[0])
    aw, cx, cy, shelf = 256, 0, 0, 0
    for o in objects:
        h, w, _ = o["img"].shape
        if cx + w > aw:
            cx, cy, shelf = 0, cy + shelf + 1, 0
        o["ax"], o["ay"] = cx, cy
        cx += w + 1
        shelf = max(shelf, h)
    atlas = np.zeros((cy + shelf, aw, 4), np.uint8)
    for o in objects:
        h, w, _ = o["img"].shape
        atlas[o["ay"] : o["ay"] + h, o["ax"] : o["ax"] + w] = o["img"]
    Image.fromarray(atlas).save(out / "atlas.png")

    objects.sort(key=lambda o: o["id"])
    manifest = [
        dict(id=o["id"], kind=o["kind"], x=o["x"], y=o["y"], w=o["img"].shape[1], h=o["img"].shape[0], ax=o["ax"], ay=o["ay"])
        for o in objects
    ]
    (out / "map.json").write_text(json.dumps(dict(width=PANEL_W, height=PANEL_H, objects=manifest), indent=1))

    counts: dict[str, int] = {}
    for m in manifest:
        counts[m["kind"]] = counts.get(m["kind"], 0) + 1
    print(len(manifest), "objects", counts)


if __name__ == "__main__":
    main(Path(sys.argv[1]))
