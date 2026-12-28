#!/usr/bin/env python3
"""Build a V18 reference playback bank from verified NRU038 EXR masters.

Bindings are explicit. Each entry supplies item_id (uint64), master (SHA256
asset ID), and mesh_from_master (16 column-major affine floats). The caller
must establish these bindings from the matching V18 scene export.
"""
import argparse
import json
import math
import os
from pathlib import Path
import struct
import tempfile


def extract(manifest_path, step):
    """Read verified native layers and sample them into reference surfels."""
    import hashlib
    import numpy as np
    import OpenEXR

    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    rows = []
    for tile in manifest["views"]:
        file = (manifest_path.parent / tile["file"]).resolve()
        if not file.is_relative_to(manifest_path.parent.resolve()):
            raise ValueError("unsafe tile path")
        with file.open("rb") as stream:
            if hashlib.file_digest(stream, "sha256").hexdigest() != tile["sha256"]:
                raise ValueError("tile checksum mismatch")
        with OpenEXR.File(str(file), separate_channels=True) as image:
            channels = {}
            for part in range(len(image.parts)):
                for name, channel in image.channels(part).items():
                    if name in channels:
                        raise ValueError("duplicate EXR channel")
                    channels[name] = channel.pixels.copy()

        def layer(names, components):
            result = []
            for component in components:
                hits = [v for k, v in channels.items() if any(
                    k == n + "." + component or k.endswith("." + n + "." + component)
                    for n in names)]
                if len(hits) != 1:
                    raise ValueError("missing or ambiguous EXR layer " + str(names))
                result.append(hits[0])
            return np.stack(result, axis=-1) if len(result) > 1 else result[0]

        def scalar(name):
            hits = [v for k, v in channels.items() if name in k.split(".")]
            if len(hits) != 1:
                raise ValueError("missing or ambiguous AOV " + name)
            return hits[0]

        alpha = layer(["Combined"], "A")
        pos = layer(["Position"], "XYZ")
        normal = layer(["Normal"], "XYZ")
        base = layer(["NRUBase"], "RGB")
        rough, metal = scalar("NRURough"), scalar("NRUMetal")
        direction = np.asarray(tile["view_axis"])
        axis = int(np.argmax(np.abs(direction)))
        valid = (alpha > .99) & np.isfinite(pos).all(axis=-1) & np.isfinite(normal).all(axis=-1)
        valid &= (np.linalg.norm(normal, axis=-1) > .5) & (np.argmax(np.abs(normal), axis=-1) == axis)
        valid &= np.isfinite(base).all(axis=-1) & np.isfinite(rough) & np.isfinite(metal)
        y, x = np.nonzero(valid)
        choose = ((x + tile["x"]) % step == step//2) & ((y + tile["y"]) % step == step//2)
        y, x = y[choose], x[choose]
        if not len(x):
            continue
        p, n = pos[y, x], normal[y, x]
        n = n / np.linalg.norm(n, axis=-1, keepdims=True)
        n = np.where((n @ direction < 0)[:, None], -n, n)
        pitch = step * float(tile["ortho_scale"]) / manifest["face_side"]
        radius = .84 * pitch / np.maximum(np.abs(n @ direction), .5)
        rows.append(np.column_stack((p, n, np.maximum(base[y, x], 0),
            np.clip(rough[y, x], 0, 1), np.clip(metal[y, x], 0, 1), radius)).astype("<f4"))
    if not rows:
        raise ValueError("master has no retained surface samples")
    return manifest, np.concatenate(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bank", type=Path, required=True, help="Extracted NRU038 masters")
    parser.add_argument("--bindings", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--step", type=int, choices=(1, 2, 4, 8, 16), default=8)
    args = parser.parse_args()

    entries = json.loads(args.bindings.read_text(encoding="utf-8"))
    if not isinstance(entries, list) or not entries:
        raise ValueError("bindings must be a nonempty list")
    manifests = {}
    for path in sorted(args.bank.rglob("manifest.json")):
        m = json.loads(path.read_text(encoding="utf-8"))
        if m.get("schema") != "NRU027-intrinsic-v1" or not m.get("complete"):
            continue
        key = m["asset"]
        if key in manifests:
            raise ValueError("duplicate master " + key)
        manifests[key] = path

    bindings = []
    ids = set()
    for entry in entries:
        item = int(entry["item_id"])
        master = entry["master"]
        matrix = [float(v) for v in entry["mesh_from_master"]]
        if not 0 <= item < 2**64 or item in ids or master not in manifests:
            raise ValueError("invalid or duplicate item/master binding")
        if len(matrix) != 16 or not all(math.isfinite(v) for v in matrix):
            raise ValueError("invalid matrix")
        if sum(abs(matrix[i]) for i in (3, 7, 11)) > 1e-5 or abs(matrix[15]-1) > 1e-5:
            raise ValueError("matrix must be affine, column-major")
        a, b, c = matrix[0:3], matrix[4:7], matrix[8:11]
        det = (a[0]*(b[1]*c[2]-b[2]*c[1]) - b[0]*(a[1]*c[2]-a[2]*c[1])
               + c[0]*(a[1]*b[2]-a[2]*b[1]))
        if abs(det) < 1e-12:
            raise ValueError("singular matrix")
        ids.add(item)
        bindings.append((item, master, matrix))

    keys = sorted({entry[1] for entry in bindings})
    indices = {key: i for i, key in enumerate(keys)}
    args.out.parent.mkdir(parents=True, exist_ok=True)
    temporary = None
    try:
        # Spool point data to disk, keeping only one extracted master in RAM.
        with tempfile.TemporaryFile(dir=args.out.parent) as spool:
            masters = []
            count = 0
            for key in keys:
                if len(key) != 64 or len(bytes.fromhex(key)) != 32:
                    raise ValueError("invalid SHA256 master identifier")
                manifest, rows = extract(manifests[key], args.step)
                if manifest["asset"] != key or rows.shape[1] != 12:
                    raise ValueError("invalid extracted master")
                if not __import__("numpy").isfinite(rows).all():
                    raise ValueError("nonfinite point data")
                masters.append((bytes.fromhex(key), count, len(rows)))
                spool.write(rows.astype("<f4", copy=False).tobytes())
                count += len(rows)
            if 24 + 48*len(masters) + 80*len(bindings) + 48*count > 2*1024**3:
                raise ValueError("reference bank exceeds the 2 GiB runtime limit")
            with tempfile.NamedTemporaryFile(dir=args.out.parent, delete=False) as out:
                temporary = Path(out.name)
                out.write(struct.pack("<8sIIQ", bytes.fromhex("574e525530333800"), len(masters), len(bindings), count))
                for key, first, n in masters:
                    out.write(struct.pack("<32sQQ", key, first, n))
                for item, key, matrix in bindings:
                    out.write(struct.pack("<QII16f", item, indices[key], 0, *matrix))
                spool.seek(0)
                import shutil
                shutil.copyfileobj(spool, out)
            os.replace(temporary, args.out)
            temporary = None
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
    print(f"{len(keys)} masters, {len(bindings)} bindings, {count} points -> {args.out}")


if __name__ == "__main__":
    main()
