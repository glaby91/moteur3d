"""Checks the overlay and its non-destructive merge using a temporary scene."""
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from merge_into_warp18 import merge, read, write

ROOT=Path(__file__).resolve().parents[1]
OVERLAY=ROOT/"warp18"

class OverlayTest(unittest.TestCase):
    def test_resources_and_registry(self):
        scene=read(OVERLAY/"scene.json")
        pack=read(OVERLAY/"scene-resources.json")
        instances={i["id"]:i for i in scene["instances"]}
        actors=scene["extensions"][0]["data"]["actors"]
        self.assertEqual(len(instances),63)
        self.assertEqual(len(actors),60)
        self.assertEqual(len({a["instance"] for a in actors}),60)
        for a in actors:
            self.assertEqual(a["type"],"rotation")
            self.assertIn(a["instance"],instances)
            self.assertAlmostEqual(sum(x*x for x in a["axisLocal"]),1.)
        for kind in ("meshes","materials","textures"):
            for record in pack["resources"][kind]:
                self.assertEqual(hashlib.sha256((OVERLAY/record["uri"]).read_bytes()).hexdigest(),
                                 record["sha256"])

    def test_merge_preserves_legacy_and_source(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp); src=root/"base";src.mkdir();out=root/"merged"
            scene={"schema":"warp.object-scene/1","sceneId":"civic-main","revision":"18.001",
                   "assets":[{"id":"door","parts":[{"id":"panel"}],"materials":{},
                   "extensions":[{"id":"warp.articulation","version":"1.0","data":{"joints":[
                       {"type":"prismatic","partId":"panel","axisLocal":[1,0,0],"limitsMeters":[0,3]}]}}]}],
                   "instances":[{"id":"door.1","asset":"door"}],
                   "extensions":[{"id":"warp.scene-script","version":"1.0","data":{"rules":[
                       {"on":"key","key":"O","instance":"door.1","part":"panel","action":"toggle"}]}}]}
            write(src/"scene.json",scene)
            def record(name):
                return {"uri":name+".json","sha256":hashlib.sha256((src/(name+".json")).read_bytes()).hexdigest()}
            for name in ("cameras","lighting"):
                write(src/(name+".json"),{"sceneRevision":"18.001","schema":"test"})
            write(src/"scene-resources.json",{"schema":"warp.resource-pack/1","sceneRevision":"18.001",
                 "scene":record("scene"),"documents":{name:record(name) for name in ("cameras","lighting")},
                 "resources":{"meshes":[],"materials":[],"textures":[]}})
            original=(src/"scene.json").read_bytes()
            self.assertEqual(merge(src,OVERLAY,out),60)
            self.assertEqual((src/"scene.json").read_bytes(),original)
            merged=read(out/"scene.json")
            pack=read(out/"scene-resources.json")
            self.assertEqual(pack["sceneRevision"],merged["revision"])
            self.assertEqual(pack["scene"]["sha256"],hashlib.sha256((out/"scene.json").read_bytes()).hexdigest())
            for name,rec in pack["documents"].items():
                self.assertEqual(read(out/rec["uri"])["sceneRevision"],merged["revision"])
                self.assertEqual(rec["sha256"],hashlib.sha256((out/rec["uri"]).read_bytes()).hexdigest())
            data=merged["extensions"][0]["data"]
            self.assertEqual(len(data["actors"]),61)
            self.assertEqual(data["actors"][0]["instance"],"door.1")
            self.assertEqual(data["rules"],scene["extensions"][0]["data"]["rules"])
            for kind,records in read(out/"scene-resources.json")["resources"].items():
                for record in records:
                    self.assertEqual(hashlib.sha256((out/record["uri"]).read_bytes()).hexdigest(),
                                     record["sha256"])
            with self.assertRaises(ValueError):
                merge(out,OVERLAY,root/"again")
            with self.assertRaises(ValueError):
                merge(src,OVERLAY,out)

if __name__=="__main__":
    unittest.main()
