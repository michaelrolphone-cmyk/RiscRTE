# Moving one existing key to a loadable service

A scene controller can adopt a service while retaining the existing app's
storage. A staged bank that adds a provider to an occupied namespace normally
fails validation. The native build can authorize one specific new software
provider and one key on one transition.

## Native selection

The build can set `RISC_NATIVE_PROVIDER_KEY_POLICY_HEADER` to a quoted include
path. The selected header supplies a `constexpr` function named
`RiscUpdate::selectedNativeProviderKeyPolicyV1()` returning the aggregate
defined in [NativeProviderKeyPolicyV1.h](../src/runtime/update/NativeProviderKeyPolicyV1.h).
The default build has no such selection. Ordinary `validateCohort` cannot
exercise the grant. Both native export policy entry points keep their existing
checks, including app-data export delegation and mandatory metadata admission.

The product owner pins both cohort identities, including repository, source
revision and Runtime version. The recipient must be a new singleton using the
specified internal manifest, image path, ID, version, provided API and one KV1
binding with the exact namespace, key and access. The original app must retain
its own KV1 grant and consume the service. A competing bound writer prevents
admission. The routine neither copies nor decodes stored values. Existing
persistent grants are checked independently, and the bank image and provider
ELF must still pass their normal verification.

## Countdown integration

The Utilities projector selects a single controller for both clock domains.
Use its reviewed package and scheduler inputs to check the native selection.

| Clock | Provider ID | Key |
| --- | --- | --- |
| Raw calendar | `countdown-control-raw` | `timer_cfg` |
| UTC | `countdown-control-utc` | `timer_utc_cfg` |

Both services provide `countdown.control` API 1. The projector stages
`countdown-control/manifest.json` and `countdown-control/driver.elf`. The key's
namespace comes from the existing scheduler configuration and the Countdown
grant. The scheduler retains read access. The draft file uses an independent
app-data namespace. A boot manifest cannot create the native policy.

## Verification boundary

Run `bash test/run_app_data_export_runtime_test.sh` with `TEST_PROVIDER_KEY`
unset and again with `TEST_PROVIDER_KEY=1`. Repeat both with `SANITIZE=1`.
The selected fixture uses a synthetic cohort, 32 provider slots and an image
inspection callback. It checks owner grants, provider identity, source and target drift,
key identity, access, extra keys, preservation and ordinary admission refusal.
The callback does not run target instructions. The test header is a fixture
and supplies no production product identity.
