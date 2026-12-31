#!/usr/bin/env python3
"""Contrôles géométriques déterministes des sondes et des plans PSSM."""
import argparse
import json
import math
import random
from pathlib import Path

SEED = 20261231
SAMPLES = 2000
EXTENTS = (5.0, 3.0, 7.0)
PROBE = (0.0, 0.0, 0.0)
SLOPE = (1.0, 0.0, 0.35)
OUTPUT = Path(__file__).with_name("ogre-study-results.json")


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def unit(a):
    length = math.sqrt(dot(a, a))
    return tuple(x / length for x in a)


def angle(a, b):
    # La forme atan2 reste précise pour des directions presque identiques.
    cross = (a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2],
             a[0]*b[1] - a[1]*b[0])
    return math.degrees(math.atan2(math.sqrt(dot(cross, cross)), dot(a, b)))


def box_hit(p, direction):
    distances = []
    for pos, d, extent in zip(p, direction, EXTENTS):
        if abs(d) > 1e-12:
            distances.append(((extent if d > 0 else -extent) - pos) / d)
    return min(t for t in distances if t >= 0)


def hit_point(p, d, distance):
    return tuple(x + distance * v for x, v in zip(p, d))


def summarize(values):
    ordered = sorted(values)
    return {"mean_degrees": round(sum(values) / len(values), 6),
            "p95_degrees": round(ordered[math.ceil(.95 * len(values)) - 1], 6),
            "max_degrees": round(ordered[-1], 6)}


def probe_test(sloped):
    rng = random.Random(SEED)
    uncorrected, corrected = [], []
    while len(corrected) < SAMPLES:
        p = tuple(rng.uniform(-e, e) for e in EXTENTS)
        if sloped and dot(SLOPE, p) > EXTENTS[0]:
            continue
        z, phi = rng.uniform(-1, 1), rng.uniform(0, 2 * math.pi)
        radius = math.sqrt(1 - z*z)
        direction = (radius * math.cos(phi), radius * math.sin(phi), z)
        distance = box_hit(p, direction)
        box_surface = hit_point(p, direction, distance)
        if sloped and dot(SLOPE, direction) > 1e-12:
            slope_distance = (EXTENTS[0] - dot(SLOPE, p)) / dot(SLOPE, direction)
            distance = min(distance, slope_distance)
        actual = unit(sub(hit_point(p, direction, distance), PROBE))
        projected = unit(sub(box_surface, PROBE))
        uncorrected.append(angle(direction, actual))
        corrected.append(angle(projected, actual))
    if not sloped:
        assert max(corrected) < 1e-8
    return {"uncorrected": summarize(uncorrected), "box_projection": summarize(corrected)}


def planar_test():
    rng = random.Random(SEED)
    maximum = 0.0
    for _ in range(SAMPLES):
        eye = (rng.uniform(-5, 5), rng.uniform(.1, 5), rng.uniform(-5, 5))
        surface = (rng.uniform(-5, 5), 0.0, rng.uniform(-5, 5))
        incident = unit(sub(surface, eye))
        reflected = (incident[0], -incident[1], incident[2])
        virtual_eye = (eye[0], -eye[1], eye[2])
        maximum = max(maximum, angle(reflected, unit(sub(surface, virtual_eye))))
    assert maximum < 1e-8
    return {"max_degrees": round(maximum, 10)}


def split_planes(blend):
    near, far, count = .5, 200., 3
    splits = []
    for i in range(count + 1):
        fraction = i / count
        logarithmic = near * (far / near) ** fraction
        linear = near + fraction * (far - near)
        splits.append(blend * logarithmic + (1 - blend) * linear)
    assert abs(splits[0] - near) < 1e-9 and abs(splits[-1] - far) < 1e-9
    assert all(a < b for a, b in zip(splits, splits[1:]))
    return {"planes_m": [round(x, 6) for x in splits],
            "depth_spans_m": [round(b-a, 6) for a, b in zip(splits, splits[1:])]}


def study():
    return {"seed": SEED, "samples_per_test": SAMPLES,
            "box_half_extents_m": EXTENTS, "probe_m": PROBE,
            "sloped_wall_equation": "x + 0.35*z = 5",
            "probe_box": probe_test(False), "probe_sloped_wall": probe_test(True),
            "planar_reflection_law": planar_test(),
            "pssm_three_cascades": {str(b): split_planes(b) for b in (0., .5, 1.)},
            "limits": "Géométrie statique sans occultation interne, filtrage ni mesure GPU."}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Comparer au résultat enregistré")
    parser.add_argument("--output", type=Path, default=OUTPUT)
    args = parser.parse_args()
    result = json.dumps(study(), indent=2, ensure_ascii=False) + "\n"
    if args.check:
        if not args.output.exists() or args.output.read_text(encoding="utf-8") != result:
            raise SystemExit("Résultats absents ou différents.")
    else:
        args.output.write_text(result, encoding="utf-8")
    print("Contrôles géométriques réussis.")


if __name__ == "__main__":
    main()
