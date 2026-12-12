#!/usr/bin/env python3
"""Inventory the exact shipped master manifest; produce a readable 1985 conversion plan."""
import argparse
import collections
import json
from pathlib import Path
import unicodedata

def normalized(text):
    return "".join(c for c in unicodedata.normalize("NFKD", text.lower())
                   if not unicodedata.combining(c))

def read(root, rel):
    path = (root / rel).resolve()
    if not path.is_relative_to(root):
        raise ValueError(f"resource escapes scene root: {rel}")
    return json.loads(path.read_text(encoding="utf-8-sig"))

def classify(parent, ident, material, mesh):
    label = normalized(" ".join((parent, ident, material)))
    kind = mesh.get("type", "unknown")
    if any(w in label for w in ("fresque", "mosaique", "energetik_fresco", "personnage_facade")):
        return "artwork_plane_keep_uv"
    if "pool_water" in label or "piscine olympique/eau" in label:
        return "water_plane_keep_basin"
    if any(w in label for w in ("escalier", "garde-corps", "seuil", "verriere", "fond du bassin")):
        return "structural_preserve_openings"
    if kind == "box":
        return "planar_quads"
    if kind == "foliage_canopy" or any(w in label for w in ("vegetation", "feuillage", "arbres", "fleurs")):
        return "organic_silhouette_lod"
    if kind in ("uv_sphere", "triangle_mesh"):
        return "mesh_or_textured_card_by_projected_size"
    return "retain_source"

def inventory(manifest_path):
    root = manifest_path.resolve().parent
    manifest = read(root, manifest_path.name)
    if manifest.get("format") != "m3d-scene-v16":
        raise ValueError("unexpected scene format")
    meshes, instances, materials, cameras = {}, {}, {}, {}
    sectors = []
    for sector in manifest["sectors"]:
        entry = {"id": sector["id"], "resources": {}}
        for kind, field, target in (
            ("geometry", "meshes", meshes), ("instances", "instances", instances),
            ("materials", "materials", materials), ("cameras", "cameras", cameras)):
            refs = sector.get(kind, [])
            entry["resources"][kind] = refs
            for rel in refs:
                for value in read(root, rel).get(field, []):
                    ident = value["id"]
                    if ident in target and target[ident] != value:
                        raise ValueError(f"conflicting {kind} ID: {ident}")
                    target[ident] = value
        sectors.append(entry)
    parents = collections.Counter()
    types = collections.Counter()
    policies = collections.Counter()
    plan = []
    for ident, obj in instances.items():
        parent = obj.get("parent", "")
        mesh = meshes[obj["geometry"]]
        material = obj.get("material", "")
        policy = classify(parent, ident, material, mesh)
        parents[parent.split("/")[0] or "(root)"] += 1
        types[mesh.get("type", "unknown")] += 1
        policies[policy] += 1
        plan.append({"id": ident, "parent": parent, "geometry": obj["geometry"],
                     "material": material, "policy": policy,
                     "meshFaces": len(mesh.get("faces", [])) if mesh.get("type") == "triangle_mesh" else None})
    return {"schema": 1, "sourceRevision": manifest.get("revision"), "sectors": sectors,
            "instanceCount": len(instances), "meshCount": len(meshes),
            "materialCount": len(materials), "cameraCount": len(cameras),
            "byParent": dict(parents.most_common()), "byGeometry": dict(types.most_common()),
            "byPolicy": dict(policies.most_common()), "objects": plan,
            "note": "Policy inventory, not measured frame statistics. Actual quad merging and card choice are validated at runtime."}

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("manifest", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    result = inventory(args.manifest)
    if not result["instanceCount"]:
        raise ValueError("empty master inventory")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2, ensure_ascii=False)+"\n", encoding="utf-8")
    print(json.dumps({k:v for k,v in result.items() if k != "objects"}, ensure_ascii=False, indent=2))

if __name__ == "__main__":
    main()
