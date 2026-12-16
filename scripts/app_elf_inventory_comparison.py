#!/usr/bin/env python3
"""Offline comparison of a named app in pinned provisioning image inventories."""
import argparse
import json
from pathlib import Path
import re
import sys
import provision_profile as p


def digest(value):
    if not isinstance(value, str) or not re.fullmatch(r"[0-9a-f]{64}", value):
        raise ValueError("invalid SHA-256")
    return value


def compare(app, aliases, expected_devices, receipts):
    """Return evidence and errors; no hardware or installed-device claims.

    receipts maps device to {inventory, sha256, evidence_kind}, or an explicit
    {status: unsupported|missing, reason}. Inventory SHA pins exact file bytes.
    aliases maps device to the selected app's relative path inside its image.
    """
    if not isinstance(app, str) or not app.strip():
        raise ValueError("named app required")
    if not isinstance(aliases, dict) or not isinstance(receipts, dict):
        raise ValueError("aliases and receipts must be objects")
    if not isinstance(expected_devices, list) or not expected_devices:
        raise ValueError("nonempty expected_devices required")
    if any(not isinstance(d, str) or not d for d in expected_devices):
        raise ValueError("invalid expected device")
    if len(set(expected_devices)) != len(expected_devices):
        raise ValueError("duplicate expected device")
    if any(not isinstance(d, str) or not d for d in set(aliases) | set(receipts)):
        raise ValueError("invalid device")
    report = {"schema": "riscrte.app-inventory-comparison", "schema_version": 1,
              "app": app, "scope": "host-only", "installed_device_verified": False,
              "targets": [], "errors": []}
    def error(device, code, detail):
        report["errors"].append({"device": device, "code": code, "detail": detail})
    seen = {}
    hashes = {}
    # Badge must remain explicit even when caller supplies no Badge receipt.
    for device in sorted(set(expected_devices) | set(aliases) | set(receipts) | {"badge"}):
        row = {"device": device, "app": app, "alias": aliases.get(device),
               "status": "missing", "evidence_kind": None,
               "runtime_target": None, "inventory": None, "image": None,
               "app_sha256": None}
        report["targets"].append(row)
        entry = receipts.get(device)
        if entry is None:
            row["reason"] = "no receipt supplied"
            if device in expected_devices or device in aliases:
                error(device, "missing_required_device", row["reason"])
            continue
        if not isinstance(entry, dict):
            error(device, "invalid_receipt", "receipt descriptor must be an object")
            row["status"] = "invalid"
            continue
        status = entry.get("status", "available")
        if status in ("missing", "unsupported"):
            row.update(status=status, reason=entry.get("reason", status))
            if device in expected_devices:
                error(device, "missing_required_device", row["reason"])
            continue
        try:
            if status != "available":
                raise ValueError("invalid receipt status")
            kind = entry.get("evidence_kind", "offline_inventory")
            if kind not in ("offline_fixture", "offline_inventory"):
                raise ValueError("only offline evidence supported; installation is not verified")
            row["evidence_kind"] = kind
            path = p.relative(aliases.get(device))
            row["alias"] = path
            if path in seen:
                error(device, "duplicate_alias", "alias also supplied for " + seen[path])
            else:
                seen[path] = device
            raw = p.read(Path(entry["inventory"]), 128 * 1024)
            actual = p.sha(raw)
            row["inventory"] = {"path": str(entry["inventory"]), "sha256": actual}
            if actual != digest(entry["sha256"]):
                raise ValueError("inventory identity mismatch")
            record = p.decode(raw)
            if not isinstance(record, dict):
                raise ValueError("inventory must be an object")
            if record.get("schema") != "riscrte.provisioning-inventory" or record.get("schema_version") != 2:
                raise ValueError("image inventory schema version 2 required")
            target = record.get("runtime_target")
            if not isinstance(target, str) or not target:
                raise ValueError("runtime_target required")
            row["runtime_target"] = target
            image = record["image"]
            if not isinstance(image["bytes"], int) or isinstance(image["bytes"], bool) or image["bytes"] <= 0:
                raise ValueError("invalid image size")
            row["image"] = {"url": p.source(image["url"]), "bytes": image["bytes"],
                            "sha256": digest(image["sha256"])}
            files = record["files"]
            if not isinstance(files, list) or not files:
                raise ValueError("files required")
            by_path = {}
            for item in files:
                name = p.relative(item["path"])
                if name in by_path:
                    raise ValueError("duplicate inventory path")
                digest(item["sha256"])
                if not isinstance(item["bytes"], int) or isinstance(item["bytes"], bool) or item["bytes"] < 0:
                    raise ValueError("invalid file size")
                by_path[name] = item
            if path not in by_path:
                raise ValueError("selected app absent from inventory")
            selected = by_path[path]
            row.update(status="compared", app_sha256=selected["sha256"],
                       app_bytes=selected["bytes"])
            hashes[device] = selected["sha256"]
        except (ValueError, KeyError, TypeError, OSError) as exc:
            row.update(status="invalid", reason=str(exc))
            error(device, "invalid_receipt", str(exc))
    if len(set(hashes.values())) > 1:
        error("*", "changed_digest", "selected app hashes differ across supplied inventories")
    report["valid"] = not report["errors"] and bool(hashes)
    report["common_sha256"] = next(iter(hashes.values())) if report["valid"] else None
    return report


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    args = parser.parse_args(argv)
    try:
        manifest = p.decode(p.read(args.manifest, 128 * 1024))
        # Resolve receipt paths relative to the manifest, never current directory.
        for entry in manifest["receipts"].values():
            if "inventory" in entry:
                entry["inventory"] = str(args.manifest.parent / entry["inventory"])
        result = compare(manifest["app"], manifest["aliases"],
                         manifest["expected_devices"], manifest["receipts"])
        print(json.dumps(result, sort_keys=True, indent=2))
        return 0 if result["valid"] else 1
    except (ValueError, KeyError, TypeError, OSError) as exc:
        print(str(exc), file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
