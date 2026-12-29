#!/usr/bin/env python3
"""Reproduce the V18.036 update models. No WARP or GPU timings are measured."""
import argparse
import json
import math
import random
from pathlib import Path


def rectangles(boxes, width, height):
    result = []
    for x0, y0, x1, y1 in boxes:
        if x1+1.5 < 0 or y1+1.5 < 0 or x0-2.5 >= width or y0-2.5 >= height:
            continue
        a = max(0, math.floor(x0 - 2.5))
        b = max(0, math.floor(y0 - 2.5))
        c = min(width - 1, math.ceil(x1 + 1.5))
        d = min(height - 1, math.ceil(y1 + 1.5))
        if a <= c and b <= d:
            result.append((a, b, c, d))
    return result


def row_spans(rects):
    rows = {}
    for x0, y0, x1, y1 in rects:
        for y in range(y0, y1 + 1):
            rows.setdefault(y, []).append((x0, x1))
    merged = {}
    for y, intervals in rows.items():
        spans = []
        for start, end in sorted(intervals):
            if spans and start <= spans[-1][1] + 1:
                spans[-1] = (spans[-1][0], max(end, spans[-1][1]))
            else:
                spans.append((start, end))
        merged[y] = spans
    return merged


def span_pixels(rows):
    return {(x, y) for y, spans in rows.items()
            for a, b in spans for x in range(a, b + 1)}


def tile_pixels(rects, width, height, tile=16):
    tiles = {(x, y) for x0, y0, x1, y1 in rects
             for y in range(y0 // tile, y1 // tile + 1)
             for x in range(x0 // tile, x1 // tile + 1)}
    return sum(min(tile, width - x * tile) * min(tile, height - y * tile)
               for x, y in tiles)


def shadow_depth(boxes, width, height):
    return [min((z for x0, y0, x1, y1, z in boxes
                 if x0 <= x + .5 <= x1 and y0 <= y + .5 <= y1),
                default=math.inf)
            for y in range(height) for x in range(width)]


def test_shadow(rng):
    for _ in range(120):
        w, h = 47, 39
        boxes = []
        for i in range(8):
            x, y = rng.uniform(-5, w), rng.uniform(-5, h)
            boxes.append((x, y, x + rng.uniform(.2, 13),
                          y + rng.uniform(.2, 9), rng.uniform(1, 50)))
        old = shadow_depth(boxes, w, h)
        index = rng.randrange(len(boxes))
        before = boxes[index]
        dx, dy = rng.uniform(-8, 8), rng.uniform(-8, 8)
        after = (before[0]+dx, before[1]+dy, before[2]+dx,
                 before[3]+dy, before[4]+rng.uniform(-1, 1))
        boxes[index] = after
        rects = rectangles([before[:4], after[:4]], w, h)
        pixels = span_pixels(row_spans(rects))
        assert len(pixels) <= tile_pixels(rects, w, h)
        updated = old[:]
        for x, y in pixels:
            updated[y*w+x] = min((z for x0, y0, x1, y1, z in boxes
                if x0 <= x+.5 <= x1 and y0 <= y+.5 <= y1), default=math.inf)
        assert updated == shadow_depth(boxes, w, h)


def upload_ranges(revisions, changed, uploaded, current, max_ranges=64):
    if not uploaded or current <= uploaded or not changed:
        return None
    dirty = []
    for index in changed:
        if not 0 <= index < len(revisions) or not 0 < revisions[index] <= current:
            return None
        if revisions[index] > uploaded:
            dirty.append(index)
            if len(dirty) > len(revisions) // 4:
                return None
    if not dirty:
        return None
    ranges = []
    uploaded_nodes = 0
    for index in sorted(set(dirty)):
        if ranges and 0 <= index-sum(ranges[-1]) <= 8:
            start, count = ranges[-1]
            extra = index-(start+count)+1
            ranges[-1] = (start, count + extra)
            uploaded_nodes += extra
        else:
            if len(ranges) >= max_ranges:
                return None
            ranges.append((index, 1))
            uploaded_nodes += 1
        if uploaded_nodes > len(revisions)//4:
            return None
    return ranges


def test_bvh(rng):
    n = 8191
    revisions = [0] * n
    changed = set()
    gpu = [0] * n
    cpu = [0] * n
    uploaded = 1
    sparse = full = transferred = calls = 0
    for revision in range(2, 42):
        leaves = 4096 if revision == 18 else rng.randint(1, 4)
        for leaf in rng.sample(range(4095, n), leaves):
            index = leaf
            while True:
                revisions[index] = revision
                cpu[index] = revision
                changed.add(index)
                if not index:
                    break
                index = (index-1)//2
        if revision % 4 and revision != 41:
            continue
        ranges = upload_ranges(revisions, changed, uploaded, revision)
        if ranges is None:
            gpu = cpu[:]
            full += 1
            transferred += n
            calls += 1
        else:
            sparse += 1
            transferred += sum(count for _, count in ranges)
            calls += len(ranges)
            for start, count in ranges:
                gpu[start:start+count] = cpu[start:start+count]
        assert gpu == cpu
        uploaded = revision
    assert sparse and full
    return sparse, full, transferred/(n*(sparse+full)), calls/(sparse+full)


def chart_can_retain(mapping, objects, since):
    if not since:
        return False
    found = False
    for first, count, revision in objects:
        if revision <= since:
            continue
        found = True
        if first < 0 or first + count > len(mapping):
            return False
        if any(slot is not None and slot != 0 for slot in mapping[first:first+count]):
            return False
    return found


def test_charts():
    mapping = [1, 1, 0, 0, None, 2]
    assert chart_can_retain(mapping, [(2, 3, 5)], 4)
    assert not chart_can_retain(mapping, [(0, 2, 5)], 4)
    assert not chart_can_retain(mapping, [(2, 3, 4)], 4)
    assert not chart_can_retain(mapping, [(5, 2, 5)], 4)


def thin_ranks(samples, depths, w, h):
    ranks = set()
    for x, y, z in samples:
        far = max([0.] + [depths[yy*w+xx]
            for yy in range(max(0, y-1), min(h, y+2))
            for xx in range(max(0, x-1), min(w, x+2))])
        if z <= far + .25:
            ranks.update((xx, yy) for yy in range(max(0, y-1), min(h, y+2))
                         for xx in range(max(0, x-1), min(w, x+2)))
    return ranks


def project_samples(boxes, angle, w, h):
    ca, sa = math.cos(angle), math.sin(angle)
    samples = []
    for lo, hi in boxes:
        points = []
        for i in range(8):
            x, y, z = (hi[k] if i & (1 << k) else lo[k] for k in range(3))
            points.append((ca*x-sa*z+w*.5-.5, y+h*.5-.5, sa*x+ca*z))
        for i in range(8):
            for bit in (1, 2, 4):
                j = i ^ bit
                if j <= i:
                    continue
                a, b = points[i], points[j]
                d = tuple(b[k]-a[k] for k in range(3))
                low, high = 0., 1.
                for axis, limit in ((0, w-.5), (1, h-.5)):
                    if abs(d[axis]) < 1e-10:
                        if not -.5 <= a[axis] <= limit:
                            high = -1
                            break
                    else:
                        t0, t1 = (-.5-a[axis])/d[axis], (limit-a[axis])/d[axis]
                        low, high = max(low, min(t0, t1)), min(high, max(t0, t1))
                if low > high:
                    continue
                extent = max(abs(d[0]), abs(d[1]))*(high-low)*2
                steps = max(1, math.ceil(min(2*max(w, h)+2, extent)))
                for t in range(steps+1):
                    u = low+(high-low)*t/steps
                    x, y, z = (a[k]+d[k]*u for k in range(3))
                    if -.5 <= x < w-.5 and -.5 <= y < h-.5:
                        samples.append((math.floor(x+.5), math.floor(y+.5), z))
    return samples


def test_thin_cache(rng):
    w, h = 32, 24
    boxes = [((rng.uniform(-12, 8), rng.uniform(-8, 8), rng.uniform(1, 4)),
              (12., 10., 4.1)) for _ in range(6)]
    key, samples, hits, misses = None, [], 0, 0
    angle = 0.
    for frame in range(30):
        if frame == 10:
            boxes[0] = ((-10., -4., 1.), (10., 5., 1.1))
        if frame == 20:
            angle = .4
        current = (tuple(boxes), angle, w, h)
        if current == key:
            hits += 1
        else:
            samples = project_samples(boxes, angle, w, h)
            key = current
            misses += 1
        depths = [rng.uniform(1, 12) for _ in range(w*h)]
        direct = project_samples(boxes, angle, w, h)
        assert thin_ranks(samples, depths, w, h) == thin_ranks(direct, depths, w, h)
    assert hits and misses == 3
    return hits, misses


def workload(rng):
    old_pixels = new_pixels = 0
    for _ in range(120):
        x, y = rng.uniform(20, 800), rng.uniform(20, 800)
        horizontal = rng.choice((True, False))
        width, height = (rng.uniform(70, 220), rng.uniform(3, 12))
        if not horizontal:
            width, height = height, width
        dx, dy = rng.uniform(-20, 20), rng.uniform(-20, 20)
        rects = rectangles([(x, y, x+width, y+height),
                            (x+dx, y+dy, x+width+dx, y+height+dy)], 1024, 1024)
        old_pixels += tile_pixels(rects, 1024, 1024)
        new_pixels += sum(b-a+1 for spans in row_spans(rects).values() for a, b in spans)
    return old_pixels, new_pixels


def estimate(old_pixels, new_pixels, upload_fraction, upload_calls):
    # Illustrative disjoint CPU-stage budgets in ms, NOT measured V18.035 costs.
    budgets = {"lt_chart_rebuild": 4., "lt_bvh_upload": 1.,
               "shadow_copy": 1.5, "shadow_depth": 7., "shadow_edges": 4.}
    depth_saving = 1 - new_pixels / old_pixels
    upload_saving = 1 - upload_fraction - .01 * (upload_calls - 1)
    savings = {"lt_chart_rebuild": budgets["lt_chart_rebuild"] * .75,
               "lt_bvh_upload": budgets["lt_bvh_upload"] * upload_saving,
               "shadow_copy": budgets["shadow_copy"] * .90,
               "shadow_depth": budgets["shadow_depth"] * depth_saving,
               "shadow_edges": budgets["shadow_edges"] * .40 * .75}
    shared = sum(savings[k] for k in ("shadow_copy", "shadow_depth", "shadow_edges"))
    lt = sum(savings.values())
    baselines = {"DX11": 88.7, "Vulkan": 90.8, "LT": 48.2}
    models = {}
    for backend, baseline in baselines.items():
        gain = lt if backend == "LT" else shared
        models[backend] = {"previous_model_ms": baseline,
            "fully_serial_gain_ms": round(gain, 2),
            "fully_serial_result_ms": round(baseline-gain, 2),
            "half_on_critical_path_result_ms": round(baseline-gain*.5, 2)}
    return {"assumed_stage_budgets_ms": budgets,
            "assumed_chart_reuse_fraction": .75, "assumed_extra_upload_call_cost_ms": .01,
            "synthetic_bvh_upload_fraction": round(upload_fraction, 4),
            "synthetic_bvh_calls_per_update": round(upload_calls, 2),
            "assumed_exclusive_shadow_fraction": .90,
            "assumed_edge_projection_share": .40, "assumed_thin_cache_hit_fraction": .75,
            "synthetic_depth_pixel_saving_fraction": round(depth_saving, 4),
            "assumed_savings_ms": {k: round(v, 2) for k, v in savings.items()},
            "illustrative_backend_models": models}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seed", type=int, default=36035)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    rng = random.Random(args.seed)
    test_shadow(rng)
    sparse, full, upload_fraction, upload_calls = test_bvh(rng)
    test_charts()
    thin_hits, thin_misses = test_thin_cache(rng)
    old, new = workload(rng)
    report = {"version": "18.036", "seed": args.seed,
        "scope": "Independent Python models, no WARP compilation or GPU execution",
        "checks": {"shadow_reference_cases": 120, "bvh_sparse_uploads": sparse,
                   "bvh_full_fallbacks": full, "chart_decisions": "passed",
                   "thin_depth_revalidation": "passed", "thin_cache_hits": thin_hits,
                   "thin_cache_misses": thin_misses},
        "synthetic_shadow_pixels": {"previous_tiles": old, "new_spans": new},
        "model": estimate(old, new, upload_fraction, upload_calls),
        "limits": "Stage budgets, hit rates and overlap are assumptions. GPU time and quality require a real WARP benchmark."}
    text = json.dumps(report, indent=2, ensure_ascii=False) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(text, encoding="utf-8")
    print(text, end="")


if __name__ == "__main__":
    main()
