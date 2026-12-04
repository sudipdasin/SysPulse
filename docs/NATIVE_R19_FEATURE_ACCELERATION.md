# R19 — feature acceleration (internal evaluation)

Baseline: offline R18 d6ff1fc1c92a0a58dae9afb7d1fc063dba6acdbd. Preserve existing update gates and package footprint. No production publication or automatic mutation.

- Task view adds hierarchical process sorting using the existing validated processForest implementation; rejects cycles, retains original per-PID identity, supports search, and does not authorize bulk process actions. Missing parents are displayed as roots. RSS is per process, not deduplicated memory.
- Storage inventory reuses util-linux lsblk's explicit JSON/list/byte columns and the existing json-c library, with bounded input, no mount paths/serials and typed data. Rotation/discard are reported, not inferred health. Existing GNOME Disks/SMART launcher remains available; this is not an integrated SMART diagnosis.
- Health report adds contextual RAM/swap/PSI assessment and observed sysctl/zswap/zram state rather than the supplied blanket swappiness/cache pressure/compositor changes. Battery capacity/wear uses same-unit energy or charge counters from sysfs; unavailable evidence stays unknown. No settings are mutated.
- Reports integrates systemd-analyze time using a fixed, unprivileged command; missing systemd or unrecognized output is reported. Existing journalctl classifier and APT simulation retained.

Open-source reuse: util-linux lsblk (https://man7.org/linux/man-pages/man8/lsblk.8.html), systemd (https://www.freedesktop.org/software/systemd/man/latest/systemd-analyze.html), json-c (existing link), Linux procfs/sysfs and existing SysPulse GPL code. Tools are invoked as separate installed executables; no external source copied or extra runtime bundled. Local script concepts: XFCE optimizer, SSD maintenance, system log report. No blanket autoremove, log purge, disabling updates, device disable, or forced repair.
