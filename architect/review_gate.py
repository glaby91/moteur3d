"""Architect 001: synthetic workflow gate, not a regulatory rules engine."""
from dataclasses import dataclass
from enum import Enum
import unittest


class Result(str, Enum):
    PASS = "pass"
    FAIL = "fail"
    UNKNOWN = "unknown"
    NOT_APPLICABLE = "not_applicable"


@dataclass(frozen=True)
class Evidence:
    revision: str
    reference: str
    result: Result


def review_gate(revision, required, evidence):
    """Assess explicit requirements for one revision; never certify a permit.

    The caller must supply a professionally reviewed applicable checklist.
    NOT_APPLICABLE requires a reference documenting the exclusion.
    No renderer or graphical-library dependency.
    """
    required = tuple(required)
    if not revision or not required or len(set(required)) != len(required):
        raise ValueError("A nonempty revision and unique checklist are required")
    blocked = {}
    for key in required:
        item = evidence.get(key)
        if item is None:
            blocked[key] = "missing"
        elif item.revision != revision:
            blocked[key] = "stale"
        elif not item.reference.strip():
            blocked[key] = "unreferenced"
        elif item.result not in (Result.PASS, Result.NOT_APPLICABLE):
            blocked[key] = "failed_or_unknown"
    return {"status": "draft" if blocked else "ready_for_human_review",
            "blocked": blocked}


class GateTests(unittest.TestCase):
    def test_complete(self):
        self.assertEqual(review_gate("r1", ["plan"], {
            "plan": Evidence("r1", "fixture", Result.PASS)
        })["status"], "ready_for_human_review")

    def test_stale(self):
        self.assertEqual(review_gate("r2", ["plan"], {
            "plan": Evidence("r1", "fixture", Result.PASS)
        })["blocked"], {"plan": "stale"})

    def test_missing_and_unknown(self):
        self.assertEqual(review_gate("r1", ["plan", "plu"], {
            "plu": Evidence("r1", "fixture", Result.UNKNOWN)
        })["blocked"], {"plan": "missing", "plu": "failed_or_unknown"})

    def test_unreferenced_waiver(self):
        self.assertEqual(review_gate("r1", ["piece"], {
            "piece": Evidence("r1", "", Result.NOT_APPLICABLE)
        })["blocked"], {"piece": "unreferenced"})

    def test_failed(self):
        self.assertEqual(review_gate("r1", ["plu"], {
            "plu": Evidence("r1", "fixture", Result.FAIL)
        })["status"], "draft")

    def test_empty_checklist(self):
        with self.assertRaises(ValueError):
            review_gate("r1", [], {})


if __name__ == "__main__":
    unittest.main()
