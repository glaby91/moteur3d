#!/usr/bin/env python3
"""Merge the kinetic sculpture overlay into a NEW WARP 18 object scene directory."""
import argparse
import copy
import hashlib
import json
import os
from pathlib import Path
import shutil
import tempfile

SCRIPT = "warp.scene-script"
ART = "warp.articulation"
RIGID = "warp.rigid-body"
SCENE_SCHEMA = "warp.object-scene/1"
PACK_SCHEMA = "warp.resource-pack/1"

def read(path):
    return json.loads(path.read_text(encoding="utf-8"))

def write(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, separators=(",", ":"))+"\n", encoding="utf-8")

def index(records, name):
    result = {}
    for item in records:
        ident = item.get("id")
        if not isinstance(ident, str) or not ident or ident in result:
            raise ValueError(f"{name} : identifiant vide ou dupliqué {ident!r}")
        result[ident] = item
    return result

def safe_file(root, uri):
    if not isinstance(uri, str) or not uri:
        raise ValueError("URI de ressource invalide")
    path = (root / uri).resolve()
    if not path.is_relative_to(root.resolve()) or not path.is_file():
        raise ValueError(f"Ressource hors dossier ou absente {uri}")
    return path

def extensions(items, ident):
    return [e for e in items if e.get("id") == ident and e.get("version") == "1.0"]

def legacy_actors(scene):
    assets = index(scene["assets"], "assets")
    result = []
    for inst in scene["instances"]:
        asset = assets.get(inst["asset"], {})
        for ext in extensions(asset.get("extensions", []), ART):
            for joint in ext.get("data", {}).get("joints", []):
                if joint.get("type") == "prismatic":
                    actor = dict(joint)
                    actor.update(type="prismatic", instance=inst["id"], part=joint.get("partId", ""))
                    result.append(actor)
        for ext in extensions(inst.get("extensions", []), RIGID):
            actor = dict(ext.get("data", {}))
            actor.update(type="rigid", instance=inst["id"])
            result.append(actor)
    return result

def actor_key(a):
    typ, inst = a.get("type"), a.get("instance")
    if typ not in ("rotation", "prismatic", "rigid") or not isinstance(inst, str) or not inst:
        raise ValueError(f"Objet physique invalide {a!r}")
    part = a.get("part", "") if typ == "prismatic" else ""
    if typ == "prismatic" and not part:
        raise ValueError(f"Pièce manquante pour {inst}")
    return typ, inst, part

def merge(scene_dir, overlay, output, allow_other_scene=False):
    scene_dir, overlay, output = (p.resolve() for p in (scene_dir, overlay, output))
    if output.exists():
        raise ValueError("La destination existe déjà. Choisir un nouveau dossier.")
    if output.is_relative_to(scene_dir) or output.is_relative_to(overlay):
        raise ValueError("La destination doit être hors des dossiers sources.")
    scene = read(scene_dir/"scene.json")
    pack = read(scene_dir/"scene-resources.json")
    extra = read(overlay/"scene.json")
    extra_pack = read(overlay/"scene-resources.json")
    if scene.get("schema") != SCENE_SCHEMA or extra.get("schema") != SCENE_SCHEMA:
        raise ValueError("Schéma de scène incompatible")
    if pack.get("schema") != PACK_SCHEMA or extra_pack.get("schema") != PACK_SCHEMA:
        raise ValueError("Schéma des ressources incompatible")
    if scene.get("sceneId") != "civic-main" and not allow_other_scene:
        raise ValueError("La scène doit porter l’identifiant civic-main")
    if not scene.get("revision") or pack.get("sceneRevision") != scene["revision"]:
        raise ValueError("Révision de scène incohérente avec le manifeste")
    def verified_record(record, expected=None):
        path = safe_file(scene_dir, record.get("uri"))
        if expected and record.get("uri") != expected:
            raise ValueError(f"Référence de document inattendue {expected}")
        if record.get("sha256") != hashlib.sha256(path.read_bytes()).hexdigest():
            raise ValueError(f"Empreinte invalide {record.get('uri')}")
        return path
    verified_record(pack["scene"], "scene.json")
    documents = []
    for name, record in pack.get("documents", {}).items():
        path = verified_record(record, name + ".json")
        document = read(path)
        if document.get("sceneRevision") != scene["revision"]:
            raise ValueError(f"Révision du document incohérente {name}")
        documents.append((record, document))
    if not all(name in pack.get("documents", {}) for name in ("cameras", "lighting")):
        raise ValueError("Les documents cameras et lighting sont requis")
    for key in ("assets", "instances"):
        present = index(scene[key], key)
        incoming = index(extra[key], key)
        overlap = present.keys() & incoming.keys()
        if overlap:
            raise ValueError(f"Conflit {key} {sorted(overlap)}")
    ext = extensions(scene.get("extensions", []), SCRIPT)
    extra_ext = extensions(extra.get("extensions", []), SCRIPT)
    if len(ext) > 1 or len(extra_ext) != 1:
        raise ValueError("Extension de script absente ou dupliquée")
    if not ext:
        target = {"id": SCRIPT, "version": "1.0", "requires": [], "data": {}}
        scene.setdefault("extensions", []).append(target)
    else:
        target = ext[0]
    data = target.setdefault("data", {})
    if "actors" in data and data.get("rotationTracks"):
        raise ValueError("Registres physiques incompatibles dans la scène source")
    if "actors" not in data:
        data["actors"] = legacy_actors(scene)
        for track in data.pop("rotationTracks", []):
            actor = dict(track); actor["type"] = "rotation"
            data["actors"].append(actor)
    incoming_data = extra_ext[0]["data"]
    incoming_actors = incoming_data.get("actors", [])
    all_actors = data["actors"] + incoming_actors
    if len(all_actors) > 4096:
        raise ValueError("Le registre dépasse 4096 objets")
    keys = [actor_key(a) for a in all_actors]
    if len(set(keys)) != len(keys):
        raise ValueError("Objet physique déclaré plusieurs fois")
    transform_owners = [inst for typ, inst, part in keys if typ in ("rotation", "rigid")]
    if len(set(transform_owners)) != len(transform_owners):
        raise ValueError("Plusieurs objets physiques pilotent la même transformation")
    data["actors"] = all_actors
    if incoming_data.get("rules"):
        data.setdefault("rules", []).extend(incoming_data["rules"])
    for key in ("assets", "instances"):
        scene[key].extend(copy.deepcopy(extra[key]))
    instances = index(scene["instances"], "instances")
    for typ, inst, part in keys:
        if inst not in instances:
            raise ValueError(f"Objet physique absent {inst}")
    # Copy only the referenced resources. Existing identifiers and paths are protected.
    pending = []
    for kind in ("meshes", "materials", "textures"):
        existing = index(pack["resources"][kind], kind)
        incoming = index(extra_pack["resources"][kind], kind)
        if existing.keys() & incoming.keys():
            raise ValueError(f"Conflit de ressources {kind}")
        for rec in incoming.values():
            source = safe_file(overlay, rec["uri"])
            digest = hashlib.sha256(source.read_bytes()).hexdigest()
            if rec.get("sha256") != digest:
                raise ValueError(f"SHA-256 incorrect {rec['uri']}")
            rel = Path("kinetic-sculptures-v1") / rec["uri"]
            if rel.is_absolute() or ".." in rel.parts:
                raise ValueError(f"Chemin invalide {rel}")
            updated = dict(rec); updated["uri"] = rel.as_posix()
            pack["resources"][kind].append(updated)
            pending.append((source, rel))
    old_revision = scene.get("revision", "")
    scene["revision"] = old_revision + "+kinetic.1"
    output.parent.mkdir(parents=True, exist_ok=True)
    temp = Path(tempfile.mkdtemp(prefix=output.name+".tmp-", dir=output.parent))
    try:
        shutil.copytree(scene_dir, temp, dirs_exist_ok=True)
        for source, rel in pending:
            dest = temp/rel
            if dest.exists():
                raise ValueError(f"Fichier déjà présent {rel}")
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, dest)
        write(temp/"scene.json", scene)
        pack["sceneRevision"] = scene["revision"]
        pack["scene"]["sha256"] = hashlib.sha256((temp/"scene.json").read_bytes()).hexdigest()
        for record, document in documents:
            document["sceneRevision"] = scene["revision"]
            path = temp/record["uri"]
            write(path, document)
            record["sha256"] = hashlib.sha256(path.read_bytes()).hexdigest()
        write(temp/"scene-resources.json", pack)
        write(temp/"kinetic-overlay.json", {
            "schema": "warp.kinetic-overlay/1", "sourceRevision": old_revision,
            "revision": scene["revision"], "sculptures": 3,
            "note": "Vérifier les emplacements dans cette révision de la scène."
        })
        os.rename(temp, output)
    finally:
        if temp.exists():
            shutil.rmtree(temp)
    return len(incoming_actors)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scene-dir", required=True, type=Path)
    parser.add_argument("--overlay", type=Path, default=Path(__file__).resolve().parents[1]/"warp18")
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--allow-other-scene", action="store_true", help="Pour les scènes de test")
    args = parser.parse_args()
    try:
        count = merge(args.scene_dir, args.overlay, args.output, args.allow_other_scene)
    except (ValueError, KeyError, OSError, TypeError) as error:
        parser.exit(1, f"Erreur · {error}\n")
    print(f"Scène créée dans {args.output} · {count} objets physiques ajoutés")

if __name__ == "__main__":
    main()
