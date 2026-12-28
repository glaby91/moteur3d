#!/usr/bin/env python3
"""Convert a legacy WARP object-scene package to version-neutral WARP files.

This is an offline data converter. It imports no V16/V17 Python or C++ code and
does not build the engine. Mesh data is deduplicated by content; object and
instance placements remain separate in the resulting scene descriptor.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import mimetypes
import re
import shutil
import sys
import zipfile
from collections import Counter
from pathlib import Path, PurePosixPath
from typing import Any


SCENE_SCHEMA = "warp.object-scene/1"
MESH_SCHEMA = "warp.mesh/1"
MATERIAL_SCHEMA = "warp.material/1"
PACK_SCHEMA = "warp.resource-pack/1"
SOURCE_SCENE = "benchmark-civic/object-scene-v1.json"
# The scene has an independent release cycle. V17.653 remains the source
# revision used by the legacy format and camera/lighting documents.
SCENE_ID = "civic-main"
SCENE_VERSION = "SCENE-18.001"

# These surfaces were authored with the origin at the bottom of the image.
# Other meshes in the same documents (notably the facade mosaics) use the
# top-left origin, as do the geodes and the truck's near-side sign.
BOTTOM_UP_UVS = {
    *(f"geometry/v7-corrections.json#v7_fresco_quad_{row}_{column}"
      for row in range(2) for column in range(4)),
    *(f"geometry/v7-corrections.json#v7_engraving_quad_{side}_{column}"
      for side in ("fr", "uk") for column in range(4)),
    *(f"geometry/v8-nine-anomalies.json#v8_start_plot_number_{lane:02d}"
      for lane in range(1, 11)),
    "geometry/camion-icecream-v17-627.json#geo_icecream_sign_far",
}

PREVIEW_CAMERAS = {"v6_monument_front", "v7_pool_fresco", "v8_pool_blocks",
                   "v653_zorb_facade", "v653_zorb_interieur"}


def set_olympic_pool_depth(scene: dict[str, Any]) -> None:
    """Adapt only the imported pool placements; keep the source archive unchanged."""
    instances = scene["instances"]
    prefix = "Interieur/Piscine olympique/"
    groups: dict[str, list[dict[str, Any]]] = {}
    for instance in instances:
        parent = instance.get("properties", {}).get("legacyParent", "")
        if parent.startswith(prefix):
            groups.setdefault(parent.removeprefix(prefix), []).append(instance)

    expected = {"Fond": 1, "Parois": 4, "Eau": 1,
                "Mosaïque céramique/fond bassin": 1, "Bandes carrelage fond": 5,
                "Marquage fond": 10, "Echelles/Montants immerges": 4,
                "Echelles/Marches immergees": 12}
    for name, count in expected.items():
        if len(groups.get(name, [])) != count:
            raise ValueError(f"pool depth adaptation: expected {count} {name} placements")

    def transform(instance: dict[str, Any]) -> dict[str, Any]:
        value = instance["transform"]
        if value["rotation"] != [0.0, 0.0, 0.0, 1.0]:
            raise ValueError(f"pool depth adaptation: rotated placement {instance['id']}")
        return value

    # The upper face of the water box is at 0.1925 m. The finished
    # mosaic floor is at -1.803 m in the source scene.
    water = transform(groups["Eau"][0])
    water_top = water["translation"][1] + water["scale"][1] * 0.5
    floor = transform(groups["Mosaïque céramique/fond bassin"][0])
    old_floor = floor["translation"][1]
    drop = old_floor - (water_top - 3.0)
    if not 0.9 < drop < 1.1:
        raise ValueError(f"pool depth adaptation: unexpected source depth {water_top - old_floor}")

    for name in ("Fond", "Mosaïque céramique/fond bassin",
                 "Bandes carrelage fond", "Marquage fond"):
        for instance in groups[name]:
            transform(instance)["translation"][1] -= drop

    # Extend the walls downward, preserving their upper edge and coping.
    for instance in groups["Parois"]:
        value = transform(instance)
        value["translation"][1] -= drop * 0.5
        value["scale"][1] += drop

    # Extend the ladder uprights downward with their top ends fixed.
    for instance in groups["Echelles/Montants immerges"]:
        value = transform(instance)
        value["translation"][1] -= drop * 0.5
        value["scale"][1] += drop

    # Add three rungs to each ladder, reusing the existing rung asset.
    # The two ladders are identified by the centers of their rungs.
    import copy
    rungs = groups["Echelles/Marches immergees"]
    templates: dict[float, dict[str, Any]] = {}
    for instance in rungs:
        value = transform(instance)
        z = round(value["translation"][2], 2)
        if z not in templates or value["translation"][1] < templates[z]["transform"]["translation"][1]:
            templates[z] = instance
    if len(templates) != 2:
        raise ValueError("pool depth adaptation: expected two ladder positions")
    ids = {instance["id"] for instance in instances}
    for index, (_, template) in enumerate(sorted(templates.items())):
        for step in range(1, 4):
            rung = copy.deepcopy(template)
            rung["id"] = f"warp.v18.pool.ladder.{index}.rung.{step}"
            if rung["id"] in ids:
                raise ValueError(f"pool depth adaptation: duplicate {rung['id']}")
            rung["transform"]["translation"][1] -= 0.33 * step
            rung["properties"]["derivedFrom"] = template["id"]
            instances.append(rung)


def canonical_json(value: Any) -> bytes:
    return (json.dumps(value, ensure_ascii=False, sort_keys=True,
                       separators=(",", ":")) + "\n").encode("utf-8")


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def safe_relative(value: str) -> str:
    path = PurePosixPath(value.replace("\\", "/"))
    if path.is_absolute() or not value or any(part in ("", ".", "..") for part in path.parts):
        raise ValueError(f"unsafe or empty relative resource path: {value!r}")
    return path.as_posix()


def revision_hint(path: str) -> int:
    # V17 filenames use both v17-627 and v17_650; library files use v442.
    matches = re.findall(r"v(?:17[_-])?(\d{3})", Path(path).name, flags=re.IGNORECASE)
    return max((int(value) for value in matches), default=-1)


def latest(entries: list[tuple[str, dict[str, Any]]], label: str) -> tuple[str, dict[str, Any]]:
    if not entries:
        raise ValueError(f"missing source definition for {label}")
    return max(entries, key=lambda item: (revision_hint(item[0]), item[0]))


def vec3_sub(a: list[float], b: list[float]) -> tuple[float, float, float]:
    return a[0] - b[0], a[1] - b[1], a[2] - b[2]


def cross(a: tuple[float, float, float], b: tuple[float, float, float]) -> tuple[float, float, float]:
    return (a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0])


def normalized(value: tuple[float, float, float]) -> tuple[float, float, float]:
    length = math.sqrt(value[0] * value[0] + value[1] * value[1] + value[2] * value[2])
    if not math.isfinite(length) or length < 1.0e-20:
        return (0.0, 1.0, 0.0)
    return value[0] / length, value[1] / length, value[2] / length


def triangle_mesh(mesh: dict[str, Any]) -> tuple[list[list[float]], list[int]]:
    positions = mesh.get("vertices")
    faces = mesh.get("faces")
    uv = mesh.get("uv")
    normals = mesh.get("normals")
    if not isinstance(positions, list) or not isinstance(faces, list):
        raise ValueError(f"triangle mesh {mesh.get('id')} lacks vertices or faces")
    for point in positions:
        if not isinstance(point, list) or len(point) != 3 or not all(math.isfinite(float(x)) for x in point):
            raise ValueError(f"triangle mesh {mesh.get('id')} has an invalid vertex")
    if uv is not None and (not isinstance(uv, list) or len(uv) != len(positions)):
        raise ValueError(f"triangle mesh {mesh.get('id')} has a mismatched UV array")
    if normals is not None and (not isinstance(normals, list) or len(normals) != len(positions)):
        raise ValueError(f"triangle mesh {mesh.get('id')} has a mismatched normal array")

    indices: list[int] = []
    accumulated = [[0.0, 0.0, 0.0] for _ in positions]
    first_face_normal: list[tuple[float, float, float] | None] = [None for _ in positions]
    for face in faces:
        if not isinstance(face, list) or len(face) != 3:
            raise ValueError(f"triangle mesh {mesh.get('id')} contains a non-triangle face")
        triangle = [int(i) for i in face]
        if any(i < 0 or i >= len(positions) for i in triangle):
            raise ValueError(f"triangle mesh {mesh.get('id')} contains an out-of-range index")
        p0, p1, p2 = (positions[i] for i in triangle)
        normal = cross(vec3_sub(p1, p0), vec3_sub(p2, p0))
        for index in triangle:
            first_face_normal[index] = first_face_normal[index] or normal
            for axis in range(3):
                accumulated[index][axis] += normal[axis]
        indices.extend(triangle)

    vertices: list[list[float]] = []
    for index, position in enumerate(positions):
        if normals is not None:
            normal = normalized(tuple(float(x) for x in normals[index]))
        else:
            total = tuple(accumulated[index])
            if sum(value * value for value in total) < 1.0e-30:
                total = first_face_normal[index] or (0.0, 1.0, 0.0)
            normal = normalized(total)
        texcoord = uv[index] if uv is not None else (0.0, 0.0)
        if not isinstance(texcoord, (list, tuple)) or len(texcoord) != 2:
            raise ValueError(f"triangle mesh {mesh.get('id')} has an invalid UV")
        vertices.append([float(position[0]), float(position[1]), float(position[2]),
                         normal[0], normal[1], normal[2], float(texcoord[0]), float(texcoord[1])])
    return vertices, indices


def box_mesh(mesh: dict[str, Any]) -> tuple[list[list[float]], list[int]]:
    size = mesh.get("size")
    if not isinstance(size, list) or len(size) != 3 or any(float(x) <= 0 for x in size):
        raise ValueError(f"box mesh {mesh.get('id')} has an invalid size")
    hx, hy, hz = (float(x) * 0.5 for x in size)
    # Each face owns four vertices so its normals and UVs remain discontinuous.
    faces = [
        ((hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz), (hx, -hy, hz), (1, 0, 0)),
        ((-hx, -hy, hz), (-hx, hy, hz), (-hx, hy, -hz), (-hx, -hy, -hz), (-1, 0, 0)),
        ((-hx, hy, -hz), (-hx, hy, hz), (hx, hy, hz), (hx, hy, -hz), (0, 1, 0)),
        ((-hx, -hy, hz), (-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz), (0, -1, 0)),
        ((-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz), (0, 0, 1)),
        ((hx, -hy, -hz), (-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz), (0, 0, -1)),
    ]
    texcoords = ((0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0))
    vertices: list[list[float]] = []
    indices: list[int] = []
    for corners in faces:
        base = len(vertices)
        normal = corners[4]
        for corner, texcoord in zip(corners[:4], texcoords):
            vertices.append([*corner, *normal, *texcoord])
        indices.extend((base, base + 1, base + 2, base, base + 2, base + 3))
    return vertices, indices


def sphere_mesh(mesh: dict[str, Any]) -> tuple[list[list[float]], list[int]]:
    segments, rings = int(mesh.get("segments", 12)), int(mesh.get("rings", 8))
    if segments < 3 or rings < 2 or segments > 512 or rings > 512:
        raise ValueError(f"sphere mesh {mesh.get('id')} has invalid tessellation")
    vertices: list[list[float]] = []
    for ring in range(rings + 1):
        theta = math.pi * ring / rings
        for segment in range(segments + 1):
            phi = 2.0 * math.pi * segment / segments
            x, y, z = math.sin(theta) * math.cos(phi), math.cos(theta), math.sin(theta) * math.sin(phi)
            vertices.append([x, y, z, x, y, z, segment / segments, ring / rings])
    indices: list[int] = []
    for ring in range(rings):
        for segment in range(segments):
            a = ring * (segments + 1) + segment
            b, c, d = a + 1, a + segments + 1, a + segments + 2
            if ring != 0:
                indices.extend((a, b, c))
            if ring != rings - 1:
                indices.extend((b, d, c))
    return vertices, indices


def convert_mesh(mesh: dict[str, Any], source_ref: str) -> tuple[list[list[float]], list[int]]:
    kind = mesh.get("type")
    if kind == "triangle_mesh":
        vertices, indices = triangle_mesh(mesh)
        if source_ref in BOTTOM_UP_UVS:
            if not mesh.get("uv"):
                raise ValueError(f"missing UVs for {source_ref}")
            # Flip across the full image, including the two rows of the fresco.
            for vertex in vertices:
                vertex[7] = 1.0 - vertex[7]
        return vertices, indices
    if kind == "box":
        return box_mesh(mesh)
    if kind == "uv_sphere":
        return sphere_mesh(mesh)
    raise ValueError(f"unsupported used geometry type {kind!r} in {mesh.get('id')}")


def write_file(root: Path, relative_path: str, data: bytes) -> dict[str, str]:
    relative_path = safe_relative(relative_path)
    path = root / Path(*PurePosixPath(relative_path).parts)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return {"uri": relative_path, "sha256": sha256(data)}


def convert(archive: Path, output: Path, force: bool,
            scene_id: str = SCENE_ID, scene_version: str = SCENE_VERSION) -> dict[str, Any]:
    if not re.fullmatch(r"[a-z0-9]+(?:-[a-z0-9]+)*", scene_id):
        raise ValueError(f"invalid scene ID: {scene_id!r}")
    if not re.fullmatch(r"SCENE-[0-9]+[.][0-9]+", scene_version):
        raise ValueError(f"invalid scene version: {scene_version!r}")
    if output.exists():
        if not force and any(output.iterdir()):
            raise ValueError(f"output directory is not empty: {output} (use --force to replace it)")
        if force:
            shutil.rmtree(output)
    output.mkdir(parents=True, exist_ok=True)

    with zipfile.ZipFile(archive) as source:
        names = set(source.namelist())
        if SOURCE_SCENE not in names:
            raise ValueError(f"archive does not contain {SOURCE_SCENE}")

        def read_json(path: str) -> dict[str, Any]:
            value = json.loads(source.read(path))
            if not isinstance(value, dict):
                raise ValueError(f"expected JSON object in {path}")
            return value

        scene = read_json(SOURCE_SCENE)
        if scene.get("schema") != SCENE_SCHEMA or scene.get("revision") != "V17.653":
            raise ValueError("input is not the expected warp.object-scene/1 V17.653 scene")
        instance_ids = {instance.get("id") for instance in scene.get("instances", [])}
        required_geodes = {"v17.653.geode.left", "v17.653.geode.right"}
        if not required_geodes.issubset(instance_ids):
            raise ValueError("V17.653 source scene does not contain both requested geode placements")
        links = next((extension.get("data", {}) for extension in scene.get("extensions", [])
                      if extension.get("id") == "warp.legacy-sector-links"), None)
        if not isinstance(links, dict):
            raise ValueError("V17.653 source scene is missing its source-document index")

        set_olympic_pool_depth(scene)

        geometry_docs: dict[str, dict[str, Any]] = {}
        geometry_defs: dict[str, tuple[str, dict[str, Any]]] = {}
        for relative in links.get("geometryDocuments", []):
            relative = safe_relative(relative)
            source_path = f"benchmark-civic/{relative}"
            document = read_json(source_path)
            geometry_docs[relative] = document
            for mesh in document.get("meshes", []):
                key = f"{relative}#{mesh.get('id', '')}"
                geometry_defs[key] = (relative, mesh)

        old_mesh_refs = sorted({part["mesh"] for asset in scene.get("assets", [])
                                for part in asset.get("parts", [])})
        new_mesh_ids: dict[str, str] = {}
        mesh_records: dict[str, dict[str, str]] = {}
        mesh_payloads: dict[str, bytes] = {}
        mesh_stats = Counter()
        for old_ref in old_mesh_refs:
            if old_ref not in geometry_defs:
                raise ValueError(f"scene references missing legacy mesh {old_ref}")
            source_geometry_path, mesh = geometry_defs[old_ref]
            source_units = geometry_docs[source_geometry_path].get("units", "m")
            if source_units not in ("m", "meters"):
                raise ValueError(f"unsupported geometry units {source_units!r} in {source_geometry_path}")
            vertices, indices = convert_mesh(mesh, old_ref)
            identity = {"schema": MESH_SCHEMA, "vertices": vertices, "indices": indices}
            resource_id = "mesh." + sha256(canonical_json(identity))[:24]
            if resource_id not in mesh_payloads:
                document = {"schema": MESH_SCHEMA, "id": resource_id,
                            "vertices": vertices, "indices": indices}
                payload = canonical_json(document)
                relative_path = f"resources/meshes/{resource_id}.json"
                record = write_file(output, relative_path, payload)
                mesh_records[resource_id] = {"id": resource_id, **record}
                mesh_payloads[resource_id] = payload
                mesh_stats["vertices"] += len(vertices)
                mesh_stats["triangles"] += len(indices) // 3
            new_mesh_ids[old_ref] = resource_id

        for asset in scene.get("assets", []):
            for part in asset.get("parts", []):
                part["mesh"] = new_mesh_ids[part["mesh"]]
        scene["extensions"] = [extension for extension in scene.get("extensions", [])
                               if extension.get("id") != "warp.legacy-sector-links"]
        scene["extensions"].append({
            "id": "warp.scene-resource-pack",
            "version": "1.0",
            "dependencies": [],
            "data": {"uri": "scene-resources.json"},
        })
        scene["extensions"].append({
            "id": "warp.scene-identity",
            "version": "1.0",
            "dependencies": [],
            "data": {"sceneId": scene_id, "sceneVersion": scene_version},
        })
        scene["extensions"].append({
            "id": "warp.scene-provenance",
            "version": "1.0",
            "dependencies": [],
            "data": {"sourceRevision": "V17.653", "sourceScene": SOURCE_SCENE,
                     "sourceArchiveSha256": sha256(archive.read_bytes()),
                     "geometryReferenceCount": len(old_mesh_refs)},
        })

        material_defs: dict[str, list[tuple[str, dict[str, Any]]]] = {}
        pbr_defs: dict[str, list[tuple[str, dict[str, Any]]]] = {}
        for relative in links.get("instanceDocuments", []):
            # Instance docs carry no render resources; their data is kept in
            # the legacy source map. The scene itself owns the current placements.
            safe_relative(relative)
        for member in sorted(names):
            if not member.startswith("benchmark-civic/materials/") or not member.endswith(".json"):
                continue
            document = read_json(member)
            for material in document.get("materials", []):
                if isinstance(material, dict) and material.get("id"):
                    material_defs.setdefault(material["id"], []).append((member, material))
        for member in sorted(names):
            if not member.startswith("benchmark-civic/pbr/") or not member.endswith(".json"):
                continue
            document = read_json(member)
            for texture_set in document.get("sets", []):
                if isinstance(texture_set, dict) and texture_set.get("id"):
                    pbr_defs.setdefault(texture_set["id"], []).append((member, texture_set))

        used_materials = sorted({material_id for asset in scene.get("assets", [])
                                 for material_id in asset.get("materials", {}).values()} |
                                {material_id for instance in scene.get("instances", [])
                                 for material_id in instance.get("materialOverrides", {}).values()})
        texture_records: dict[str, dict[str, Any]] = {}
        material_records: dict[str, dict[str, str]] = {}
        for material_id in used_materials:
            source_material_path, source_material = latest(material_defs.get(material_id, []), material_id)
            base_color = source_material.get("baseColor", [1.0, 1.0, 1.0])
            if len(base_color) == 3:
                base_color = [*base_color, 1.0]
            if not isinstance(base_color, list) or len(base_color) != 4:
                raise ValueError(f"material {material_id} has invalid baseColor")
            source_texture_id = source_material.get("textureSet")
            texture_fields = {"baseColorTexture": "", "normalTexture": "",
                              "metallicRoughnessTexture": "", "emissionTexture": ""}
            pbr_source: dict[str, Any] | None = None
            pbr_source_path = ""
            if source_texture_id:
                pbr_source_path, pbr_source = latest(pbr_defs.get(source_texture_id, []), source_texture_id)
                image_file = pbr_source.get("imageFile")
                if image_file:
                    image_file = safe_relative(image_file)
                    archive_path = f"benchmark-civic/{image_file}"
                    if archive_path not in names:
                        raise ValueError(f"PBR set {source_texture_id} refers to missing image {image_file}")
                    image_bytes = source.read(archive_path)
                    suffix = Path(image_file).suffix.lower()
                    texture_uri = f"resources/textures/{sha256(image_bytes)[:24]}{suffix}"
                    if source_texture_id not in texture_records:
                        texture_record = write_file(output, texture_uri, image_bytes)
                        texture_records[source_texture_id] = {
                            "id": source_texture_id, **texture_record,
                            "mimeType": mimetypes.guess_type(image_file)[0] or "application/octet-stream",
                            "channels": pbr_source.get("channels", ["albedo"]),
                            "source": {"document": pbr_source_path.removeprefix("benchmark-civic/"),
                                       "image": image_file},
                        }
                    channels = {str(channel).lower() for channel in pbr_source.get("channels", ["albedo"])}
                    if "albedo" in channels or "basecolor" in channels or not channels:
                        texture_fields["baseColorTexture"] = source_texture_id
                    if "normal" in channels:
                        texture_fields["normalTexture"] = source_texture_id
                    if "roughness" in channels or "metallic" in channels:
                        texture_fields["metallicRoughnessTexture"] = source_texture_id

            emission = source_material.get("emission", {})
            if not isinstance(emission, dict):
                emission = {}
            known = {"id", "baseColor", "roughness", "metallic", "transmission", "ior",
                     "textureSet", "emission"}
            source_properties = {key: value for key, value in source_material.items() if key not in known}
            source_properties["sourceDocument"] = source_material_path.removeprefix("benchmark-civic/")
            source_properties["sourceTextureSet"] = source_texture_id or ""
            if pbr_source is not None:
                source_properties["pbrSet"] = pbr_source
                source_properties["pbrSourceDocument"] = pbr_source_path.removeprefix("benchmark-civic/")
            material_document = {
                "schema": MATERIAL_SCHEMA,
                "id": material_id,
                "baseColor": base_color,
                "metallic": float(source_material.get("metallic", 0.0)),
                "roughness": max(0.01, float(source_material.get("roughness", 1.0))),
                "transmission": float(source_material.get("transmission", 0.0)),
                "refractiveIndex": float(source_material.get("ior", 1.5)),
                "emissionColor": emission.get("color", [0.0, 0.0, 0.0]),
                "emissionIntensity": float(emission.get("intensity", 0.0)),
                **texture_fields,
                "sourceProperties": source_properties,
            }
            payload = canonical_json(material_document)
            record = write_file(output, f"resources/materials/{sha256(payload)[:24]}.json", payload)
            material_records[material_id] = {"id": material_id, **record}

        # Preserve source camera and lighting records in normalized scene-level
        # documents. Positions, intensities and source color encodings are not
        # guessed or silently rescaled during import.
        camera_entries: list[dict[str, Any]] = []
        seen_camera_ids: set[str] = set()
        for relative in links.get("cameraDocuments", []):
            relative = safe_relative(relative)
            document_path = f"benchmark-civic/{relative}"
            document = read_json(document_path)
            for index, camera in enumerate(document.get("cameras", [])):
                if not isinstance(camera, dict):
                    raise ValueError(f"invalid camera in {document_path}")
                value = dict(camera)
                source_id = str(value.get("id", f"camera-{index:03d}"))
                value["id"] = source_id if source_id not in seen_camera_ids else f"{Path(relative).stem}:{source_id}"
                if value["id"] in seen_camera_ids:
                    raise ValueError(f"camera ID collision remains after normalization: {value['id']}")
                seen_camera_ids.add(value["id"])
                value["sourceDocument"] = relative
                # V17 camera presets store the horizontal field of view.
                # Preserve the axis in V18 so each backend can adapt projection
                # math for its output aspect without changing the authored view.
                value.setdefault("fovAxis", "horizontal")
                if value["id"] in PREVIEW_CAMERAS:
                    value["preview"] = True
                camera_entries.append(value)
        if "overview" in seen_camera_ids or not PREVIEW_CAMERAS.issubset(seen_camera_ids):
            raise ValueError("the civic preview camera set has changed")
        # Keep the 45 authored views separate from the application's opening shot.
        opening = {"id": "overview", "name": "Parvis · les deux géodes",
                   "position": [0, 15.5, 94], "target": [0, 6, 0],
                   "fovDegrees": 50, "fovAxis": "vertical", "preview": True}
        camera_document = {"schema": "warp.camera-set/1", "sceneRevision": "V17.653",
                           "openingView": opening, "cameras": camera_entries}
        camera_bytes = canonical_json(camera_document)
        camera_record = write_file(output, "cameras.json", camera_bytes)

        lighting_entries: list[dict[str, Any]] = []
        environment_defaults: dict[str, Any] = {}
        for relative in links.get("lightingDocuments", []):
            relative = safe_relative(relative)
            document_path = f"benchmark-civic/{relative}"
            document = read_json(document_path)
            for field in ("hour", "sun", "ambient"):
                if field in document and field not in environment_defaults:
                    environment_defaults[field] = document[field]
            for index, light in enumerate(document.get("lights", [])):
                if not isinstance(light, dict):
                    raise ValueError(f"invalid light in {document_path}")
                value = dict(light)
                value["sourceDocument"] = relative
                value["sourceIndex"] = index
                if not value.get("id"):
                    value["id"] = f"{Path(relative).stem}.light.{index:03d}"
                lighting_entries.append(value)
        lighting_document = {
            "schema": "warp.scene-lighting/1",
            "sceneRevision": "V17.653",
            "colorEncoding": "source-values-preserved",
            "defaults": environment_defaults,
            "lights": lighting_entries,
        }
        lighting_bytes = canonical_json(lighting_document)
        lighting_record = write_file(output, "lighting.json", lighting_bytes)
        scene["extensions"].extend([
            {"id": "warp.camera-set-ref", "version": "1.0", "dependencies": [],
             "data": {"uri": "cameras.json", "count": len(camera_entries)}},
            {"id": "warp.scene-lighting-ref", "version": "1.0", "dependencies": [],
             "data": {"uri": "lighting.json", "count": len(lighting_entries)}},
        ])

        scene_bytes = canonical_json(scene)
        scene_record = write_file(output, "scene.json", scene_bytes)
        archive_hash = sha256(archive.read_bytes())
        pack = {
            "schema": PACK_SCHEMA,
            "packId": f"{scene_id}-{scene_version}",
            "sceneId": scene_id,
            "sceneVersion": scene_version,
            "sceneRevision": "V17.653",
            "sourceArchiveSha256": archive_hash,
            "scene": {"uri": scene_record["uri"], "sha256": scene_record["sha256"]},
            "resources": {
                "meshes": sorted(mesh_records.values(), key=lambda value: value["id"]),
                "materials": sorted(material_records.values(), key=lambda value: value["id"]),
                "textures": sorted(texture_records.values(), key=lambda value: value["id"]),
            },
            "documents": {
                "cameras": {"uri": camera_record["uri"], "sha256": camera_record["sha256"]},
                "lighting": {"uri": lighting_record["uri"], "sha256": lighting_record["sha256"]},
            },
            "counts": {
                "assets": len(scene.get("assets", [])),
                "instances": len(scene.get("instances", [])),
                "legacyMeshReferences": len(old_mesh_refs),
                "uniqueMeshes": len(mesh_records),
                "meshVertices": mesh_stats["vertices"],
                "meshTriangles": mesh_stats["triangles"],
                "materials": len(material_records),
                "textures": len(texture_records),
                "cameras": len(camera_entries),
                "lights": len(lighting_entries),
            },
            "provenance": {"sourceScene": SOURCE_SCENE, "olympicPoolDepthMeters": 3.0,
                           "legacyMeshToResource": dict(sorted(new_mesh_ids.items()))},
        }
        pack_bytes = canonical_json(pack)
        write_file(output, "scene-resources.json", pack_bytes)

        # Re-read emitted data and check that every placement resolves to a
        # declared resource; this is import integrity validation, not a build.
        emitted_scene = json.loads((output / "scene.json").read_text(encoding="utf-8"))
        mesh_ids = {record["id"] for record in pack["resources"]["meshes"]}
        material_ids = {record["id"] for record in pack["resources"]["materials"]}
        texture_ids = {record["id"] for record in pack["resources"]["textures"]}
        scene_material_ids = set()
        for asset in emitted_scene["assets"]:
            for part in asset["parts"]:
                if part["mesh"] not in mesh_ids:
                    raise ValueError(f"emitted part {asset['id']}/{part['id']} has unresolved mesh")
            scene_material_ids.update(asset.get("materials", {}).values())
        for instance in emitted_scene["instances"]:
            scene_material_ids.update(instance.get("materialOverrides", {}).values())
        if scene_material_ids != material_ids:
            raise ValueError(f"material set mismatch: placements={len(scene_material_ids)}, pack={len(material_ids)}")
        for material_record in pack["resources"]["materials"]:
            material = json.loads((output / material_record["uri"]).read_text(encoding="utf-8"))
            for key in ("baseColorTexture", "normalTexture", "metallicRoughnessTexture", "emissionTexture"):
                texture_id = material.get(key, "")
                if texture_id and texture_id not in texture_ids:
                    raise ValueError(f"material {material['id']} has unresolved texture {texture_id}")
        for record in [*pack["resources"]["meshes"], *pack["resources"]["materials"],
                       *pack["resources"]["textures"], pack["scene"], *pack["documents"].values()]:
            data = (output / record["uri"]).read_bytes()
            if sha256(data) != record["sha256"]:
                raise ValueError(f"SHA-256 mismatch after writing {record['uri']}")
        return pack


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path, help="input V17.653 scene package ZIP")
    parser.add_argument("output", type=Path, help="destination neutral scene directory")
    parser.add_argument("--scene-id", default=SCENE_ID, help="independent scene identity")
    parser.add_argument("--scene-version", default=SCENE_VERSION, help="independent scene revision")
    parser.add_argument("--force", action="store_true", help="replace existing destination directory")
    args = parser.parse_args()
    try:
        summary = convert(args.archive, args.output, args.force, args.scene_id, args.scene_version)
    except Exception as error:  # noqa: BLE001 - command-line diagnostic boundary
        print(f"scene import failed: {error}", file=sys.stderr)
        return 2
    print(json.dumps({"output": str(args.output), "counts": summary["counts"],
                      "sceneRevision": summary["sceneRevision"], "schema": summary["schema"]},
                     ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

