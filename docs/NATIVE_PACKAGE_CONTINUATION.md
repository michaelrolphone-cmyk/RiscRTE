# Package scans during resident UI work

An installed-app scan moves from the SD card to the paired internal package volume. While that scan owns a directory, the launcher can request telemetry, clock or input grants. Requiring an empty package session on every grant caused terminal retention on an otherwise healthy scan.

The package volume now distinguishes continued provider use from exit. The owner must hold a live session and the exact mailbox operation when work is outstanding. Worker-owned file and adapter state must only be read after synchronization. Between operations, an open handle needs a live session and a corresponding bridge handle. A retained mount, adapter or file blocks continuation. App exit, update, restart and the package API still require idleness. No additional volume capability or file path is granted.

## First entry

Products may define `RISC_NATIVE_SETTINGS_ENTRY_WINDOW=1` with the native settings lifecycle. This admits one bounded opportunity for discovery and initial replica maintenance after the first entry checkpoint and before the default app takes durable data grants. It allows up to 7.5 seconds of cooperative polling, with a poll limit for a stalled clock. The budget is checked between steps. No synchronous hardware operation is forcibly interrupted. Later launches skip the window. If the source is missing or slow, the usual availability states and the same reconciliation fence apply. The default path on other boards is unchanged.

## Checks

Run the storage worker, storage work acquisition, resident shell, native settings availability and resident draft fence tests from `test/`. The worker fixture covers live sessions, mismatched tokens, cancellation, lost custody and a stalled callback. Availability exercises a recovered root before the first grant and a deadline spanning clock rollover. On an X4 pair, switch from Files back to the launcher, wait for the catalog scan, then enter App Store and return Home. Repeat with calibrated PSRAM timing.
