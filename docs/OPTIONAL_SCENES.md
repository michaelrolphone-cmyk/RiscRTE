# Optional scenes and product capacity

## Portable scene declarations

The optional service uses `sdk/app/RiscSceneV1.h` and `RiscSceneStateV1.h`.
The native runtime does **not** render a view, start a UI, acquire a display,
or require `ui.scene`. A deployment that does not select the optional provider
has the same headless execution model and default capacity as before.

`ui.scene@1` describes bounded semantic routes, text, fields, links, named
actions, value changes and suspend requests. It contains no drawing commands,
pixel formats, input-device IDs or form-factor categories. Providers copy the
whole declaration and return copied events; no controller callback or borrowed
string survives a call. Session handles belong to one live controller and are
never checkpointed.

The navigation checkpoint is a logical route/focus path, not rendered pages.
`RiscSceneStateV1.h` encodes a versioned, little-endian, checksummed envelope.
Applications own their payload schema and persistence policy. Rehydration needs
a newly acquired session; old grants, handles, pointers and storage generations
must not be restored. The current Alarms prototype persists on graceful suspend
and before domain mutations. It does not promise to save every keystroke before
an arbitrary power loss.

A separately packaged presenter is implemented in RiscRTE-System-Apps. Alarms
and its presentation-independent control service are in RiscRTE-Utilities.
Current scene implementation is single-client and bounded: 8 routes, 24 nodes,
8 logical navigation entries, copied labels/text and serialized service calls.
This is a prototype ABI, not a claim of a complete general-purpose UI toolkit.

Terminal and remote web implementations may later provide the same capability.
No terminal transport, HTTP server, network discovery or remote authentication
is introduced or required here. A terminal/web device selects a presenter only
when needed; a genuinely headless deployment selects none.

## Explicit graph capacity

The original Watch prototype added a presenter, a presentation profile
and an alarm-control provider. Its 28-provider requirement fits the current
cohort default. To produce an explicit linked witness, use the following
options on a paired-bank or PSRAM metadata target.

```
-DRISC_RUNTIME_PROVIDER_CAPACITY=28
-Wl,-u,risc_runtime_provider_capacity
```

The compatibility flag selects the same bounds as `RISC_PROVIDER_CAPACITY`.
If both are set they must agree. The supported range is 28 to 48 providers,
with a minimum of 29 when `RISC_INSTALLED_APP_CAPACITY` is selected.
There are sixteen shared graph slots beyond the provider count. Fixed DRAM
targets retain their original 19 applications, 17 providers and 32 grants.

Read the linked witness from the resulting native ELF and run the host tests.

```
python scripts/runtime_capacity.py path/to/firmware.elf
python test/runtime_capacity.py
```

The host tests cover paired banks, internal DRAM, PSRAM, incompatible options,
default bounds and the production witness. The native workflow builds the
28-provider profile and checks the resulting 44 graph slots directly in its ELF.

## Product integration

A changed store needs a fresh product binding and a qualified native build.
Run the controller, presenter and service against the product's selected board
and provider graph before staging a device image.
