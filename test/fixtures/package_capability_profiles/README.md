# Package capability admission fixtures

Run from the repository root:

```sh
python3 test/installed_package_plan_test.py
python3 test/package_capability_profiles_test.py
```

These are host-only dependency admission checks using the unchanged production
`scripts/installed_package_plan.py::plan`. They do not qualify hardware, load
drivers, download binaries, or implement live store filtering.

`watch.json` is the union of `provides` declarations in the checked-in Watch
driver manifests. `x4.json` is the union of driver `provides` declarations in
the baseline of `test/fixtures/x4_shared_ui_metadata.json`. Each inventory pins
its source files by SHA-256 and, for X4, its embedded metadata entry. Tests
reconstruct those declarations and reject stale inventories. These are declared
software capabilities, not measurements of attached devices. The Watch source
explicitly leaves physical verification pending; the X4 source is metadata only.

The planner's `native` input models capabilities already available for the
planning operation, whether from admitted drivers or native providers. It does
not prove that the provider dependency graph can boot. The inventories carry
device labels solely for provenance; those labels never affect dependency
selection.

`app.json` is one canonical synthetic application requiring `display.output@1`.
Its file pin and URL are planning placeholders, following the existing planner
suite; no ELF payload or release is implied. It is used unchanged for both
profiles. The app is also the bootstrap root so this suite isolates capability
admission without extra package dependencies or storage-placement variables.

For each inventory the suite checks admission, removal of the required
capability, substitution of the wrong integer API, label-only changes, and
removal/re-addition of an unrelated source-backed capability for both accepted
and rejected inputs. The existing 15-test planning suite remains unchanged and
is run separately by the workflow recipe.
