# R113 online release-channel acceptance hardening

Four exact R110-R113 DEBs and the native runtime are unchanged. The read-only verifier requires the expected full commit, exact remote tree inventory, file modes, Git blob hashes, package SHA-256 and agreement between the immutable commit and mutable updater branch. It rejects redirects, revalidates signatures and predecessor retention, and rechecks the branch tip.

36/36 checks passed: 24 prior signed-release checks plus 12 readback checks using real local Git commits and signed exact-package snapshots with substituted HTTP transport. This is not actual online GitHub publication. Production trust rejects test keys. No application installation or production signing occurred. HTTPS/DNS and physical desktop acceptance remain unqualified.

Central Vault remains transfer-disabled and lacks the enrolled owner verification key and source-reader bindings. No named SysPulse backup release was found. Independent encrypted backup and restore remain required before canonical merge. Direct GitHub DNS failed in the build environment; pkexec and actual XFCE authentication were unavailable.

Run the production readback CLI from the release kit containing its pinned release-train.json; this repository contains a copy under docs/R113_RELEASE_TRAIN.json. Test runner accepts the release kit directory as its second argument.
