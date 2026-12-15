"""Analyse the 320x180 ZE2 temporal diagnostic. Requires numpy and Pillow.

Only consider pixels inside the same projected mirror triangle in both frames.
Other scene geometry can occlude a mirror, so this is not a full visibility pass.
"""
import argparse
import csv
import json
from pathlib import Path
import sys

import numpy as np
from PIL import Image


def panels(scene):
    def read(section):
        path = scene / section / "v17_650-z-orb.json"
        return json.loads(path.read_text(encoding="utf-8-sig"))

    meshes = {m["id"]: m for m in read("geometry")["meshes"]}
    for index, obj in enumerate(read("instances")["instances"]):
        if obj["material"] != "v650_zorb_mirror":
            continue
        assert obj["rotationY"] == 0 and obj["size"] == [1, 1, 1]
        mesh = meshes[obj["geometry"]]
        for face in mesh["faces"]:
            yield index, np.asarray(mesh["vertices"])[face] + obj["position"]


def unit(v):
    return v / np.linalg.norm(v)


def ownership(triangles, route, dx):
    h, w = 180, 320
    eyes = [[44, 1.855, 62], [32.356, 1.855, 41.826], [53.927, 1.855, 33.541]]
    eye = np.asarray(eyes[route]) + [dx, 0, 0]
    forward = unit(np.array([44, 4.9555, 26]) - eye)
    right = unit(np.cross(forward, [0, 1, 0]))
    up = np.cross(right, forward)
    tan_half = np.tan(np.deg2rad(61 / 2))
    y, x = np.mgrid[:h, :w]
    rays = forward + tan_half * (((2*x + 1 - w)/w)[..., None] * right
                                 + ((h - 2*y - 1)/w)[..., None] * up)
    depth = np.full((h, w), np.inf)
    owner = np.full((h, w), -1)
    for index, points in triangles:
        rel = points - eye
        z = rel @ forward
        if z.min() < .08:
            continue
        xx = w/2 + w/2 * (rel @ right) / z / tan_half
        yy = h/2 - w/2 * (rel @ up) / z / tan_half
        if xx.min() > w or xx.max() < 0 or yy.min() > h or yy.max() < 0:
            continue
        crop = np.s_[max(0, int(yy.min())-1):min(h, int(yy.max())+2),
                     max(0, int(xx.min())-1):min(w, int(xx.max())+2)]
        a, b, c = points
        edge, side = b - a, c - a
        p = np.cross(rays[crop], side)
        det = p @ edge
        inv = np.divide(1., det, out=np.zeros_like(det), where=np.abs(det) > 1e-12)
        q = np.cross(eye - a, edge)
        u = (p @ (eye - a)) * inv
        v = (rays[crop] @ q) * inv
        d = (side @ q) * inv
        hit = (u >= 0) & (v >= 0) & (u+v <= 1) & (d > 0) & (d < depth[crop])
        interior = hit & (u > .10) & (v > .10) & (u+v < .90)
        depth[crop][hit] = d[hit]
        owner[crop][hit] = -1
        owner[crop][interior] = index
    return owner


def compare(folder, triangles, route, writer):
    masks = {}
    paths = {}
    for variant in ("0", "1"):
        root = folder / variant
        rows = [r for line in (root / "frames.jsonl").read_text().splitlines()
                if (r := json.loads(line)).get("route") == route and r["type"] == "motion"]
        assert [r["step"] for r in rows] == list(range(25))
        dx = [round(r["dx"], 5) for r in rows]
        paths[variant] = dx
        if variant == "1":
            assert paths["0"] == dx
        for offset in set(dx) - masks.keys():
            masks[offset] = ownership(triangles, route, offset)
        images = []
        for i in range(len(rows)):
            with Image.open(root / f"route{route}-{i}.png") as shot:
                assert shot.size == (320, 180)
                images.append(np.asarray(shot.convert("RGB"), dtype=float))
        phases = {
            "micro": [(i-1, i) for i in range(1, 9)],
            "pan": [(i-1, i) for i in range(9, 25)],
            "return": [(i, j) for j in range(len(dx)) for i in range(j) if dx[i] == dx[j]],
        }
        for phase, pairs in phases.items():
            errors = []
            for i, j in pairs:
                left, right = masks[dx[i]], masks[dx[j]]
                good = (left >= 0) & (left == right)
                errors.append(np.abs(images[i] - images[j]).mean(axis=2)[good])
            err = np.concatenate(errors)
            writer.writerow([route, variant, phase, len(pairs), len(err),
                             round(err.mean(), 5), int((err > 20).sum()), int((err > 50).sum())])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scene", type=Path)
    parser.add_argument("motion", type=Path)
    args = parser.parse_args()
    geometry = list(panels(args.scene))
    assert geometry
    output = csv.writer(sys.stdout, lineterminator="\n")
    output.writerow(["route", "temporal", "phase", "pairs", "samples", "mae_rgb", "over20", "over50"])
    for camera in range(3):
        compare(args.motion, geometry, camera, output)
