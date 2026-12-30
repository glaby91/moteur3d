"""Source contract checks for V18.054. These do not build or run GPU code."""
from pathlib import Path
import hashlib
import json
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
DX = ROOT / "experiments/2026-10-30-cote-ete-gt/native_v14/src"


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


class MirrorContracts(unittest.TestCase):
    def test_geode_semantics_and_policy(self):
        policy = read("engine/scene/object_scene_runtime.cpp")
        planner = read("v17/escargot/object_projected.h")
        self.assertIn('part.semantic.end(),"reflector"', policy)
        self.assertIn("ZEscargotPolicy::Allowed:ZEscargotPolicy::Disabled", policy)
        self.assertIn('QStringLiteral("geode")', planner)
        self.assertIn('QStringLiteral("reflector")', planner)
        self.assertIn("geodeExterior(object.id.toStdString(),geode,reflector)", planner)

    def test_full_resolution_contract(self):
        planner = read("v17/escargot/object_projected.h")
        gpu = (DX / "m3d_escargot_projected_d3d11.h").read_text(encoding="utf-8")
        self.assertIn("plan.data[3]=fullMirrorResolution_?1.f:0.f", planner)
        self.assertIn("r.resolutionPercent=100u", planner)
        self.assertIn("targetPercent=fullMirrorResolution_?100u:75u", planner)
        self.assertIn("fullResolution?w:w*3/4", gpu)
        self.assertIn("r.resolutionPercent==100&&rangeIndex<4", gpu)

    def test_artwork_policy(self):
        adapter = read("v18/backends/v18_scene_adapter.cpp")
        resources = read("engine/scene/scene_resources.cpp")
        self.assertIn('"planarReflection","textureDetail"', resources)
        self.assertIn("out.preserveTextureDetail=true", adapter)
        for name in ("cse_energetik_fresco", "cse_personnage_facade", "v653_zorb_mural"):
            self.assertIn(name, adapter)

    def test_genesis_raster_extraction_markers(self):
        raster = (DX / "m3d_directx11_raster_shader.h").read_text(encoding="utf-8")
        genesis = (DX / "m3d_genesis010_d3d11.h").read_text(encoding="utf-8")
        match = re.search(r'kShaderPart2\[\] = R"\((.*?)\)";', raster, re.S)
        self.assertIsNotNone(match)
        shader = match.group(1)
        signature = "float4 shadeMain(VSOut i,bool hybridRoute,out float3 hdr,out float opticalUsed) {"
        start = shader.index(signature)
        end = shader.index("\nfloat4 PSMain(VSOut i):SV_TARGET", start)
        shade = shader[start:end]
        derivatives = ("    float2 artworkDdx=ddx(i.uv),artworkDdy=ddy(i.uv);\n"
                       "    float3 dpdx=ddx(i.world),dpdy=ddy(i.world);")
        self.assertIn(derivatives, shade)
        self.assertNotRegex(shade.replace(derivatives, ""), r"\bdd[xy]\s*\(")
        self.assertIn('s.find(signature)', genesis)
        self.assertIn('s.substr(0,start)+shade', genesis)

    def test_scenario_catalog_checksum(self):
        folder = ROOT / "v18/tools/scenarios"
        catalog = json.loads((folder / "catalog.json").read_text(encoding="utf-8"))
        entry = next(s for s in catalog["scenarios"] if s["id"] == "mirrors-054")
        self.assertEqual(hashlib.sha256((folder / entry["file"]).read_bytes()).hexdigest(),
                         entry["sha256"])
        self.assertEqual(entry["minimumBuild"], 54)


if __name__ == "__main__":
    unittest.main()
