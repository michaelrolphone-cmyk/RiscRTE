#!/usr/bin/env python3
"""Host-only receipt fixtures: no installed-device or release qualification."""
import copy
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import provision_profile as p
from app_elf_inventory_comparison import compare


class Comparison(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.devices = ["watch_s3", "waveshare_amoled", "x4"]
        self.aliases = dict(zip(self.devices, ["watch/app.elf", "amoled/app.elf", "paper/app.elf"]))
        self.receipts = {}
        self.records = {}
        for device in self.devices:
            record = {"schema": "riscrte.provisioning-inventory", "schema_version": 2,
                      "runtime_target": device + "-fixture", "layout": "host-fixture",
                      "image": {"url": "https://example.test/" + device + "/image.bin",
                                "bytes": 100, "sha256": p.sha(device.encode())},
                      "files": [{"path": self.aliases[device], "bytes": 8,
                                 "sha256": p.sha(b"same-app")}]}
            self.records[device] = record
            self.save(device)
        self.receipts["badge"] = {"status": "unsupported",
                                  "reason": "Fixture declares no common ABI; not hardware qualification"}

    def save(self, device):
        path = self.root / (device + ".json")
        raw = p.encode(self.records[device])
        path.write_bytes(raw)
        self.receipts[device] = {"inventory": str(path), "sha256": p.sha(raw),
                                 "evidence_kind": "offline_fixture"}

    def report(self):
        return compare("calculator", self.aliases, self.devices, self.receipts)

    def test_same_app_distinct_paths_full_evidence(self):
        r = self.report()
        self.assertTrue(r["valid"], r)
        self.assertEqual(r["common_sha256"], p.sha(b"same-app"))
        self.assertEqual(r["scope"], "host-only")
        self.assertFalse(r["installed_device_verified"])
        self.assertEqual({x["device"] for x in r["targets"]}, set(self.devices) | {"badge"})
        for row in r["targets"]:
            self.assertEqual(row["app"], "calculator")
            if row["device"] == "badge":
                self.assertEqual(row["status"], "unsupported")
                continue
            self.assertEqual(row["alias"], self.aliases[row["device"]])
            self.assertEqual(row["app_sha256"], p.sha(b"same-app"))
            self.assertEqual(row["runtime_target"], row["device"] + "-fixture")
            self.assertEqual(row["inventory"]["sha256"], self.receipts[row["device"]]["sha256"])
            self.assertEqual(row["image"], self.records[row["device"]]["image"])
            self.assertEqual(row["evidence_kind"], "offline_fixture")

    def test_changed_digest(self):
        self.records["x4"]["files"][0]["sha256"] = p.sha(b"changed!")
        self.save("x4")
        r = self.report()
        self.assertFalse(r["valid"])
        self.assertIn("changed_digest", [x["code"] for x in r["errors"]])

    def test_duplicate_alias(self):
        self.aliases["x4"] = self.aliases["watch_s3"]
        self.records["x4"]["files"][0]["path"] = self.aliases["x4"]
        self.save("x4")
        r = self.report()
        self.assertFalse(r["valid"])
        self.assertIn("duplicate_alias", [x["code"] for x in r["errors"]])

    def test_missing_required_receipt_and_alias(self):
        del self.receipts["x4"]
        r = self.report()
        self.assertFalse(r["valid"])
        self.assertIn("missing_required_device", [x["code"] for x in r["errors"]])
        self.save("x4")
        del self.aliases["x4"]
        self.assertFalse(self.report()["valid"])

    def test_missing_file_and_selected_app(self):
        Path(self.receipts["x4"]["inventory"]).unlink()
        self.assertFalse(self.report()["valid"])
        self.records["x4"]["files"][0]["path"] = "other.elf"
        self.save("x4")
        self.assertFalse(self.report()["valid"])

    def test_receipt_pin_and_duplicate_inventory_path(self):
        Path(self.receipts["x4"]["inventory"]).write_text("{}")
        self.assertFalse(self.report()["valid"])
        self.records["x4"]["files"].append(copy.deepcopy(self.records["x4"]["files"][0]))
        self.save("x4")
        self.assertFalse(self.report()["valid"])

    def test_extra_target_and_missing_badge(self):
        del self.receipts["badge"]
        self.records["extra"] = copy.deepcopy(self.records["x4"])
        self.records["extra"]["files"][0]["path"] = "extra/app.elf"
        self.aliases["extra"] = "extra/app.elf"
        self.save("extra")
        r = self.report()
        self.assertTrue(r["valid"])
        rows = {x["device"]: x for x in r["targets"]}
        self.assertEqual(rows["badge"]["status"], "missing")
        self.assertEqual(rows["extra"]["app_sha256"], p.sha(b"same-app"))

    def test_no_installation_claim_and_required_badge(self):
        self.receipts["x4"]["evidence_kind"] = "installed_device"
        self.assertFalse(self.report()["valid"])
        self.receipts["x4"]["evidence_kind"] = "offline_fixture"
        self.devices.append("badge")
        self.assertFalse(self.report()["valid"])

    def test_cli(self):
        manifest = {"app": "calculator", "aliases": self.aliases,
                    "expected_devices": self.devices, "receipts": copy.deepcopy(self.receipts)}
        for entry in manifest["receipts"].values():
            if "inventory" in entry:
                entry["inventory"] = Path(entry["inventory"]).name
        path = self.root / "manifest.json"
        path.write_bytes(p.encode(manifest))
        script = Path(__file__).resolve().parents[1] / "scripts/app_elf_inventory_comparison.py"
        result = subprocess.run([sys.executable, str(script), str(path)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(json.loads(result.stdout)["valid"])
        self.records["x4"]["files"][0]["sha256"] = p.sha(b"different")
        self.save("x4")
        manifest["receipts"]["x4"]["sha256"] = self.receipts["x4"]["sha256"]
        path.write_bytes(p.encode(manifest))
        result = subprocess.run([sys.executable, str(script), str(path)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 1)
        self.assertFalse(json.loads(result.stdout)["valid"])


if __name__ == "__main__":
    unittest.main()
