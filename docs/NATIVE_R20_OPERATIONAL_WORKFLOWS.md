# R20: routine maintenance is operational, not experimental

Owner policy: routine supported cleaning, repair, optimization, startup and service actions belong in their normal modules. A mutation is not automatically experimental. Experimental means genuinely unfinished, high-risk or not sufficiently validated capability. Review, prerequisites, authorization and verification are independent of that classification. No global experimental mode is required for the native application.

The older Qt reference source (`src/syspulse_toolbox.cpp`, `src/syspulse_window.cpp`, `src/window.cpp`) still uses `tool.changes` as a maintenance/experimental partition. It is not the native C++ X11 runtime shipped by this DEB; it remains preserved as a historical functional reference. Do not confuse the legacy launcher with `/usr/bin/syspulse-native-preview`.

## Native R20 changes
- Overview directly links to the normal repair/optimization workspace.
- Routine package repair, upgrades, cache cleaning and root TRIM controls are reachable without a prior preview. The first click opens the matching reviewed preview, not the mutation. A successful fresh preview enables a separately reviewed apply action, with visible guidance. Failed or expired preview cannot authorize apply.
- Routine package dependency check, configure pending packages, reviewed APT refresh and no-removal repair/upgrade, cache cleanup, process end, startup toggle, service start/stop/restart, root TRIM, zswap, Wi-Fi and power profiles, offline ext filesystem repair remain normal operations with existing safeguards.
- Reuse XFCE's fixed `xfconf-query` interface (ordinary user) for compositor status, enable and disable. No arbitrary property, create flag or root execution. Existing property required. Read-back validates requested true/false; missing service or property reports unavailable.
- Reuse systemd's distribution-provided `fstrim.timer` for status and reviewed enable/start or disable/stop. Only the exact fixed timer is permitted through the restricted native broker. Persistent timer can trigger a missed scheduled TRIM. No custom unit creation or arbitrary timer mutation. Read-back checks load, enabled and active state; status mismatch is reported, not retried.
- No shell interpolation, arbitrary root command, or relaxed update trust. Original owner signing pin retained. No direct firmware flashing, online mounted filesystem repair, arbitrary root cleanup, or experimental auto-tuning added.
- No separate experimental feature gate added to native UI. Future genuinely experimental modules should be explicit, opt-in, isolated and not substitute for normal repairs.

## Validation boundaries
Strict Release 36/36, including existing real ordinary-user action fixtures and new routine routing, fixed-command and read-back parser tests. Static C++ runtime relink, same tests rerun. Internal DEB assembled from that tested build using the package template and compatibility checks; a fresh independent packaging-script build and UBSan run are not claimed in this batch. Actual ordinary-user X11 GUI navigation/review/cancellation tested. XFCE configuration daemon and systemd boot unavailable in test environment; no live compositor or fstrim timer changes tested. Existing production signing, live update and actual PolicyKit acceptance hold remains unchanged. No remote push or host package changes.
