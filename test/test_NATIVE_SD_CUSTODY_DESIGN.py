"""Guard the documented custody evidence boundary, not implementation readiness.

Run from any directory with python3 test/test_NATIVE_SD_CUSTODY_DESIGN.py.
Passing these documentation checks does not qualify software or hardware.
"""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]
DOCS = ROOT / "experimental/native_replica/evidence/native-custody"


def normalized(text):
    return " ".join(text.split())


class CustodyEvidenceBoundary(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.design = (DOCS / "NATIVE_SD_CUSTODY_DESIGN.md").read_text(encoding="utf-8")
        cls.plan = (DOCS / "NATIVE_SD_CUSTODY_TEST_PLAN.md").read_text(encoding="utf-8")

    def test_isolated_test_does_not_complete_later_increments(self):
        section = self.design.split("## 7. Implementation increments after approval", 1)[1]
        self.assertIn(
            "A passing isolated state-machine test does not complete increments 2–4.",
            normalized(section),
        )

    def test_increment_four_keeps_admission_and_separate_authorization(self):
        section = self.design.split("## 7. Implementation increments after approval", 1)[1]
        rows = dict(re.findall(r"(?ms)^([1-4])\. (.*?)(?=^[1-4]\. |\n\n|\Z)", section))
        self.assertEqual(set(rows), {"1", "2", "3", "4"})
        self.assertIn("No production binding", normalized(rows["1"]))
        self.assertIn("provider begin-time handle exclusion", normalized(rows["2"]))
        self.assertIn("typed native-session integration", normalized(rows["3"]))
        self.assertIn(
            "Total native/core/provider/worker/heap/stack admission and target compilation, "
            "then separately authorized hardware qualification and product activation.",
            normalized(rows["4"]),
        )

    def test_plan_is_not_an_implementation_or_activation_report(self):
        preamble = normalized(self.plan.split("## 1.", 1)[0])
        self.assertIn(
            "This is a test specification and proof argument, not a report that the proposed "
            "adapter exists or has passed these tests.",
            preamble,
        )
        self.assertIn("No implementation or activation is included.", preamble)

    def test_software_evidence_does_not_qualify_physical_properties(self):
        boundary = normalized(self.plan.split("## 7. Evidence boundary", 1)[1])
        self.assertIn("Genuinely physical qualification still includes:", boundary)
        self.assertIn("SD controller/card durability after power loss, flush and checked close.", boundary)
        self.assertIn(
            "A CID, geometry match, READY result or passing sector-model test alone proves none "
            "of those physical properties.",
            boundary,
        )


if __name__ == "__main__":
    unittest.main()
