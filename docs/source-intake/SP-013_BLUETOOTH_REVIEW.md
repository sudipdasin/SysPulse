# SP-013 — Bluetooth diagnosis and controlled recovery

**Source:** owner-supplied `bt-fix.sh`  
**Intake:** reviewed user reference; never executed  
**Target:** Linux Mint XFCE / BlueZ  
**Implementation branch:** `dev/alpha39-bluetooth-repair`  
**Status:** source and focused regression tests added; native build, CTest and physical target acceptance pending.

## Review findings

1. `rfkill list all | grep blocked` scans every radio. A Wi-Fi or other radio block can trigger the Bluetooth-unblock path. SysPulse instead queries the Bluetooth type explicitly and reports both software and hardware block state.
2. `rfkill unblock bluetooth` clears only a software block. A hardware block remains and requires the physical switch or firmware control.
3. The source uses command substitutions whose `grep` may return no match under `set -e`; missing `Powered`, `Trusted`, `Paired` or `Connected` fields can terminate the script unexpectedly.
4. Every known device is trusted automatically. That broad authorization is not safe; SysPulse only lists paired devices and leaves per-device trust and connection to the existing Blueman manager.
5. The persistent system-wide `bt-agent.service` registers a `NoInputNoOutput` pairing agent. It is not an auto-connect daemon and does not issue `default-agent`; keeping an extra system-wide agent registered can overlap with desktop-session pairing-agent handling and changes the available pairing capability if selected. It is not installed.
6. The boot-time `bt-restart-fix.service` restarts Bluetooth without checking the device or failure state and interrupts active links. It is not installed. A deliberate restart remains available in the existing Services manager with its existing review and authorization.
7. `AutoEnable` is documented by upstream BlueZ as true by default. SysPulse reads an explicit `[Policy]` override and does not rewrite `/etc/bluetooth/main.conf`.
8. BlueZ 5.83–5.86 issue reports describe particular device/profile combinations, not a universal version regression. SysPulse reports the installed version but does not automatically restart, downgrade or change audio profiles.

## Integrated native scope

The Network workspace now has a dedicated Bluetooth tab backed by the existing Toolbox and fixed-command execution path.

Read-only checks:
- Bluetooth-specific rfkill state, with soft and hard block distinction.
- Bluetooth service active state.
- BlueZ client version.
- Available adapters and selected adapter properties.
- Separate paired, trusted and currently connected device inventories; all are read-only.
- Bounded Bluetooth service warnings from the current boot.
- Explicit `[Policy]` AutoEnable configuration; unset means the documented BlueZ default applies.

Reviewed changes:
- Clear only the Bluetooth software block through the existing administrator-session broker.
- Request power-on of the default adapter through the user's BlueZ session.

Existing functionality reused:
- Management → Services for a deliberate `bluetooth.service` restart.
- Network → Network tools → Blueman for individual pairing, trust and connect.
- Existing local Reports and explicit detailed-export consent.

No shell execution, arbitrary MAC argument, package installation, global config mutation, auto-trust, persistent root agent, forced service restart, boot-time workaround or automatic downgrade is introduced.

## Upstream references

- [BlueZ bluetoothctl documentation](https://github.com/bluez/bluez/blob/master/doc/bluetoothctl.rst) — controller, device and agent commands.
- [BlueZ main.conf](https://github.com/bluez/bluez/blob/master/src/main.conf) — AutoEnable documented default.
- [Linux kernel rfkill documentation](https://wireless.docs.kernel.org/en/latest/en/users/documentation/rfkill.html) — radio-specific soft and hard block behavior.
- [BlueZ issue #1570](https://github.com/bluez/bluez/issues/1570) — A2DP startup report on BlueZ 5.83/5.84 with a specific Fedora/KDE setup.
- [BlueZ issue #1743](https://github.com/bluez/bluez/issues/1743) — separate BlueZ 5.84 headphone disconnect report.
- [BlueZ issue #1992](https://github.com/bluez/bluez/issues/1992) and [#2280](https://github.com/bluez/bluez/issues/2280) — specific BlueZ 5.86 A2DP role/profile reports.

## Verification still required

- Build the full native Qt application from the exact topic commit.
- Run `syspulse-core`, `syspulse-admin-session` and `syspulse-shell` tests, then the full CTest registry.
- Exercise absent adapter, missing BlueZ tools, no journal permission, soft block, hard block, powered-off adapter and multiple adapters using synthetic fixtures or a disposable VM.
- Verify administrator approval and session reuse for the fixed rfkill action.
- Verify the physical Linux Mint 22.3 XFCE target with real Bluetooth hardware and audio devices.

Do not mark SP-013 complete or release-qualified until these checks pass.
