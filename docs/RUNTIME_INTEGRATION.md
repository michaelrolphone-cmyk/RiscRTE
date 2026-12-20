# Runtime 0.4.25 integration record

This source combines the 44 open Runtime reviews listed below with main at
`b0adb3cbcf1d42bed3fa9eea9143602cf1ac91cc`. The source version advances past
the highest incoming version, 0.4.24. Each original head remains reachable
through the integration commit. Historical builds, hardware records and
product pins keep their original source identities.

## How overlapping changes fit together

- **Lifecycle and admission**. Reviews 28 through 42, 46, 49 through 52, 56
  through 58 and 62 contributed provider synchronization, scoped GPIO,
  lifecycle tracing, retention, file dispatch, policy, provisioning, stream
  ownership, Home and USB fencing. Preserve the newer invocation-scoped
  release and handoff checks, selected-provider promotion and post-retention
  cleanup barriers. The older global invocation layouts remain in history.
- **Offline entry and diagnostics**. The [paired entry planner](OFFLINE_PAIRED_ENTRY.md)
  from 53 requires a trusted admission callback. The diagnostic guard from
  54 uses the current owner, drain recursion and USB lease checks. Startup
  announces the storage worker and firmware version once, from 116 and 117.
- **Native storage**. Review 59's [one-bit host](validation/sdmmc-host.md)
  now uses the stage target's existing SDMMC feature and the session-owned
  DMA buffer. Both the original and public GPIO benchmark baselines must
  match the same tree. Review 62 carries the later resident lifecycle.
- **Optional services**. Reviews 60, 61, 62 and 64 supply scene declarations,
  IQ and shared-file tests, plus [linked capacity evidence](OPTIONAL_SCENES.md).
  Both capacity flags use current cohort limits, preserving the static DRAM
  profile and the sixteen shared graph slots in expanded builds. The shared
  file test binds the production source interface. Apps still need explicit
  grants. The scene service is optional.
- **Current ports**. Reviews 73, 74, 101, 121, 122 and 123 retain the display
  hold fix, SRAM preference, current product fixtures, stream timing, camera,
  display transfer, recovery, badge and time services. Serial STAT uses the
  current six-field layout. HTTP v2 from 107 and time sampling share the
  existing resource gates.
- **Native authority**. Reviews 104, 105 and 106 introduce device-scoped
  workers, PSRAM and DMA. Their host input locks reflect the combined source
  closure. The original source and SDK fields identify the review baselines.
  Reviews 120, 127 and 132 preserve Home, LZ4, native v5 owner checks,
  fail-closed ELF mapping, package scans and startup settings.

## Historical SDMMC patch

Review 59 included a branch-writing import workflow and a partial final
encoded chunk. Its implementation was subsequently integrated into the
resident source line. In a full clone, run the following command to recover
the exact historical patch without writing to a branch.

```sh
python3 scripts/recover_sdmmc_baseline.py --output /tmp/runtime-0.1.99.patch
```

The extractor uses the intact prefix in 59 and the matching startup and
USB policy test changes in 62. It checks all 676,288 bytes against the
original SHA-256 digest before writing. The earlier importer and its inputs
remain accessible at 59's original commit.

## Internal SRAM for native IQ products

The failed [native build](https://github.com/michaelrolphone-cmyk/RiscRTE/actions/runs/50567721478)
placed the end of `.dram0.bss` at `0x3fcb1400` on X4 and `0x3fcb1050` on
Waveshare. Both overlapped the reserved IQ bank at `0x3fcb0000`. The CPU port
reserved a complete provider table for each of three capabilities even on
devices with no matching driver.

Native IQ builds now count the validated device requests for resident workers,
DMA and synchronization before registering any callbacks. Only those rows
receive aligned, internal, byte-addressable SRAM. Their addresses remain
stable until the port is destroyed, including during failed cleanup. An
allocation failure refuses binding. No row falls back to external RAM.
Non-IQ and legacy builds keep their fixed tables.

With the X4 and Waveshare compiler selections, the Xtensa layout probe measured
6,816 bytes for the port, down from 14,480. The three row sizes are 48, 56
and 88 bytes respectively. The 32-slot platform limit bounds their combined
payload at 2,816 bytes, plus up to three allocator headers and alignment
padding. This bound covers a single port. The bank admission path can create
a second temporary port. Only a linked target verifies placement, and only
running the product can establish its minimum available heap.

Run `bash test/run_iq_scope_test.sh` and `SANITIZE=1 bash test/run_iq_scope_test.sh`
for admission, refusal and lifetime tests. The final ELF verifier still checks
the original IQ bank and its instruction alias.

## Qualification

The host suite exercises software only. Native build receipts apply to
their exact source. Keep the hardware gates for X4 and ESP32-CAM, and
qualify each product's pins, images and physical device separately.

## Original review heads

| Review | Original commit | Scope |
| --- | --- | --- |
| [#28](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/28) | [`1aa2c931be`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/1aa2c931becde7528dc1f2462ea8c74fdda39993) | Runtime 0.1.38: owner-scoped provider synchronization |
| [#29](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/29) | [`e63913f4a1`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/e63913f4a1d1451a61f18b86f8ca883a7f94f8c4) | Runtime 0.1.39: scoped GPIO display and held-output retirement |
| [#30](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/30) | [`d843bda408`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/d843bda408331b800d8fb94fba98e59bcff2cd73) | Runtime 0.1.40: deployment-admitted file handler dispatch |
| [#32](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/32) | [`b16782e171`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/b16782e1711b6ca921327ab89ebed8f8c7fc3035) | Runtime 0.1.42: fix physical readback of scoped GPIO outputs |
| [#33](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/33) | [`ef7bc637ed`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/ef7bc637eda020519a0b74b6467210ebe457adfe) | Runtime 0.1.43: fix owned panel-probe pullup and preserve boot errors |
| [#34](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/34) | [`63d607b18c`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/63d607b18c635533e97098235c30e845b249533d) | Runtime 0.1.44: identify retained provider teardown and app entry stages |
| [#35](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/35) | [`a768245998`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/a768245998ba334ef54da92f6573ae01b2320a4e) | Runtime 0.1.45: scoped GPIO hot-path checkpoint |
| [#36](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/36) | [`2317b4fca3`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/2317b4fca374bb2b9cfe8dd204aa22244d1db609) | Runtime 0.1.46: integrate scoped GPIO stack with Watch IQ lifecycle |
| [#37](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/37) | [`3c39aa7ac5`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/3c39aa7ac50ecd7f6da0296a62a2d7af066f82d1) | Add typed app-owned retained wake records |
| [#38](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/38) | [`0c6ceef38d`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/0c6ceef38d1d972febd959e8f2da46c5a4a398ac) | Runtime 0.1.48: opt-in provider demand activation |
| [#39](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/39) | [`341e6e38ce`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/341e6e38ce00b7c57d5daaf5f8c829c3575db931) | Runtime 0.1.49: retained realtime snapshots with separate control authority |
| [#40](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/40) | [`7e79a8f06c`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/7e79a8f06c1ee3b71214408c2477d9aaca985834) | Runtime 0.1.50: default-only selected-provider promotion |
| [#41](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/41) | [`602ae9bd61`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/602ae9bd618e13407b5b94bcad86cdabc23c99ea) | Runtime 0.1.51: preserve invocations across provider-local retention |
| [#42](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/42) | [`30dcec5ce6`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/30dcec5ce6ce33223f2b203a2399283e1f758567) | Runtime 0.1.52: readonly provider realtime dependency |
| [#46](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/46) | [`15b1dc0695`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/15b1dc0695cedad5279244ac15f8d8113b9a61e9) | Runtime 0.1.56: bounded interaction and lifecycle performance tracing |
| [#49](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/49) | [`4180417791`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/4180417791ddb7c6c571f7e62d90aff746c0232d) | Integrate native lifecycle, Bluetooth burst and provisioning fixes at 0.1.73 |
| [#50](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/50) | [`858ec71602`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/858ec7160212e0e0f3e891c0b70dfe61272cb2bf) | Expose Wi-Fi SDK setup memory at Runtime 0.1.74 |
| [#51](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/51) | [`317b74e363`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/317b74e363877cb6e5a90198211f897744e4a6d3) | Fence retained stream authority when terminal notifications contend |
| [#52](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/52) | [`a9887b1074`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/a9887b1074128444a7f5b98663d29d7feb460561) | Add source-bound owner maintenance for the paired app-data layout |
| [#53](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/53) | [`eb8f07f259`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/eb8f07f259eabb181e5f786994a6dc5271c04a74) | Plan snapshot-bound offline entry for qualified paired cohorts |
| [#54](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/54) | [`dc41f90795`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/dc41f90795d7580abea335f082e1132936bffe50) | Runtime 0.1.76: USB-independent native diagnostic storage drain |
| [#56](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/56) | [`e5907413ad`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/e5907413ad30b32479a1902b7a80b94868826a8a) | Add explicit configured-default Home handoff for apps and file receivers |
| [#57](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/57) | [`686d44be18`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/686d44be18342c5894b2b01b5a4b14d49e7c4f7c) | Runtime 0.1.81: integrate diagnostics, USB PHY ownership, and safe cooperative yield |
| [#58](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/58) | [`3fcbba6a04`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/3fcbba6a04626f8484a523e7da59fb44c82e6e49) | Runtime 0.1.83: exact provider-bound files for storage-scaled Points |
| [#59](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/59) | [`8204b58b18`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/8204b58b18816a571f59fc06fb277de0877ec9d3) | Hardware one-bit SDMMC host and scoped GPIO performance (Runtime 0.1.97) |
| [#60](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/60) | [`b70cb87bde`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/b70cb87bdead507b9bc826f445935c5ad2b08bad) | Prototype optional declarative scenes and restorable Alarms lifecycle |
| [#61](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/61) | [`7bc78be05f`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/7bc78be05fb0869a35f75eff87b056120ad4b657) | Add IQ worker and file-scoped shared storage for temporal Contexts |
| [#62](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/62) | [`a9587bec00`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/a9587bec00015ad56c302192a8359b6d70cde01a) | Integrate temporal acquisition and shared files into current X4 native |
| [#64](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/64) | [`e96f2affc6`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/e96f2affc691b929e89b624a998f0687a2746fd6) | Support the complete Watch canvas cohort without increasing live grants |
| [#73](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/73) | [`d80665dfec`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/d80665dfecbf1226ee32880d24fb72db4caca1e1) | Fix display pad-hold startup/restore blocked by unrelated background work |
| [#74](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/74) | [`9138bda118`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/9138bda118ea4029bb76b7aa3d7adc1936a01573) | docs: record user-requested SRAM preference |
| [#101](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/101) | [`85171ec1b5`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/85171ec1b596cab256d3286a3018eb5ce12b2ded) | Consolidate current product fixtures and stream timing on main |
| [#104](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/104) | [`1706c62069`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/1706c6206958fb9211cf263c89acf2a533396ed4) | Qualify device-scoped native resident worker authority |
| [#105](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/105) | [`8617b1b75f`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/8617b1b75fd25a95f0a6312df03ba1b64d59e689) | Qualify device-scoped PSRAM cache writeback and discriminating DMA probe |
| [#106](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/106) | [`bece7f1378`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/bece7f1378a4bddfa424b6666b9e98c3a44a602a) | Native shared DMA reservation and route-scoped IRQ custody |
| [#107](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/107) | [`921a3d1e2f`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/921a3d1e2f5b0224bc9175d3b8eae3e2bbcda968) | Add bounded HTTP v2 transport for ESP32-S3 infrastructure clients |
| [#116](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/116) | [`1dca16ea58`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/1dca16ea583fbe07c1a344882866db342675395e) | Log hello-world once at storage worker startup |
| [#117](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/117) | [`0aa6ae4fa3`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/0aa6ae4fa33946505c82b3e2c0fb71fd8f20c5ea) | Print the firmware version once at startup |
| [#120](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/120) | [`9a187abb9d`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/9a187abb9dbf3a9aabfe6947e0b6ad87ca6619cc) | Collapse home stack onto main: resident attention, capacity, lz4, driver manager, writer identities, local-only policy |
| [#121](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/121) | [`017b558ef9`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/017b558ef9ea1a6661ff5aec09a98b06850fc641) | Collapse relay/recovery and still-camera stack onto main |
| [#122](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/122) | [`d30c45eae5`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/d30c45eae5e73d2875e42506a103b560b671c8d9) | Collapse waveshare transfer mode and native log retention onto main |
| [#123](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/123) | [`35d6bfb4e2`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/35d6bfb4e2f25ab4ee4da11a5ec5b5aef5b84642) | Collapse badge source recovery and timecard onto main |
| [#127](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/127) | [`932402010a`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/932402010a76a08b1294de0147918224d3720d1a) | Collapse fail-closed internal ELF mapping, native v5 authority and Runtime owner caller prerequisites onto main |
| [#132](https://github.com/michaelrolphone-cmyk/RiscRTE/pull/132) | [`115edeed1a`](https://github.com/michaelrolphone-cmyk/RiscRTE/commit/115edeed1a6904154e7f8a7aa4b032b4d4d05aca) | Keep UI providers available during owned package scans and reconcile X4 startup settings |
