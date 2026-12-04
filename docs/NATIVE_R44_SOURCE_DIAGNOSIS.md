# R44 source-derived system diagnosis and learning

Baseline R43 tree b87e0caacb778ce01cfee6fae9fa37ad21d4f5d1. Native C++ only; no original script is executed or shipped. This is an engineering checkpoint, not universal repair qualification.

## Reviewed source groups and safe adaptations

| Source group | Native coverage and R44 delta | Not imported / remaining |
|---|---|---|
| Both comprehensive SysDiag suites; check_system_logs.sh | Existing bounded health, resources, hardware, storage, package, journal and reviewed maintenance; new cross-domain tuning/held-package/integrity/service audit | Whole-disk destructive cleanup, unrestricted repair, blanket permission changes and arbitrary root commands excluded |
| Weekly HDD and SSD tasks; Intel XFCE optimization | Existing scheduler, device, zram and mount evidence; new conflicting sysctl candidates and known maintenance configuration presence | Automatic cron installs, blind tuning, cache and kernel purge excluded; benchmarks remain required |
| Filesystem check/fix | R43 recovery hold, backing image analysis and verified copy-first path preserved | Never force/lazy unmount or repair a mounted device; physical offline repair qualification pending |
| Input toggle GUI | Existing pointer/device evidence, override checks, consented setting trial; improved lifecycle/transport distinction, recorded symptom outcomes | No blind disable of input devices, persistence overrides or all-device resets |
| Windows-style XFCE and Thunar | Existing desktop tool and configuration review; new compositor/theme/thumbnail evidence and GTK parse-error classifier | Full styling and profile repair not implemented; no arbitrary theme downloads or reset |
| Gaming setup; Wine installer and wrapper | Selected Wine/Lutris package presence; existing package review | Full game/prefix workflow not imported; global kills, prefix deletion, credential storage and unverified downloads excluded |
| Brave batch | Held Brave package/version evidence | No browser downgrades or disabling updates/sandbox; profile-specific diagnosis pending |
| Final diagnostic batch v2.1 | Findings represented as fixed allowlisted audit logic; architecture-aware installed state avoids false missing packages | Remaining specialized probes and physical input tests require further native integration |

Systemd sysctl candidates are not effective precedence: https://www.freedesktop.org/software/systemd/man/latest/sysctl.d.html . Local checksum verification is limited to dpkg metadata: https://manpages.debian.org/dpkg/dpkg.1.en.html . Unavailable/capped evidence is unknown. Audit does not read arbitrary config contents into reports. No hosted AI configured. Local advisory is optional, fixed loopback, exact preview plus consent; model advice is untrusted. A loopback service may itself forward data; user must verify its configuration. Source-derived audit precedes pointer hypotheses in the capped diagnostic report. It is not an exhaustive security audit.

Pointer symptom learning is a separate bounded private history with typed action slots and user-reported resolved/not-resolved outcomes, not model training or causal proof. Only the CLI guided wizard records these after verified transaction receipts and explicit user feedback; GUI exposes the history and local AI advisory, but complete GUI symptom-learning workflow is pending. Prior ineffective trials inform manual-investigation preference, never authorization. No machine identifier, raw log or arbitrary commands in pointer history. Existing cleanup learning remains separate. Maintain R43 storage hold and production update/desktop authorization hold. Current working directory remains the default for exported reports; private receipts and local history stay in protected account storage.
