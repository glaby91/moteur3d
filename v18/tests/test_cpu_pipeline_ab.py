import importlib.util
from pathlib import Path
import unittest

path = Path(__file__).resolve().parents[2] / ".github/scripts/warp_cpu_pipeline_ab.py"
spec = importlib.util.spec_from_file_location("warp_cpu_pipeline_ab", path)
bench = importlib.util.module_from_spec(spec)
spec.loader.exec_module(bench)


class BenchmarkTests(unittest.TestCase):
    def test_variants(self):
        for variant, (physics, optics, shadows) in bench.VARIANTS.items():
            steps = bench.scenario("lumatrace", variant, 1280, 720, 3)["steps"]
            self.assertEqual(steps[0]["options"]["escargot"], optics)
            self.assertEqual(steps[1]["physics_enabled"], physics)
            self.assertEqual(steps[1]["options"]["shadows"], shadows)

    def test_pair_quality(self):
        rows = [dict(backend="vulkan", variant="medium", version=v, status="completed",
                     worker_p50_ms=t, image_sha256="same", frames=8)
                for v, t in [("before", 20), ("after", 15)]]
        pair = bench.compare(rows)[0]
        self.assertEqual(pair["reduction_percent"], 25)
        self.assertEqual(pair["quality"], "usable")
        self.assertIsNone(bench.compare(rows)[1]["reduction_percent"])
        rows[1]["frames"] = 2
        self.assertEqual(bench.compare(rows)[0]["quality"], "low_sample")
        rows[1]["frames"] = 8
        rows[1]["image_sha256"] = "different"
        self.assertEqual(bench.compare(rows)[0]["quality"], "image_changed_or_unknown")
        rows[1]["image_sha256"] = "same"
        rows[1]["status"] = "completed_shutdown_timeout"
        self.assertIsNone(bench.compare(rows)[0]["reduction_percent"])
        self.assertEqual(bench.compare(rows)[0]["quality"], "shutdown_timeout")

    def test_completed_report_and_shutdown(self):
        report = {"status": "completed", "results": [
            {"status": "ok", "image_sha256": "abc"},
            {"status": "ok", "frames": 9, "worker_ms": {"p50": 20}}]}
        self.assertEqual(bench.collect_result(report, 0)["status"], "completed")
        row = bench.collect_result(report, 1, shutdown_timeout=True)
        self.assertEqual(row["status"], "completed_shutdown_timeout")
        self.assertEqual(row["frames"], 9)
        self.assertEqual(bench.collect_result(report, 1)["status"], "failed")
        self.assertEqual(bench.collect_result({"status": "running"}, 1, timed_out=True)["status"], "timeout")
        self.assertEqual(bench.collect_result({"status": "failed", "results": [
            {"status": "failed", "error": "Vulkan unavailable"}]}, 1)["error"], "Vulkan unavailable")


if __name__ == "__main__":
    unittest.main()
