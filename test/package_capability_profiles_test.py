"""Host-only package admission against source-backed Watch and X4 inventories."""
import copy
import hashlib
import json
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from installed_package_plan import plan

FIXTURES = ROOT / "test/fixtures/package_capability_profiles"
PROFILE_NAMES = ("watch", "x4")


def load(name):
    return json.loads((FIXTURES / (name + ".json")).read_text())


def resolve(app, profile):
    # native means capabilities already available to this planning operation;
    # it does not imply these drivers are compiled into device firmware.
    return plan([app], [app["id"]], [app["id"]], native=profile["capabilities"])


def variant(profile, required, mode):
    result = copy.deepcopy(profile)
    if mode == "missing":
        result["capabilities"] = [c for c in result["capabilities"]
                                  if c["capability"] != required["capability"]]
    elif mode == "wrong_api":
        for c in result["capabilities"]:
            if c["capability"] == required["capability"]:
                c["api"] = required["api"] + 1
    return result


class PackageCapabilityProfilesTests(unittest.TestCase):
    def setUp(self):
        self.app = load("app")
        self.profiles = [load(name) for name in PROFILE_NAMES]
        self.required, = self.app["requires"]

    def test_inventories_match_checked_in_provider_sources(self):
        self.assertEqual(len({p["device_label"] for p in self.profiles}), 2)
        for profile in self.profiles:
            with self.subTest(profile=profile["device_label"]):
                capabilities = set()
                self.assertTrue(profile["sources"])
                for ref in profile["sources"]:
                    raw = (ROOT / ref["path"]).read_bytes()
                    self.assertEqual(hashlib.sha256(raw).hexdigest(), ref["sha256"])
                    source = json.loads(raw)
                    if "entry" in ref:
                        source = json.loads(source["baseline"][ref["entry"]]["text"])
                    self.assertEqual(source["type"], "driver")
                    for cap in source["provides"]:
                        capabilities.add((cap["capability"], cap["api"]))
                expected = [{"capability": n, "api": a} for n, a in sorted(capabilities)]
                self.assertEqual(profile["capabilities"], expected)
                self.assertIn(self.required, expected)
        self.assertNotEqual(self.profiles[0]["capabilities"], self.profiles[1]["capabilities"])

    def test_same_canonical_app_is_admitted_on_both_profiles(self):
        results = []
        for profile in self.profiles:
            with self.subTest(profile=profile["device_label"]):
                result = resolve(self.app, profile)
                self.assertEqual(result["activation_order"], [self.app["id"]])
                self.assertEqual(result["bootstrap_internal"], [self.app["id"]])
                self.assertEqual(len(result["files"]), 1)
                self.assertEqual(result["files"][0]["sha256"], self.app["files"][0]["sha256"])
                self.assertTrue(result["requires_native_admission"])
                results.append(result)
        self.assertEqual(results[0], results[1])

    def test_missing_required_capability_is_refused_on_both_profiles(self):
        for profile in self.profiles:
            with self.subTest(profile=profile["device_label"]):
                missing = variant(profile, self.required, "missing")
                with self.assertRaisesRegex(ValueError, "missing or ambiguous dependency"):
                    resolve(self.app, missing)

    def test_wrong_api_is_refused_on_both_profiles(self):
        for profile in self.profiles:
            with self.subTest(profile=profile["device_label"]):
                wrong = variant(profile, self.required, "wrong_api")
                self.assertNotIn(self.required, wrong["capabilities"])
                with self.assertRaisesRegex(ValueError, "missing or ambiguous dependency"):
                    resolve(self.app, wrong)

    def test_device_label_cannot_change_admission_or_refusal(self):
        for profile in self.profiles:
            for mode in ("present", "missing", "wrong_api"):
                original = variant(profile, self.required, mode)
                for label in ("unknown-device", self.profiles[0]["device_label"],
                              self.profiles[1]["device_label"]):
                    with self.subTest(profile=profile["device_label"], mode=mode, label=label):
                        renamed = copy.deepcopy(original)
                        renamed["device_label"] = label
                        self.assertEqual(original["capabilities"], renamed["capabilities"])
                        if mode == "present":
                            self.assertEqual(resolve(self.app, original), resolve(self.app, renamed))
                        else:
                            with self.assertRaisesRegex(ValueError, "missing or ambiguous dependency"):
                                resolve(self.app, renamed)

    def test_unrelated_capabilities_do_not_change_either_outcome(self):
        # Each actual inventory has an unrelated capability. Removing and adding
        # it must preserve both success and required-capability/API failures.
        for profile in self.profiles:
            unrelated = next(c for c in profile["capabilities"]
                             if c["capability"] != self.required["capability"])
            for mode in ("present", "missing", "wrong_api"):
                with self.subTest(profile=profile["device_label"], mode=mode):
                    with_extra = variant(profile, self.required, mode)
                    without_extra = copy.deepcopy(with_extra)
                    without_extra["capabilities"].remove(unrelated)
                    restored = copy.deepcopy(without_extra)
                    restored["capabilities"].append(copy.deepcopy(unrelated))
                    if mode == "present":
                        expected = resolve(self.app, with_extra)
                        self.assertEqual(expected, resolve(self.app, without_extra))
                        self.assertEqual(expected, resolve(self.app, restored))
                    else:
                        for candidate in (with_extra, without_extra, restored):
                            with self.assertRaisesRegex(ValueError, "missing or ambiguous dependency"):
                                resolve(self.app, candidate)

    def test_planning_does_not_mutate_app_or_profiles(self):
        before = copy.deepcopy((self.app, self.profiles))
        for profile in self.profiles:
            resolve(self.app, profile)
        self.assertEqual((self.app, self.profiles), before)


if __name__ == "__main__":
    unittest.main()
