# SysPulse Community

## Online AppVeyor monitoring — 28 November 2026

Owner-device authenticated API status and artifact listing passed for SysPulse build 55182273, job x9aa28pb549q80tc. A dedicated Cloudflare Workers Free monitor is configured with an encrypted account token, hourly UTC cron and persistent logs. First scheduled invocation is pending verification. It is a read-only check of the pinned historical build, not automatic fleet enrollment, build submission or artifact download. Scheduled execution requires no laptop process. [Cloud monitoring status](https://github.com/sudipdasin/SysPulse/blob/integration/alpha39/docs/ALPHA39_APPVEYOR_BUILD_SETUP.md). No paid services, GitHub Actions or CircleCI.


Open-source native system maintenance, diagnostics and administration. Linux Mint XFCE (AMD64) first; other Linux distributions and native Windows 10/11 require independent validation. Canonical source repository: SysPulse. Preserve the established Precision white/crimson UI, Observatory and Forge in the owner-directed framework-free native C++ rewrite; Alpha39 is the functional reference and the original Tux Steward source is read-only.

## Current development

**Current native R105 reconciled engineering source — not a production release.** Continue only from [integration/native-functional-parity](https://github.com/sudipdasin/SysPulse/tree/integration/native-functional-parity), subject to the repository repair and validation record. [Workspace reconciliation](docs/WORKSPACE_RECONCILIATION_20261129.md), [native rewrite blueprint](docs/NATIVE_CPP_REWRITE_20261128.md) and [owner acceptance hold](docs/UPDATE_AND_AUTH_ACCEPTANCE_HOLD.md) govern current work. Alpha39 remains a protected functional reference on [integration/alpha39](https://github.com/sudipdasin/SysPulse/tree/integration/alpha39); its historical build evidence below is not evidence for R105. Do not use main or historical preview branches as the native development baseline.

Owner-supplied laptop transcript at exact commit b6a7cb1e9ec77271fb8c103574eca640e78da701 records 286 passing distinct checks, one expected skip, zero failures, and repeated native UBSan checks. On 2026-11-28 the first free AppVeyor hosted build succeeded at exact source commit `df76ac5ca220b2378f1b93c9059b70f990f48695`: native Qt/C++ compilation, 74/74 CTest suites, 31 required package entries, evaluation DEB checksum and both artifact uploads passed. Actual installed signed upgrade, physical Mint acceptance, independent downloaded-artifact verification and production release approval remain outstanding.

## Build and distribution

**Developer workspace:** [Current native recovery, branch transfer and full local test gate](docs/WORKSPACE_TOOLING_REPAIR_20261129.md). Run as an ordinary user with a clean checkout and a new external build directory; native mode is explicit.

**Hosted build setup:** [AppVeyor configuration, first successful build, artifact retrieval and API bridge](docs/ALPHA39_APPVEYOR_BUILD_SETUP.md). Manual build branch `build/appveyor-alpha39`; use the dashboard [SysPulse](https://ci.appveyor.com/project/sudipdasin/syspulse), free public open-source plan, one job, 60-minute timeout, full Git clone, no tags/PR/push triggers, no deployment. Configuration: [`appveyor.yml`](appveyor.yml), [`tools/ci/appveyor-alpha39.sh`](tools/ci/appveyor-alpha39.sh). The local API bridge passed owner-device status and artifact listing; the cloud monitor is configured but live scheduled acceptance remains pending. Do not paste tokens into chat or commit them.

- [Canonical releases](https://github.com/sudipdasin/SysPulse/releases): do not assume a published Alpha.39 installer exists.
- [Mandatory package, update and parity policy](docs/DEB_UPDATE_RELEASE_POLICY.md)
- [Environment recovery and pinned builder](docs/ALPHA39_ENVIRONMENT_PREPARATION_CHECKPOINT.md)
- [Owner diagnostic acceptance](docs/ALPHA39_OWNER_DEVICE_DIAGNOSTIC_ACCEPTANCE.md)

For the current native code, with C++17, CMake, X11, OpenSSL, json-c and optional Cairo/Xvfb prerequisites installed, build locally as a normal user:

```bash
cmake -S native-core -B build/native -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS='-Wall -Wextra -Wpedantic -Werror'
cmake --build build/native -j2
ctest --test-dir build/native --output-on-failure
```

For historical Alpha39 evaluation only, on supported Mint 22.x/Ubuntu amd64, run the legacy local builder as a normal user with an exact reviewed commit:

```bash
bash tools/build-alpha39-local.sh --check
SYSPULSE_BUILD_JOBS=1 bash tools/build-alpha39-local.sh --build FULL_REVIEWED_COMMIT
```

Only explicitly approved free AppVeyor hosted builds or local builds; GitHub Actions and CircleCI remain prohibited. No paid infrastructure. No unverified release publication. Preserve public trust anchors; no arbitrary root shell or stored passwords.

## Project documentation

- [Continuity policy](docs/CONTINUITY.md)
- [Developer handoff](docs/PROJECT_HANDOFF.md)
- [Migration status](docs/QT_MIGRATION_STATUS.md)
- [Approved UI](docs/SYSPULSE_UI_SPECIFICATION.md)
- [Privacy](PRIVACY.md)
- [Source intake report](docs/source-intake/REPORT.md)
- [Offline VM verification](tools/vm/README.md)

The 0.x X11 previews, source-intake prototypes and earlier mutable evaluation services are historical experiments or checkpoints, not current installers. R13 is a separate current native C++ rewrite candidate, not yet a compliant replacement. Do not distribute historical or incomplete candidates as the established application. Preserve historical source and releases.

GNU GPL v3; see LICENSE and upstream source attribution. Pro work belongs in a separate repository under applicable upstream licensing.

## R52 local engineering checkpoint
See [bounded autonomous service recovery](docs/NATIVE_R52_AUTONOMOUS_REPAIR.md). New opt-in ordinary-user audio service recovery; the production acceptance hold is unchanged.

### R104 local development checkpoint
See [R104 FORCE milestones and reproducible qualification](docs/NATIVE_R104_FORCE_MILESTONES.md). Engineering-only; the existing installation acceptance hold remains in effect.

### R105 local development checkpoint
See [R105 FORCE milestones and qualification](docs/NATIVE_R105_FORCE_MILESTONES.md). Engineering-only; installation acceptance hold unchanged.

### Canonical R105 reconciliation
See [source reconciliation and live AI qualification](docs/NATIVE_R105_CANONICAL_RECONCILIATION.md). The full native source is recovered; the exact R105 gateway is staged, not live-qualified. Installation acceptance hold remains.

### R112 reviewed integration candidate
See [R112 critical reconciliation](docs/NATIVE_R112_CRITICAL_RECONCILIATION.md). R112 code and tests are staged for canonical integration, not a stable release. Existing acceptance hold remains binding.

### R113 critical engineering checkpoint — 2026-12-05
[Live AI and critical release qualification](docs/NATIVE_R113_CRITICAL_RELEASE.md): exact R113 gateway version 24 passed real internal Llama and Gemini inference and five boundary checks, then 100% public review deployment. 49 local gateway tests and 39 exact-package signed fixture scenarios passed. Native R113 reviewed integration candidate remains separate pending backup/restore, production signing and real XFCE update/administrator acceptance. No production release or owner installation recommendation.


## Owner scope correction — 2026-12-05
[Standalone user-owned cloud backup blueprint](docs/NATIVE_CLOUD_BACKUP_BLUEPRINT.md) is binding for all future SysPulse product development. The internal Central Backup Vault is not an app dependency, end-user backup destination or product acceptance gate. Keep internal repository governance separate; preserve independent local/system recovery and signed-update/authorization gates. Develop the cloud backup feature internally while production acceptance remains open; no new install recommendation or unqualified release.
