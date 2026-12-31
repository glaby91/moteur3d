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

    def test_pair_missing_and_changed_images(self):
        rows = [dict(backend="vulkan", variant="medium", version=v, status="completed",
                     worker_p50_ms=t, image_sha256=h)
                for v, t, h in [("before", 20, "a"), ("after", 15, "b")]]
        pairs = bench.compare(rows)
        self.assertEqual(pairs[0]["reduction_percent"], 25)
        self.assertFalse(pairs[0]["image_identical"])
        self.assertIsNone(pairs[1]["reduction_percent"])


if __name__ == "__main__":
    unittest.main()
