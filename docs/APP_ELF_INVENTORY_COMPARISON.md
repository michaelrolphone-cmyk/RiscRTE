# Offline app inventory comparison

Run `python3 scripts/app_elf_inventory_comparison.py manifest.json`.
The manifest supplies `app`, `expected_devices` (device IDs), `aliases`
(device to relative app path), and `receipts` (device to descriptor).
An available descriptor has `inventory` (path relative to manifest),
`sha256` (exact inventory file digest), and `evidence_kind`
(`offline_fixture` or `offline_inventory`). Inventories use the
version-2 image receipt emitted by provision_profile.build_image_inventory.
A descriptor may instead contain `status: unsupported` or `status: missing`
and a reason. Badge is always reported, as missing if not supplied.

Aliases must be distinct explicit relative image paths. All supplied receipts
are reported; required missing/unsupported devices invalidate the comparison.
A common digest compares the selected app entry, not whole image hashes.
The report pins each inventory's exact bytes and includes its image URL, size,
digest, runtime target, app alias, size and digest. It does not fetch images,
validate common ABI admission, or verify installation. SHA pins establish byte
identity, not trusted provenance. Fixture evidence remains offline; installed
device and release qualification remain open. No hardware is accessed.

Exit status: 0 valid comparison, 1 comparison rejected, 2 invalid manifest.
Run host regressions with:
`python3 test/provision_image_inventory_test.py`
and `python3 test/app_elf_inventory_comparison_test.py`.
