# R31 — release fault injection and thermal diagnostics

Continues the exact R30 engineering tree. Production update and authorization acceptance remain on hold. No new runtime dependencies or trusted keys.

## Archive admission
The preflight child launcher normalizes pipe descriptors above the standard streams, explicitly clears close-on-exec on those streams, reserves bounded output storage before creating a child, and applies a monotonic deadline to both stream reading and reaping. It retains R30's byte, CPU, address-space and wall limits. A separate compile-time-only fault fixture exercises the same capture implementation with smaller limits: exact-cap acceptance, output overflow, nonzero exit, signal termination, rejected large allocation, CPU limit, open and closed stdout timeout, inherited-pipe descendant timeout, direct-child reaping and missing stdin. No arbitrary executable or limit is exposed by the installed package. This is focused child-runner evidence, not proof against every decompressor bug or a complete sandbox. The packaging version floor now rejects reuse of R30 or older versions; the required test list includes the two new suites.

## Read-only thermal evidence
Inspired by the hardware diagnostic section of supplied SysDiag v2/v3. Native sysfs collection supports Linux `coretemp` and `k10temp`, reads bounded temperature channels and compares each channel against its own reported max/critical limit. Tctl is a control reading, not assumed to be die temperature; unsupported drivers are excluded. Absent or invalid readings/limits stay unknown, contradictory limits are refused, enumeration is capped. No external sensor tool, root access, hardware identifier, cooling mutation or universal thermal threshold. The existing paginated health report and private export include the new aggregate evidence. No new automatic repairs.

References (Linux kernel ABI): https://docs.kernel.org/hwmon/sysfs-interface.html ; https://docs.kernel.org/hwmon/coretemp.html ; https://docs.kernel.org/hwmon/k10temp.html .

## Validation scope
Fresh ordinary-user packaging build and fresh full UBSan build, both 49/49 CTest suites. Focused UBSan fixture runs independently exercise thermal collection and archive resource faults. Extracted DEB passes existing ten-workspace GUI regression and normal/compact report paging/export. Physical Mint hardware, real PolicyKit, production-signed update channel, actual installation/migration/recovery, AT-SPI/Orca, full bidirectional editing and complete legacy parity remain open. No live maintenance or remote writes.
