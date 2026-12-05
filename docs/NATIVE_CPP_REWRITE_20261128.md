# SysPulse native C++ modernization — R1, 2026-11-28

## Owner direction and boundaries
SysPulse application development is independent of Master CI / CI Fleet Control; global orchestration belongs to the separate Master CI project. Treat its build service as external, not an application module. Owner requests the entire application in core native C++ without wrappers, maximum performance, advanced features, cross-platform and low footprint. Supersedes former Qt-dependent implementation target; preserve existing approved appearance, verified features, safety, GPL license/attribution and all regression evidence. Existing Qt application is the compatibility baseline, not a finished rewrite. No destructive replacement, untested release or force push. No GitHub Actions, CircleCI or paid services. Source commits use [skip ci].

## Architecture
- C++17 standard-library core; typed capabilities, platform-independent data models, read-only collectors, bounded parsing, risk and permissions, task cancellation/deadlines, local audit, explicit plan/preview/execute/verify and rollback. Reuse existing tested C++ functions where possible. No embedded Python, shell, web UI, Electron or Qt runtime in the final native product.
- Native OS backends: Linux /proc, /sys, netlink, appropriate systemd/PolicyKit and distro package APIs; Windows Win32, SCM, native process/memory/storage/network APIs and UAC. Use typed direct process invocation only when an external OS utility is the supported interface (e.g. distribution package manager); no shell interpolation. No platform-independent claim for unsupported features. Linux Mint 22.x XFCE X11 amd64 first; Windows 10/11 x64 second; Wayland, other Linux distros and macOS require independent adapters and tests. Native OS SDK/libraries are allowed; cross-platform system administration cannot be accomplished using the C++ standard library alone.
- Native UI design: retain Precision visual system, full navigation, global search, responsive Overview, Observatory, Forge, all approved workspaces, accessible focus/keyboard, DPI scaling and localization. Direct X11/Win32 implementations evaluated with actual native tests; Wayland requires compositor-aware protocol support and is not equivalent to X11. Do not revive rejected historical X11 previews as replacement. Keep approved Qt build available until UI and feature parity gates pass.
- Privileged helpers in C++ with scoped structured protocol, OS authorization, allowlists, explicit confirmation, secure defaults, no password storage, no automatic mutation at startup. Replace Python/Bash application logic incrementally; packaging/build tools can still use platform tooling without being runtime wrappers.

## Recovery and R1
Integration alpha39 46436b35adf9a1e6dfe0bc9e9f722107fcf58d9a; UI topic d0f15ea0ed033809a9187278e943e0e2d80d0c80 (base for R1, native Qt rendering pending). Historical successful AppVeyor native Qt build df76ac5ca220b2378f1b93c9059b70f990f48695: 74 CTest suites, actual hosted DEB generated; artifact bytes, installed upgrade and physical Mint acceptance pending. Never replace this evidence with R1 test counts.

R1 adds independent native-core CMake project, aggregate CPU and physical memory/swap parsing plus native read-only collectors. Linux bounded procfs, Windows GetSystemTimes/GlobalMemoryStatusEx source (not built/tested here); unsupported OS returns unknown, Windows swap unknown rather than guessing. Linux per-core, cache/buffers, disk/network and rest of metrics are not yet migrated. Standalone static library not linked to legacy Qt application yet. Source/test commit 2c8aff5b30112928a9940079638525d6def4c57d. All four Git blobs compared with local tested bytes:
- header dc841d00231a915f507852fc9d4f939a1c9a0a7d
- implementation 785b96dd2641a20b77ce217f569e9b43940c65f6
- CMake bc35a64c3be51e38b142597eaa4627543053a118
- tests 186bd5c10ad90ec985623c2455abe931ba31ffd9

Debian GCC 14.2.0: Release with -Wall -Wextra -Wpedantic -Werror, and separately UBSan; 1/1 CTest suite, 27/27 checks each, same tests repeated not 54 unique. Real Linux CPU/memory live checks plus malformed/overflow/counter-reset/duplicate/unknown-data fixtures. Non-sanitized static library 7012 bytes, test executable 22184 bytes, one observed test-process peak RSS 1536 KiB; ldd standard C/C++ runtime only. Not whole app footprint or comparative benchmark. Windows compiler/VM, Qt dev headers and target physical machine unavailable. No native GUI, new DEB or release.

## Migration sequence and parity gates
1. Recover exact source, build and approved UI; inventory every C++/Qt, Python and shell feature/command, public contracts and safety tests; freeze parity matrix and capture baseline CPU/RSS/startup/latency on 4 GB Mint laptop or comparable controlled VM.
2. Port metrics (per-core, memory/cache, disk and network rates, pressure, GPU/thermal), process tree/control, startup/services, scheduler, capability discovery. Compare fixture and live outputs against baseline; use bounded polling and monotonic timing, no fabricated values.
3. Port diagnostics classifiers, log readers, knowledge/outcome persistence, research adapters, evidence redaction and report engine. Preserve offline behavior, opt-in sharing and external provider consent; retain benchmark corpora and holdout acceptance.
4. Port maintenance, storage/SMART, filesystem checks, recovery/backups, package updates/repair, memory compression, cleanup, desktop/input, power, network/firewall and gaming helpers. Native permission broker, dry-run, exact plan token, revalidation, scoped changes, verification, rollback and destructive tests in disposable images. Never write mounted filesystem repair or blindly disable services.
5. Native GUI: recreate all approved pages with responsive layout, scalable fonts, keyboard/focus, accessible names, iconography, navigation and no visual regression. Native Linux/Windows backends share presentation models, not a heavy cross-platform runtime. Test minimum/normal/wide viewports and actual desktop sessions before replacing Qt.
6. Cross-platform coverage: native Windows services/startup, process/CPU/memory/disk/network, storage and updates with feature-specific gates; Linux-specific features clearly unavailable. Test Windows x64 install/uninstall, UAC and rollback, then additional distros/Wayland/macOS where support is verified.
7. Package/update: DEB amd64 and Windows installer with complete signed update manifest, pinned trust, rollback, verified dependency/package contents, version increment after accepted milestone. Preserve Linux existing signed upgrade gate. No production release without explicit owner approval.

## Next actions
Extend native metrics parity (disk/network/per-core/cache/buffers), add baseline differential tests, integrate only via isolated reviewed path. Resolve approved Qt layout branch native rendering independently. Full application rewrite is not complete. Keep baseline and all existing tests/build scripts untouched until replacement passes full parity. Record exact checkpoints and real evidence after each batch; no merge or automatic provider submission.

## Mandatory visual evidence gate — owner directive, 2026-11-28

Every SysPulse application development milestone, GUI review and installer delivery must include **at least four actual screenshots of four different implemented tabs/workspaces**, captured from the exact current compiled application under test, and shared directly in the owner-facing update. Default coverage: System Overview, Performance Observatory, Task Manager, and Startup/Services or System Tools. Rotate additional tabs to cover the changed functionality; show any materially changed screen as well. Four views of one tab, mockups, AI-generated imagery, historical screenshots presented as current, or source-only previews do not satisfy this requirement.

- Capture the full application window at readable resolution, preserving the actual rendered layout, controls, text and states. Do not cosmetically alter screenshots to hide defects. Use isolated fixtures or sanitized machine data; disclose any necessary privacy redactions and whether data is live or fixture-based.
- Record the exact source commit/build, operating system or test display, and viewport dimensions alongside the screenshot set. Screenshots of the compiled application in Xvfb or a VM are acceptable when accurately labeled; they are not physical desktop acceptance.
- Inspect all screenshots for alignment, typography, clipping, overflow, contrast, navigation consistency and disabled/confirmation states. Include compact-window and other DPI/viewport evidence when relevant, in addition to the four distinct workspaces. Correct visual defects and recapture affected screens before declaring GUI acceptance.
- Share the four images directly in the development update, not just a single screenshot or links to unseen evidence. Retain the original screenshot files and a reproducible capture record with the milestone evidence. A screenshot proves appearance only, not execution of privileged operations or complete feature parity.
- If the exact build cannot be rendered or captured, explicitly report the visual-evidence gate as blocked and do not claim GUI acceptance or substitute fabricated screenshots. Documentation-only changes need not trigger a new application build; the gate applies to application development and delivery milestones.

GUI perfection remains the first development priority until the owner accepts it; retain the approved Precision, Observatory and Forge identity. This requirement applies to both Linux and future native Windows builds and survives future chat handoffs and repository checkpoints.

## Mandatory backup and restore safety — 2026-12-03
Integrate [R69 backup policy](NATIVE_R69_BACKUP_POLICY.md) as a mandatory pre-change gate for critical operations. Native backup and recovery must be independently verified; OS restore and user-data protection are distinct. Windows System Restore and full-device recovery require future independent implementations and qualification. No unsafe in-place filesystem repair without verified device-specific protection.

R70 backup hardening: a covered mutation requires a durable pre-change snapshot record in addition to the fresh Timeshift provider snapshot. Preference-only restore requires reviewed manifest verification and a new app backup; see `docs/NATIVE_R70_DURABLE_BACKUP.md`. No claim of bare-metal or full OS recovery until real restore qualification.

## R71 offline image archive
See `NATIVE_R71_IMAGE_BACKUP.md`; preserve mandatory snapshot gates. Offline regular-image backup/restore is not full-disk disaster recovery.

## R72 offline OS tree recovery
See `NATIVE_R72_OFFLINE_TREE.md`. Keep root-only offline recovery outside the desktop broker. Neither file-level archives nor Timeshift alone establish whole-disk disaster recovery; physical imaging and boot qualification remain mandatory open gates.

## R74 interrupted offline rollback
See `NATIVE_R74_INTERRUPTED_ROLLBACK.md`; mandatory backup, independent digest, no-replay and private rescue boundaries remain binding.

## R77 critical recovery evidence
See `NATIVE_R77_CRITICAL_RECOVERY_EVIDENCE.md`. A command exit or operator acknowledgement alone cannot release a critical hold. Retain independent snapshot and package-health evidence gates and all existing owner acceptance holds.


## Superseding product scope — 2026-12-05
See [user-owned cloud backup blueprint](NATIVE_CLOUD_BACKUP_BLUEPRINT.md). Central Backup Vault and Master CI belong solely to internal repository/workspace operations; they must not gate end-user installation, updates, backup, restore or application acceptance. Independent system recovery, authenticated online updates and real desktop authorization remain required. Historical internal-vault references are not product requirements. Cloud backup development is explicitly authorized internally, without relaxing existing installation or publication holds. No cloud provider is yet live-qualified.
