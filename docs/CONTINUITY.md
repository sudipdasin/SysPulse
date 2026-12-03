> **Owner-confirmed Vercel usage — 2026-12-03:** The owner explicitly stated “vercel usage is fine, add to blueprint.” Vercel is approved for routine scoped development, isolated Linux builds, testing and source recovery across authorized projects. Treat the statement as current owner confirmation of acceptable routine usage, not a numerical quota reading or unlimited future capacity. The known billing endpoint HTTP 404 `costs_not_found` alone is not a reason to repeatedly stop work or ask the owner to reconfirm usage; use available plan/usage evidence and bounded jobs with existing free-only controls. Escalate only a concrete quota, cost, permission, scope or safety problem, or an inability to establish that a proposed job cannot incur charges. Preserve free-only operation, no paid upgrades/overages, project isolation, verified cleanup, and all existing acceptance gates. GitHub Actions, CircleCI and TinyFish remain disabled.

# SysPulse continuity and migration correction

The established SysPulse 3.0.0-alpha.2 Qt code lives at https://github.com/sudipdasin/tux-steward/tree/0105b57667f79129765c56e3f1654cd91c42cf3a . The separate X11 previews in this repository are historical experiments, not the approved product. Stop their development. Preserve their history without making them the release path. The canonical repository remains SysPulse. Existing Tux Steward repository is read-only for this migration.

## Preserve
Precision white/crimson style, Observatory performance tabs, Forge startup/service tables, persistent sidebar, global search, overview, storage, network, desktop, security, schedules, recovery, reports, experimental and settings pages. Use the existing Qt action catalog, bounded runner, reviewed PolicyKit actions, health/report dialogs and process controls. Preserve all inherited capabilities and tests. No arbitrary root shell or stored password.

## Implement within existing panels
- Desktop: settings, appearance, input, power, login/display managers.
- Storage/recovery: disk and partition management, SMART, offline filesystem repair and data recovery with separate recovery target; Timeshift and personal backups.
- Management: users/groups, printers, drivers, services and startup; platform-specific capabilities.
- Performance: measured memory/zRAM optimization, reversible changes, cache preview; no blind cache dropping.
- Software/security/network: package and OS updates, package repair, software manager, network and firewall; least privilege, explicit authorization.
- Diagnostics: classify actual evidence, unknown state on missing probes; plan/preview, backup, execute, verify and rollback where supported; do not claim repair on command exit alone.
- Update: signed complete bundle or distribution package via authenticated release channel, not only one binary; preserve installed app and verify rollback. Real target tests required.

## Gates
Import source and tests from pinned revision with required license/attribution, excluding raw attachments, secrets, private machine data, backups and CI configs. Use small isolated branches; no GitHub Actions/CircleCI, no paid resources. Run full native Qt build, existing CTest regression suite, offscreen and XFCE VM tests on target compatible distro; verify packaging and in-app update before release. Do not merge incomplete or untested migration into main. No new UI direction. Previous X11 previews are not a substitute. Update intake report and manifest after verified integration.

## Current native GUI direction — subsequent owner instruction

The historical Qt-only migration direction above is superseded by the later owner-approved framework-free native C++ rewrite on `integration/native-functional-parity`. Preserve Alpha39 as the functional oracle, not the new runtime target. The current GUI-first acceptance rules in the native rewrite blueprint and UI specification govern subsequent work.


## Mandatory visual evidence gate — owner directive, 2026-11-28

Every SysPulse application development milestone, GUI review and installer delivery must include **at least four actual screenshots of four different implemented tabs/workspaces**, captured from the exact current compiled application under test, and shared directly in the owner-facing update. Default coverage: System Overview, Performance Observatory, Task Manager, and Startup/Services or System Tools. Rotate additional tabs to cover the changed functionality; show any materially changed screen as well. Four views of one tab, mockups, AI-generated imagery, historical screenshots presented as current, or source-only previews do not satisfy this requirement.

- Capture the full application window at readable resolution, preserving the actual rendered layout, controls, text and states. Do not cosmetically alter screenshots to hide defects. Use isolated fixtures or sanitized machine data; disclose any necessary privacy redactions and whether data is live or fixture-based.
- Record the exact source commit/build, operating system or test display, and viewport dimensions alongside the screenshot set. Screenshots of the compiled application in Xvfb or a VM are acceptable when accurately labeled; they are not physical desktop acceptance.
- Inspect all screenshots for alignment, typography, clipping, overflow, contrast, navigation consistency and disabled/confirmation states. Include compact-window and other DPI/viewport evidence when relevant, in addition to the four distinct workspaces. Correct visual defects and recapture affected screens before declaring GUI acceptance.
- Share the four images directly in the development update, not just a single screenshot or links to unseen evidence. Retain the original screenshot files and a reproducible capture record with the milestone evidence. A screenshot proves appearance only, not execution of privileged operations or complete feature parity.
- If the exact build cannot be rendered or captured, explicitly report the visual-evidence gate as blocked and do not claim GUI acceptance or substitute fabricated screenshots. Documentation-only changes need not trigger a new application build; the gate applies to application development and delivery milestones.

GUI perfection remains the first development priority until the owner accepts it; retain the approved Precision, Observatory and Forge identity. This requirement applies to both Linux and future native Windows builds and survives future chat handoffs and repository checkpoints.

## Owner-directed consolidated diagnostic and test delivery (2026-12-03)

When owner-device diagnosis or testing is required, deliver one standalone, downloadable Bash batch script (`.sh`) for the entire batch rather than multiple scripts, archives, manual commands or separate provisioning steps. Combine environment checks, diagnostics, regression tests and evidence collection in a single run; embed any small helper logic and use existing installed tools where possible. Provide a short run instruction, visible progress and a single timestamped, locally saved report (or evidence bundle if necessary) to return. Default to read-only diagnostics and non-destructive tests, run without root where possible, clearly record failures and skips, and never store passwords, expose secrets, automatically upload private evidence, install dependencies or make destructive changes without explicit approval. VM-only or physical recovery qualification must retain its isolation and authorization gates; identify unsupported checks instead of running them on the owner's live system. Do not create a new application version, multi-file lab kit or elaborate release workflow solely to deliver routine owner diagnostics/testing. This is a delivery convention, not a waiver of the native C++ application architecture or release gates.
