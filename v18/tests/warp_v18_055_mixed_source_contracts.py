"""Source contracts for mixed effects. Does not compile or exercise GPU code."""
from pathlib import Path
import hashlib
import json
import unittest

ROOT = Path(__file__).resolve().parents[2]
NATIVE = ROOT / "experiments/2026-10-30-cote-ete-gt/native_v14/src"


def read(path):
    return path.read_text(encoding="utf-8")


def project_previous(point, eye, right, up, forward, tan_half, aspect, near):
    relative = tuple(a - b for a, b in zip(point, eye))
    dot = lambda a, b: sum(x * y for x, y in zip(a, b))
    x, y, z = (dot(relative, axis) for axis in (right, up, forward))
    if z <= near:
        return None
    uv = (0.5 + 0.5 * x / (z * tan_half),
          0.5 - 0.5 * y * aspect / (z * tan_half))
    return (uv, z) if all(0 < v < 1 for v in uv) else None


class MixedEffectsContracts(unittest.TestCase):
    def test_reflection_weights(self):
        for weight in (0, 0.3, 0.7):
            for confidence in (0, 0.25, 1):
                for coverage in (0, 0.5, 1):
                    probe = (1 - confidence) * weight * coverage
                    hit = confidence * weight
                    self.assertLessEqual(probe + hit, 1 + 1e-9)
                    if confidence == 1:
                        self.assertEqual(probe, 0)
        shader = read(NATIVE / "m3d_ssr_shader.h")
        self.assertIn("(1.-confidence)*weight*probe.a", shader)
        self.assertIn("(hitColor-base)*(confidence*weight)", shader)

    def test_camera_reprojection_and_rejection(self):
        axes = ((1, 0, 0), (0, 1, 0), (0, 0, 1))
        uv, z = project_previous((1, 0, 4), (0, 0, 0), *axes, 1, 2, 0.1)
        self.assertEqual((uv, z), ((0.625, 0.5), 4))
        uv2, _ = project_previous((1, 0, 4), (1, 0, 0), *axes, 1, 2, 0.1)
        self.assertEqual(uv2, (0.5, 0.5))
        self.assertIsNone(project_previous((0, 0, -1), (0, 0, 0), *axes, 1, 2, 0.1))
        self.assertIsNone(project_previous((9, 0, 1), (0, 0, 0), *axes, 1, 2, 0.1))
        shader = read(NATIVE / "m3d_ssr_shader.h")
        for marker in ("previousSurface.Load", "oldView.z", "dot(oldSurface.xyz,metadata.xyz)",
                       "abs(oldSurface.w-metadata.w)"):
            self.assertIn(marker, shader)

    def test_history_layout_and_resources(self):
        shader = read(NATIVE / "m3d_ssr_shader.h")
        host = read(NATIVE / "m3d_ssr_d3d11.h")
        for field in ("previousEye", "previousForward", "previousRight", "previousUp", "previousProjection"):
            self.assertIn("float4 " + field, shader)
            self.assertIn(field, host)
        self.assertIn("sizeof(Constants)==272", host)
        self.assertIn("OMSetRenderTargets(3,targets", host)
        self.assertIn("previousProbes_.Get()==probesView", host)
        self.assertIn("distance2<=4.f&&forwardDot>=.90f", host)

    def test_surface_order_and_transparency(self):
        cpp = read(NATIVE / "m3d_directx11.cpp")
        start = cpp.index("// Apply contact occlusion")
        ao = cpp.index("if(aoRequested)", start)
        reflections = cpp.index("if(reflectionPost)", ao)
        bloom = cpp.index("if(bloomRequested)", reflections)
        self.assertLess(ao, reflections)
        self.assertLess(reflections, bloom)
        self.assertIn("surfaceMaskBlend_", cpp)
        shader = read(NATIVE / "m3d_directx11_raster_shader.h")
        self.assertIn("float postMask=isTransparentLayer?0.", shader)
        self.assertIn("ambientShare*postMask", shader)
        self.assertIn("ambientAt(int2(v.p.xy))", read(NATIVE / "m3d_surface_effects_shader.h"))

    def test_water_and_metal_selection(self):
        footprint = read(ROOT / "v17/escargot/footprint.h")
        projected = read(ROOT / "v17/escargot/object_projected.h")
        catalog = read(NATIVE / "m3d_zreflect_catalog.h")
        self.assertIn("metal>=.50f&&rough<=.35f", footprint)
        self.assertIn("water||smoothMetal", catalog)
        self.assertIn("waterMaterial(rt_.renderScene.mat[r.candidate.material]))++m.waterVisible", projected)
        self.assertIn("waterMaterial(s.mat[a.material])))r.resolutionPercent=100u", projected)
        self.assertIn("if(a.candidate.polished!=b.candidate.polished)", projected)

    def test_scenario_and_revision(self):
        folder = ROOT / "v18/tools/scenarios"
        catalog = json.loads(read(folder / "catalog.json"))
        entry = next(s for s in catalog["scenarios"] if s["id"] == "mixed-effects-055")
        script = folder / entry["file"]
        self.assertEqual(hashlib.sha256(script.read_bytes()).hexdigest(), entry["sha256"])
        self.assertEqual(json.loads(read(ROOT / "v18/version.json"))["engine"]["build"], 55)
        self.assertIn("water_receivers", read(script))
        self.assertIn("motion_temporal", read(script))


if __name__ == "__main__":
    unittest.main()
