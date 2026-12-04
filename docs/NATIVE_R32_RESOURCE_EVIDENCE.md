# R32: resource evidence

Read-only native C++17 additions to the existing system health report:

- Pressure Stall Information (PSI): preserve 10/60/300-second averages for CPU, memory and I/O; distinguish `some` and `full` for memory and I/O. System-level CPU `full` is undefined/zero for compatibility and is omitted. Percentages are stall time, not CPU usage or RAM utilization. No threshold automatically triggers a mutation.
- Swap inventory: parse `/proc/swaps` with a strict header, bounded record count, unique paths and valid numeric fields. Report aggregate direct `/dev/zramN` vs other entries; aliases are not classified as direct zram. No paths in output.
- Zram: enumerate bounded `/sys/block` names, collect `mm_stat` original, compressed and actual allocated bytes with overflow-safe aggregation. Data is device-level, not restricted to swap devices. Partial samples explicitly marked. Ratio uses actual allocation, not just compressed payload. No reset, swapoff, or tuning.
- Cgroup v2: read the application's current group only under the conventional complete cgroup2 mount. Validate mount identity, reject traversal and open directory components without following symlinks. Recheck membership after reading. Report `memory.current`, `memory.high`, `memory.max`, cumulative `memory.events`. Local unlimited does not rule out ancestor limits; counters do not establish current pressure. Nonconventional mounts fail closed to unknown. Never modify any cgroup.

References: https://docs.kernel.org/accounting/psi.html ; https://docs.kernel.org/admin-guide/blockdev/zram.html ; https://docs.kernel.org/admin-guide/cgroup-v2.html

This safely adapts the resource-tuning objectives of the supplied sysdiag scripts without copying hardcoded sysctl values, destructive cache removal, global process termination, or unsafe automatic repair.

R32 adds native-resource-evidence to mandatory packaging tests. AT-SPI/Orca, complete bidirectional editing, legacy parity, real Mint/PolicyKit, production signed updates and live migration/rollback remain pending.
