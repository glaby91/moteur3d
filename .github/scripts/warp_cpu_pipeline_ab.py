"""Bounded paired WARP benchmark. Run one fresh process per version and case."""
import argparse
import csv
import json
import os
from pathlib import Path
import subprocess
import time

BACKENDS = ("dx11_raster", "vulkan", "lumatrace")
VARIANTS = {
    "medium": (True, True, True),
    "physics_off": (False, True, True),
    "optics_off": (True, False, True),
    "shadows_off": (True, True, False),
}


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def scenario(backend, variant, width, height, seconds):
    physics, optics, shadows = VARIANTS[variant]
    options = dict(msaaSamples=2, rasterAnisotropy=8, rasterLodPercent=85,
                   rasterCull=True, rasterDynamicLod=True, lumaProfile=2,
                   computeGiProfile=1, shadows=shadows, reflections=True,
                   escargot=optics, zReflect=False, ssr=False, localProbes=False,
                   hybridOptics=False, ssao=False, hdrBloom=False, zAtmosphere=False,
                   volumetricFog=False, rainMode=0, rasterClouds=False, functionProfiling=True)
    return {"schema": 1, "steps": [
        {"op": "render", "name": "reference_view", "backend": backend,
         "camera": "overview", "width": width, "height": height, "repeats": 1,
         "warmup": 1, "capture_hash": True, "save_image": False, "hour": 14,
         "options": options},
        {"op": "motion.benchmark", "name": variant, "backend": backend,
         "camera_from": "overview", "camera_to": "v6_monument_front",
         "width": width, "height": height, "duration_seconds": seconds,
         "physics_enabled": physics, "save_frames": False, "save_snapshots": False,
         "options": options},
    ]}


def read_report(path):
    if not path.is_file():
        return {"status": "missing_report"}
    try:
        return json.loads(path.read_text(encoding="utf-8-sig"))
    except (ValueError, OSError) as exc:
        return {"status": "invalid_report", "error": str(exc)}


def collect_result(report, exit_code, timed_out=False, shutdown_timeout=False):
    results = report.get("results", [])
    status = report.get("status", "missing_report")
    row = {"status": status, "exit_code": exit_code,
           "shutdown_timeout": shutdown_timeout, "process_timeout": timed_out}
    if timed_out:
        row["status"] = "timeout"
        row["report_status"] = status
        return row
    if status != "completed" or len(results) != 2:
        if results:
            row["error"] = results[-1].get("error", "Scenario did not complete")
        if status == "completed":
            row["status"] = "failed"
        return row
    view, motion = results
    if view.get("status") != "ok" or motion.get("status") != "ok":
        row["status"] = "failed"
        return row
    if shutdown_timeout:
        # The report was committed before termination. Retain the measurements
        # and flag the shutdown failure so they cannot qualify as a clean pair.
        row["status"] = "completed_shutdown_timeout"
    elif exit_code != 0:
        row["status"] = "failed"
        return row
    row.update(image_sha256=view.get("image_sha256"),
               worker_p50_ms=motion.get("worker_ms", {}).get("p50"),
               worker_p95_ms=motion.get("worker_ms", {}).get("p95"),
               physics_p50_ms=motion.get("physics_ms", {}).get("p50"),
               gpu_p50_ms=motion.get("gpu_reported_ms", {}).get("p50"),
               frames=motion.get("frames"), cpu_functions=motion.get("cpu_functions", []))
    return row


def run_case(exe, scene, folder, backend, variant, args, timeout):
    folder.mkdir(parents=True, exist_ok=False)
    spec = folder / "scenario.json"
    write_json(spec, scenario(backend, variant, args.width, args.height, args.seconds))
    env = os.environ.copy()
    env["QT_QPA_PLATFORM"] = "windows"
    if args.software_dx11 and backend != "vulkan":
        env["M3D_V16_FORCE_WARP"] = "1"
    else:
        env.pop("M3D_V16_FORCE_WARP", None)
    cmd = [str(exe), "--scenario-run", "--scene", str(scene), "--scenario-file", str(spec),
           "--scenario-dir", str(folder), "--scenario-frame-timeout-seconds", str(max(1, int(timeout)))]
    started = time.monotonic()
    report_path = folder / "scenario.report.json"
    timed_out = shutdown_timeout = False
    try:
        with (folder / "stdout.log").open("wb") as out, (folder / "stderr.log").open("wb") as err:
            process = subprocess.Popen(cmd, env=env, stdout=out, stderr=err)
            deadline = started + timeout
            terminal_at = None
            try:
                while process.poll() is None:
                    now = time.monotonic()
                    report = read_report(report_path)
                    if report.get("status") in ("completed", "failed", "scene_error", "cancelled"):
                        if terminal_at is None:
                            terminal_at = now
                    if terminal_at is not None and now - terminal_at >= args.shutdown_grace:
                        shutdown_timeout = True
                        break
                    if now >= deadline:
                        shutdown_timeout = terminal_at is not None
                        timed_out = terminal_at is None
                        break
                    try:
                        process.wait(timeout=min(0.5, max(0.01, deadline - now)))
                    except subprocess.TimeoutExpired:
                        pass
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait(timeout=10)
        row = collect_result(read_report(report_path), process.returncode, timed_out, shutdown_timeout)
    except (OSError, subprocess.SubprocessError) as exc:
        row = {"status": "launch_error", "error": str(exc)}
    row["elapsed_seconds"] = round(time.monotonic() - started, 3)
    return row


def compare(rows, min_frames=5):
    indexed = {(r["backend"], r["variant"], r["version"]): r for r in rows}
    pairs = []
    for backend in dict.fromkeys(r["backend"] for r in rows):
        for variant in VARIANTS:
            a = indexed.get((backend, variant, "before"), {})
            b = indexed.get((backend, variant, "after"), {})
            x, y = a.get("worker_p50_ms"), b.get("worker_p50_ms")
            statuses = (a.get("status", "not_run"), b.get("status", "not_run"))
            complete = all(s in ("completed", "completed_shutdown_timeout") for s in statuses)
            observed = 100 * (x-y) / x if complete and x and y else None
            ah, bh = a.get("image_sha256"), b.get("image_sha256")
            same = ah == bh if ah and bh else None
            if not complete or observed is None:
                quality = "incomplete"
            elif "completed_shutdown_timeout" in statuses:
                quality = "shutdown_timeout"
            elif min(a.get("frames") or 0, b.get("frames") or 0) < min_frames:
                quality = "low_sample"
            elif same is not True:
                quality = "image_changed_or_unknown"
            else:
                quality = "usable"
            pairs.append({"backend": backend, "variant": variant,
                          "before_status": statuses[0], "after_status": statuses[1],
                          "before_p50_ms": x, "after_p50_ms": y,
                          "before_frames": a.get("frames"), "after_frames": b.get("frames"),
                          "quality": quality, "observed_reduction_percent": observed,
                          "reduction_percent": observed if quality == "usable" else None,
                          "image_identical": same})
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", required=True, type=Path)
    parser.add_argument("--after", required=True, type=Path)
    parser.add_argument("--scene", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--backends", nargs="+", choices=BACKENDS, default=list(BACKENDS))
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=720)
    parser.add_argument("--seconds", type=float, default=3)
    parser.add_argument("--case-timeout", type=float, default=120)
    parser.add_argument("--budget", type=float, default=900)
    parser.add_argument("--software-dx11", action="store_true")
    parser.add_argument("--shutdown-grace", type=float, default=3)
    parser.add_argument("--min-frames", type=int, default=5)
    args = parser.parse_args()
    if not (16 <= args.width <= 7680 and 16 <= args.height <= 4320 and
            1 <= args.seconds <= 3600 and args.case_timeout > 0 and args.budget > 0 and
            args.shutdown_grace > 0 and args.min_frames > 0):
        parser.error("Invalid size, duration or budget")
    args.output = args.output.resolve()
    args.output.mkdir(parents=True, exist_ok=False)
    scene = args.scene.resolve()
    exes = {"before": args.before.resolve(), "after": args.after.resolve()}
    for path in [scene, *exes.values()]:
        if not path.exists():
            parser.error(f"Missing path {path}")
    end = time.monotonic() + args.budget
    rows = []
    for vi, variant in enumerate(VARIANTS):
        for bi, backend in enumerate(dict.fromkeys(args.backends)):
            # Alternate order to reduce systematic first/second-run bias.
            order = ("before", "after") if (vi + bi) % 2 == 0 else ("after", "before")
            for version in order:
                remaining = end - time.monotonic()
                print(f"{backend} {variant} {version}", flush=True)
                if remaining < 1:
                    row = {"status": "budget_exhausted"}
                else:
                    row = run_case(exes[version], scene, args.output / backend / variant / version,
                                   backend, variant, args, min(args.case_timeout, remaining))
                row.update(backend=backend, variant=variant, version=version)
                rows.append(row)
                write_json(args.output / "runs.json", rows)
    pairs = compare(rows, args.min_frames)
    write_json(args.output / "comparisons.json", pairs)
    with (args.output / "comparisons.csv").open("w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=list(pairs[0]))
        writer.writeheader()
        writer.writerows(pairs)
    write_json(args.output / "protocol.json", {
        "width": args.width, "height": args.height, "seconds": args.seconds,
        "software_dx11": args.software_dx11, "budget_seconds": args.budget,
        "shutdown_grace_seconds": args.shutdown_grace, "min_frames": args.min_frames,
        "note": "Offscreen worker includes readback. Hash equality checks one fixed view only. "
                "GPU timing may be unavailable. A software DX11 result does not predict hardware performance. "
                "A matching fixed-view hash does not validate the full motion sequence. Shutdown timeouts "
                "and low sample counts are excluded from accepted reductions.",
    })
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
