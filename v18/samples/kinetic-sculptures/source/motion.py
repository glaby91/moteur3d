"""Analytic, bounded motor trajectories shared by the exporter and QA."""
import math


def tier_angle(spec, tier, time):
    return math.radians(spec["tierAmplitudeDegrees"][tier]) * math.sin(
        math.tau * time / spec["tierPeriods"][tier])


def leaf_angle(spec, index, time):
    tier = index // 4
    phase = math.tau * index / 16
    period = (spec["leafPeriodBase"] + (index % 5) * spec["leafPeriodStep"]
              + tier * spec["leafPeriodTierStep"])
    initial = math.sin(phase)
    return math.radians(spec["leafAmplitudeDegrees"]) * (
        math.sin(math.tau * time / period + phase) - initial) / (1.0 + abs(initial))


def quaternion_multiply(a, b):
    # xyzw, matching WARP's scene JSON.
    x, y, z, w = a
    X, Y, Z, W = b
    return [w*X+x*W+y*Z-z*Y, w*Y-x*Z+y*W+z*X,
            w*Z+x*Y-y*X+z*W, w*W-x*X-y*Y-z*Z]


def tier_transform(spec, tier, time):
    a = math.radians(spec["tierRestDegrees"][tier]) + tier_angle(spec, tier, time)
    return {"translation": [0.0, spec["rootHeights"][tier], 0.0],
            "rotation": [0.0, math.sin(a/2), 0.0, math.cos(a/2)],
            "scale": [1.0, 1.0, 1.0]}


def leaf_transform(spec, index, time, pivot_radius):
    a = math.tau * (index % 4) / 4
    h = leaf_angle(spec, index, time)
    # Blender Rz(azimuth) Ry(hinge) becomes WARP Ry(azimuth) Rz(-hinge).
    q = quaternion_multiply([0.0, math.sin(a/2), 0.0, math.cos(a/2)],
                            [0.0, 0.0, -math.sin(h/2), math.cos(h/2)])
    return {"translation": [pivot_radius*math.cos(a), 0.0, -pivot_radius*math.sin(a)],
            "rotation": q, "scale": [1.0, 1.0, 1.0]}
