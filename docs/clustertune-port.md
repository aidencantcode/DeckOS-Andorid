# ClusterTune in DeckOS

> Removed in 0.2.3 (it didn't hold its limits well) and back in 0.2.5, brought up to ClusterTune 1.5.0.

DeckOS has ClusterTune's tuner built in as **Settings › Underclocking**, plus the underclock slider in Quick Access.

- **Upstream:** [AurelioB/ClusterTune](https://github.com/AurelioB/ClusterTune), MIT License, © 2026 Aurelio Bernal.
- **License text:** [`src/backend/deckos/ClusterTune-LICENSE.txt`](../src/backend/deckos/ClusterTune-LICENSE.txt).
- **Ported from:** tag `v1.5.0`, commit `cdd223d`. Ported 2026-12-26 (first port: `f2bccca`, 1.3.0, 2026-11-25).

## Why a port and not the app itself

ClusterTune is about 25,000 lines of Kotlin and Jetpack Compose. DeckOS's Android build is Qt 5.15's Gradle template with Java 8, `compileSdk` 30 and no Kotlin. Hosting Compose would mean replacing that build, and its UI is touch-first besides.

So DeckOS ports the logic:
- to C++, shared by PC and Android and unit-tested;
- plus a little Java, so Quick Access and boot work without Qt.

The UI is rebuilt as a controller page in the Steam style. ClusterTune's file format is kept exactly, so profiles move between the two apps.

## What came from where

| ClusterTune (`app/src/main/…`) | DeckOS | Notes |
|---|---|---|
| `data/CpuPolicyDetector.kt` | `src/backend/deckos/UnderclockCore.cpp` `parse_policy` | Same rules: `scaling_available_frequencies`, the fallback table, `affected_cpus`/`related_cpus`, minimum candidates (never `scaling_min_freq`). |
| `data/GpuPolicyDetector.kt` | `UnderclockCore.cpp` `detect_kgsl`, `detect_devfreq` | KGSL first, then devfreq. The first ceiling seen is kept as Stock (`gpuStockSeen`). |
| `data/SocDetector.kt` | `Underclock.cpp` `soc_model` | The same property order, read with `__system_property_get`. |
| `data/ProfileJsonCodec.kt` | `UnderclockCore.cpp` `parseShare` / `encodeShare` | Share file schema 3 (`controls`: minimum clocks and governors); older files are read too. Policy keys are strings; a value of 0 is dropped. |
| `assets/bundled_profiles/*.json` | `src/backend/deckos/ClusterTunePresets.h` | Verbatim. |
| `data/BundledProfileProvider.kt` | `UnderclockCore.cpp` `bundledFor` | A preset is offered only if every one of its values exists on the device. |
| `PerformanceRepository.kt` `importProfilesJson` / `mergeImportedProfiles` | `Underclock.cpp` `importFile` | Same id = that profile updated; a preset stays a preset. |
| `root/host/HostFilesystem.kt` `applyInternal`, `reconcileMinimum`, `protectionMode`, `restoreNode` | `UnderclockCore.cpp` `script` | One shell script for PServer. See "How limits are held" below. |
| `HostMinimumProtection`, `HostGovernorSettings`, `ProfileControls` | `UnderclockCore.cpp` `script`, `fits`, `cpuMinTarget`, `cpuGovTarget`, `gpuGovTarget` | Minimums are always protected while a cap is set. A governor DeckOS set goes back to the device's own; one that something else set is kept. |
| `boot/BootCompletedReceiver.kt`, `BootRestoreRetry.kt` | `src/app/platform/android/.../UnderclockBootReceiver.java` | Re-applies the profile after a restart, with a few retries while PServer comes up. |
| Profile list, create, edit, duplicate, delete, reorder, export | `Underclock.cpp` + `src/themes/deckos/screens/settings/underclock.qml` | Presets are editable and deletable, as upstream; *Restore ClusterTune presets* brings them back. |

## How limits are held

One script per profile, in this order:
1. The governor, as switching it can reset the limits.
2. The minimum clock goes to the lowest step and is made read-only. Before 1.5.0's change, the firmware raised it again and with it the cap.
3. The cap, read-only.
4. The profile's own minimum, if it has one.

Stock writes the device's own values and gives every file the permissions it had when DeckOS first saw it (`files` in `underclock.json`). The script runs again at a game's start, when the screen comes on, after a performance mode change and after a restart.

**Not ported yet** (see the roadmap):
- App and game automation: `apps/*`, `AppProfileCoordinator`. DeckOS will apply a profile per **game** instead, since it knows what it launches.
- Auto Tune: `autotune/*`, `root/host/HostAutoSession`, `HostTelemetry`.
- The sleep profile: `sleep/*`.
- Switch history: `logging/*`.
- The Quick Settings tile and the edge gesture: DeckOS has Quick Access instead.
- The privileged host process and its journaled rollback: DeckOS writes with one script per apply and reads the result back.
- The external API new in 1.5.0: it steers the ClusterTune app, which would then have to be installed and set up next to DeckOS.

## Bringing in upstream changes

1. Update the local clone, which lives outside the repo and is never committed:
   ```sh
   git -C third_party_refs/ClusterTune pull
   ```
2. See what changed since the port, in the files listed above:
   ```sh
   git -C third_party_refs/ClusterTune log --oneline v1.5.0..HEAD -- \
     app/src/main/assets/bundled_profiles app/src/main/java/com/aure/clustertune/data/CpuPolicyDetector.kt \
     app/src/main/java/com/aure/clustertune/data/GpuPolicyDetector.kt app/src/main/java/com/aure/clustertune/data/ProfileJsonCodec.kt \
     app/src/main/java/com/aure/clustertune/data/BundledProfileProvider.kt app/src/main/java/com/aure/clustertune/data/SocDetector.kt \
     app/src/main/java/com/aure/clustertune/root/host/HostFilesystem.kt
   git -C third_party_refs/ClusterTune diff v1.5.0..HEAD -- <one of those paths>
   ```
3. **New or changed presets** (a new chip is the most common update): paste each upstream `bundled_profiles/<SOC>.json` into `ClusterTunePresets.h`, one entry per chip.
4. **Other changes:** apply them to the DeckOS file in the table and extend `tests/backend/deckos/underclock/test_Underclock.cpp`.
5. Put the new commit hash in this file, in the "Ported from" line above, and in the header of `ClusterTunePresets.h`.
