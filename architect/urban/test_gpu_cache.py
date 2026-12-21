import json
from pathlib import Path
import tempfile
import unittest
import zipfile
from gpu_cache import UrbanCache, CARTO, GPU

ID = "a" * 32
PARTITION = "DU_12345"


class Source:
    def __init__(self):
        self.version = "2026-01-01"
        self.downloads = 0
        self.fail = False
        self.effective = "EN_VIGUEUR"
        self.empty = False
        self.truncated = False
        self.invalid_zip = False

    def get(self, url, params):
        if self.fail:
            raise OSError("offline")
        if url.startswith(CARTO):
            features = []
            if url.endswith("/document") and not self.empty:
                features = [{"properties": {"id": ID, "partition": PARTITION}}]
            return {"type": "FeatureCollection", "features": features,
                    "numberMatched": len(features) + int(self.truncated)}
        return [{"id": ID, "status": "document.production",
                 "legalStatus": "APPROVED", "effectiveStatus": self.effective,
                 "publicationDate": self.version, "updateDate": self.version}]

    def download(self, url, path):
        self.downloads += 1
        if self.invalid_zip:
            path.write_bytes(b"not a zip")
            return
        with zipfile.ZipFile(path, "w") as archive:
            archive.writestr("reglement.txt", self.version)


class Tests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.source = Source()
        self.cache = UrbanCache(self.tmp.name, self.source.get, self.source.download)

    def tearDown(self):
        self.tmp.cleanup()

    def lookup(self):
        return self.cache.lookup(2.4, 46.7)

    def test_reuse_and_update(self):
        first = self.lookup()["documents"][0]
        self.assertEqual(self.lookup()["documents"][0]["cache"], "hit")
        self.assertEqual(self.source.downloads, 1)
        self.source.version = "2026-02-01"
        new = self.lookup()["documents"][0]
        self.assertNotEqual(first["archive_sha256"], new["archive_sha256"])
        self.assertTrue(Path(first["archive_path"]).is_file())
        self.assertEqual(self.source.downloads, 2)

    def test_offline_never_fresh(self):
        self.lookup()
        self.source.fail = True
        with self.assertRaises(OSError):
            self.lookup()

    def test_effective_status(self):
        self.source.effective = "UNKNOWN"
        with self.assertRaises(ValueError):
            self.lookup()
        self.assertEqual(self.source.downloads, 0)

    def test_no_document(self):
        self.source.empty = True
        self.assertEqual(self.lookup()["state"], "no_document_review_required")
        self.assertEqual(self.source.downloads, 0)

    def test_metadata_only(self):
        result = self.cache.lookup(2.4, 46.7, metadata_only=True)
        self.assertTrue(result["metadata_only"])
        self.assertEqual(self.source.downloads, 0)

    def test_corrupted_cache(self):
        d = self.lookup()["documents"][0]
        Path(d["archive_path"]).write_bytes(b"bad")
        self.assertEqual(self.lookup()["documents"][0]["cache"], "miss")
        self.assertEqual(self.source.downloads, 2)

    def test_bad_zip_no_manifest(self):
        self.source.invalid_zip = True
        with self.assertRaises(zipfile.BadZipFile):
            self.lookup()
        self.assertFalse(list(Path(self.tmp.name).rglob("manifest.json")))
        self.assertFalse(list(Path(self.tmp.name).rglob("*.part")))

    def test_truncated_data(self):
        self.source.truncated = True
        with self.assertRaises(ValueError):
            self.lookup()

    def test_invalid_coords(self):
        with self.assertRaises(ValueError):
            self.cache.lookup(float("nan"), 48)


if __name__ == "__main__":
    unittest.main()
