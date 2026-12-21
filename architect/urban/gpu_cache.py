"""ARCH002 / Z Urban 001: server-side GPU document acquisition and cache.

Called when a project parcel/location is opened or changed, never by WARP.
A fresh official lookup is mandatory; failures must block regulatory review.
"""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import tempfile
from datetime import datetime, timezone
from urllib.parse import urlencode
from urllib.request import Request, urlopen
import zipfile

CARTO = "https://apicarto.ign.fr/api/gpu"
GPU = "https://www.geoportail-urbanisme.gouv.fr/api"
MAX_JSON = 32 * 1024 * 1024
MAX_ARCHIVE = 1024 * 1024 * 1024
MAX_EXPANDED = 4 * MAX_ARCHIVE


def canonical(obj):
    return json.dumps(obj, sort_keys=True, ensure_ascii=False,
                      separators=(",", ":"), allow_nan=False).encode("utf-8")


def sha(data):
    return hashlib.sha256(data).hexdigest()


def file_sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def request(url):
    return urlopen(Request(url, headers={"User-Agent": "Architect/0.0.2",
                                         "Accept-Encoding": "identity"}), timeout=60)


def get_json(url, params):
    with request(url + "?" + urlencode(params)) as response:
        data = response.read(MAX_JSON + 1)
    if len(data) > MAX_JSON:
        raise ValueError("JSON response too large")
    return json.loads(data)


def atomic_json(path, obj):
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temp = tempfile.mkstemp(dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(canonical(obj))
            f.flush()
            os.fsync(f.fileno())
        os.replace(temp, path)
    finally:
        if os.path.exists(temp):
            os.unlink(temp)


def download_zip(url, path):
    with request(url) as response, path.open("wb") as output:
        size = 0
        while chunk := response.read(1024 * 1024):
            size += len(chunk)
            if size > MAX_ARCHIVE:
                raise ValueError("Archive exceeds configured limit")
            output.write(chunk)
        output.flush()
        os.fsync(output.fileno())


def validate_zip(path):
    if path.stat().st_size > MAX_ARCHIVE:
        raise ValueError("Archive exceeds configured limit")
    with zipfile.ZipFile(path) as archive:
        entries = archive.infolist()
        if not entries or len(entries) > 50000:
            raise ValueError("Unexpected ZIP entry count")
        if sum(i.file_size for i in entries) > MAX_EXPANDED:
            raise ValueError("Expanded archive exceeds configured limit")
        if archive.testzip() is not None:
            raise ValueError("Archive CRC mismatch")
    # Archives remain unopened on disk: no extraction or execution of members.


def feature_collection(data):
    if not isinstance(data, dict) or data.get("type") != "FeatureCollection":
        raise ValueError("Expected Carto FeatureCollection")
    features = data.get("features")
    if not isinstance(features, list):
        raise ValueError("Missing features")
    for field in ("numberMatched", "totalFeatures"):
        if field in data and data[field] != len(features):
            raise ValueError("Incomplete or paginated Carto response")
    if any(not isinstance(f, dict) or not isinstance(f.get("properties"), dict)
           for f in features):
        raise ValueError("Malformed Carto feature")
    return features


class UrbanCache:
    def __init__(self, root, json_get=get_json, archive_get=download_zip):
        self.root = Path(root)
        self.json_get = json_get
        self.archive_get = archive_get

    def lookup(self, longitude, latitude, *, metadata_only=False):
        if not (math.isfinite(longitude) and math.isfinite(latitude)
                and -180 <= longitude <= 180 and -90 <= latitude <= 90):
            raise ValueError("Invalid EPSG:4326 coordinates")
        params = {"geom": canonical({"type": "Point",
                                      "coordinates": [longitude, latitude]}).decode()}
        maps = {}
        for layer in ("document", "zone-urba", "secteur-cc", "municipality"):
            data = self.json_get(CARTO + "/" + layer, params)
            feature_collection(data)
            maps[layer] = data
        docs = feature_collection(maps["document"])
        results = []
        seen = set()
        for feature in docs:
            props = feature["properties"]
            doc_id, partition = props.get("id"), props.get("partition")
            if not isinstance(doc_id, str) or not re.fullmatch(r"[a-f0-9]{32}", doc_id):
                raise ValueError("Unexpected official document ID")
            if not isinstance(partition, str) or not re.fullmatch(
                    r"(?:DU|PSMV)_[A-Za-z0-9_]{5,64}", partition):
                raise ValueError("Unexpected official partition")
            if doc_id in seen:
                continue
            seen.add(doc_id)
            records = self.json_get(GPU + "/document", {
                "partition": partition, "status": "document.production",
                "legalStatus": "APPROVED", "page": 0, "limit": 100})
            if not isinstance(records, list) or len(records) >= 100:
                raise ValueError("Incomplete or unexpected GPU document list")
            matches = [r for r in records if isinstance(r, dict)
                       and r.get("id") == doc_id]
            if len(matches) != 1:
                raise ValueError("Carto/GPU document mismatch; review blocked")
            meta = matches[0]
            if (meta.get("status") != "document.production"
                    or meta.get("legalStatus") != "APPROVED"
                    or meta.get("effectiveStatus") != "EN_VIGUEUR"
                    or not meta.get("publicationDate") or not meta.get("updateDate")):
                raise ValueError("Document applicability not established by GPU")
            descriptor = {"partition": partition, "document_id": doc_id,
                          "metadata": meta, "metadata_sha256": sha(canonical(meta))}
            if not metadata_only:
                descriptor.update(self.cache_archive(descriptor))
            results.append(descriptor)
        # API discovery never implies the absence of other rules or servitudes.
        # No location-specific responses or address history in the shared cache.
        return {"checked_at": datetime.now(timezone.utc).isoformat(),
                "state": "documents_found" if results else "no_document_review_required",
                "regulatory_state": "review_required",
                "metadata_only": metadata_only, "documents": results, "maps": maps}

    def cache_archive(self, descriptor):
        doc_id = descriptor["document_id"]
        version = descriptor["metadata_sha256"]
        folder = self.root / "documents" / doc_id / version
        folder.mkdir(parents=True, exist_ok=True)
        manifest = folder / "manifest.json"
        source = GPU + "/document/" + doc_id + "/download"
        if manifest.is_file():
            try:
                record = json.loads(manifest.read_text(encoding="utf-8"))
                digest = record["archive_sha256"]
                if not re.fullmatch(r"[a-f0-9]{64}", digest):
                    raise ValueError("Bad stored archive digest")
                blob = self.root / "archives" / (digest + ".zip")
                if (record.get("document_id") == doc_id
                        and record.get("metadata_sha256") == version
                        and blob.is_file() and file_sha(blob) == digest):
                    return {"archive_sha256": digest, "archive_path": str(blob),
                            "cache": "hit"}
            except (OSError, ValueError, KeyError, TypeError):
                pass
        blob_dir = self.root / "archives"
        blob_dir.mkdir(parents=True, exist_ok=True)
        fd, tmp = tempfile.mkstemp(dir=blob_dir, suffix=".part")
        os.close(fd)
        temp = Path(tmp)
        try:
            self.archive_get(source, temp)
            validate_zip(temp)
            digest = file_sha(temp)
            blob = blob_dir / (digest + ".zip")
            os.replace(temp, blob)
            atomic_json(manifest, {**descriptor, "source": source,
                                   "archive_sha256": digest,
                                   "cached_at": datetime.now(timezone.utc).isoformat()})
            return {"archive_sha256": digest, "archive_path": str(blob), "cache": "miss"}
        finally:
            temp.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lon", type=float, required=True)
    parser.add_argument("--lat", type=float, required=True)
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--metadata-only", action="store_true")
    parser.add_argument("--output", type=Path, required=True,
                        help="Private project snapshot, not shared cache")
    args = parser.parse_args()
    result = UrbanCache(args.cache).lookup(args.lon, args.lat,
                                          metadata_only=args.metadata_only)
    atomic_json(args.output, result)
    print(json.dumps({"state": result["state"], "regulatory_state": result["regulatory_state"],
                      "documents": [{k: d[k] for k in ("partition", "document_id")}
                                    for d in result["documents"]]}))


if __name__ == "__main__":
    main()
