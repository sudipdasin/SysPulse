# Native workspace tooling repair — 2026-11-29

Scope: repository/development infrastructure only. No application feature, package, signed feed, hosted CI or release changes. Canonical native integration baseline for this repair: `df5205a4539ffeab2ed38ebe16d01fe202a057ef`, complete source tree `40ccf6a22cd641cf306746d259b920ed3ffee3a4`, native-core tree `4a2207dec564aff887ec5218915804b2dca44392`. The local recovered baseline exactly matched both trees; strict Git object checks and the previous recovery bundle checksums passed. The native subtree is intentionally unchanged by this tooling repair.

## Branch reconciliation
Rechecked 167 remote refs (163 distinct tips) before creating this maintenance branch; scanned all 533 commits reachable from the reconciled baseline. 153 branch tips were reachable, 14 were not. The latter match the previously documented isolated histories: six legacy benchmark/desktop/boost variants, two signing infrastructure branches, two historical Qt variants, one historical web variant, one diagnostic relay and two unrelated release/feed histories. See [the earlier audit](WORKSPACE_RECONCILIATION_20261129.md) for the exact refs, hashes and changed-file decisions. These are not unresolved conflicts in the active native branch. Their unique source changes are not certified merged, and they must not be force-merged or deleted. Preserve main, Alpha39, AppVeyor and signed feed refs. Only the active native integration branch receives the validated maintenance changes. No new product work was undertaken.

## Repaired developer tools
- `tools/recover-integration-workspace.py`: existing Alpha39 mode retained for historical consumers. Use `--native` explicitly for the active integration branch. New optional `--tree` and `--native-tree` pins; verify reviewed commit and source trees before checkout. Existing destination, local edits and symlinks refused. Strict Git integrity checks.
- `tools/transfer-integration-bundle.py`: `--native` on both export and import selects the active integration ref rather than Alpha39. Retains exact single-ref, complete-history, no-overwrite bundle checks. Never use this canonical-history path for a synthetic snapshot.
- Offline synthetic snapshot recovery: `--native --offline-bundle` requires reviewed SHA-256, root/native tree and local snapshot commit pins; imports the reviewed `repair/full-workspace` ref, verifies the bundle and tree before checkout and creates no remote. Never push synthetic snapshot history into GitHub.
- `tools/ci/test-native-workspace.py`: run in a clean ordinary-user checkout, preferably disposable account/VM; fresh external output directory; strict Release/UBSan, required test-inventory floor, mandatory X11 smoke and Cairo link, JUnit failure/skip/disabled detection, source integrity before/after. No package installation, privilege acquisition or publication. Default one compile job (two optional for limited-memory systems). The earlier `tools/test-native-core.sh` is a legacy four-suite component test, not the current complete native gate.

## Commands (ordinary user; independently verify pins first)

Canonical online checkout, when Git networking is available:

```bash
python3 tools/recover-integration-workspace.py create /path/to/new-checkout FULL_REMOTE_COMMIT --native --tree ROOT_TREE --native-tree NATIVE_TREE
python3 tools/recover-integration-workspace.py check /path/to/new-checkout FULL_REMOTE_COMMIT --native --tree ROOT_TREE --native-tree NATIVE_TREE
```

For real canonical Git history transfer (not synthetic local recovery history):

```bash
python3 tools/transfer-integration-bundle.py export canonical.bundle FULL_REMOTE_COMMIT --native
python3 tools/transfer-integration-bundle.py import canonical.bundle /path/to/new-checkout FULL_REMOTE_COMMIT --native
```

For the previously issued full-workspace offline bundle, verify its independently recorded SHA-256 and use its local snapshot commit and exact tree pins (not the remote commit ID):

```bash
python3 tools/recover-integration-workspace.py create /path/to/new-checkout LOCAL_SNAPSHOT_COMMIT --native --offline-bundle SysPulse-full-workspace.bundle --bundle-sha256 BUNDLE_SHA256 --tree ROOT_TREE --native-tree NATIVE_TREE
```

Use the same arguments with `check` for verification. The source bundle accompanying the recovery checkpoint retains all offline branch heads; the recovery utility restores the selected snapshot lineage. Keep the original bundle as history evidence. Do not delete or overwrite a working directory on failure.

Run the complete local native gate from the reviewed checkout (use a new, external output path every time):

```bash
python3 tools/ci/test-native-workspace.py /path/to/new-build-evidence --mode both --jobs 1
```

The gate retains build logs and inventory/JUnit evidence in that directory. Dependencies must be installed by the operator; it does not install packages. A failed or interrupted run is not a pass. If a tool session interrupts compilation, retain the logs and resume the underlying reviewed CMake build, run CTest, verify inventory and record the interruption, or rerun in a fresh output directory. Never waive missing tests.

## Validation and limits
Recovery tests: 27/27 (including original 13); transfer tests: 16/16 (including original 12); gate-inventory and result-parser tests: 11/11. Actual full recovered bundle restored and rechecked under an ordinary account, with no configured remote. Fresh ordinary-user strict Release compilation finished after execution-limit interruption/resumption; 29/29 CTest suites, complete JUnit inventory and Cairo dependency independently verified. A fresh ordinary-user UBSan build completed through the new gate: 29/29 CTest suites, no skips or disabled tests, complete JUnit inventory and Cairo dependency verified. Both existing exact-native-tree Release and UBSan builds also reran 29/29. Full selected legacy offline suite passed with one expected installed-catalog fixture skip. Legacy full Qt configure remains blocked by absent Qt5 development files; direct Git DNS remains unavailable in this container. Do not treat a successful offline restore as a repair of the container network or a complete legacy GUI build. Native source synchronization is achievable through verified content-addressed transfer while DNS is unavailable. Owner update/authentication hold is unchanged. No product or release readiness claim.
