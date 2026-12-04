# R92 — release-engineering checkpoint (2026-12-04)

This checkpoint changes release-operator tooling and test coverage, not the shipped R91 desktop executable. The R91 package remains an internal engineering candidate, not a recommended installation. No production signature, live native feed, Cloudflare inference, source merge or release publication occurred.

## Verified native feed distinction
The actual native updater's fixed endpoint is `https://raw.githubusercontent.com/sudipdasin/SysPulse/updates-native/`. Authenticated repository connector returned no such ref for `InRelease`. The legacy `updates-alpha` ref exists but its signed metadata states `Valid-Until: Fri, 04 Dec 2026 09:57:48 GMT`; this is a separate feed and its metadata is expired. This lookup is not a fresh production signature verification. Never redirect native updates to legacy or bypass expiry. The production signing key remains protected.

## Signing admission
`tools/build-native-update-snapshot.py` now requires a private, operator-owned GnuPG home, refuses a symlink home and checks the supplied signing fingerprint against a usable signing key in the independently pinned public anchor *before* signing. It copies and hashes that anchor in a private workspace, rechecks it before verification, and verifies both signed metadata forms. Existing immutable package checks and the 2–16 retained native package requirement are unchanged. Tests include invalid fingerprint, unsafe permissions, linked GPG home and disposable key rejected by the production path. The optional native test verifier's link now includes the EXT filesystem dependency.

## Exact full-package fixture qualification
`tests/test_exact_native_release_pair.py` takes two reviewed full DEBs, their recorded hashes and an independently trusted native build. It creates a temporary disposable signing key, builds an isolated signed native snapshot and compiles a separate test-pinned verifier from native source linked to the reviewed static library. It does not modify a production pin, install a package, invoke privileged update operations, publish or retrieve credentials. Run as an ordinary release operator. For this checkpoint:

- R90 `3.0.0~native.r90+preview1`: `7f9b57ead3947c8c543da1ef48c2857022d8dc6ab35ac0c98d4d767a676659e9`
- R91 `3.0.0~native.r91+preview1`: `af73073877734f2d341f5e725d3112338e3847c1678fc4d760c9b63746a197cb`

The exact candidate/recovery package copies, both signature forms, 13 real native verifier scenarios and the production signer refusal passed. The test-pinned verifier initially failed to link because the native library requires libext2fs; the link dependencies were corrected. Tampered archive rejection is a payload-match test separate from authenticated metadata discovery. The test is offline and cannot prove actual package installation, signed online delivery, PolicyKit reuse or target desktop operation. The older R91 GUI and full regression evidence is retained, not rerun or relabeled for R92.

## Reconciliation plan
`tools/plan-native-reconciliation.py` verifies a reviewed archive SHA-256, enumerates regular source files with Git blob SHA-1, SHA-256, byte count and executable mode, refuses unsafe paths, symlinks, privileged members, oversized data, restricted CI config and obvious credential paths. These checks are not a comprehensive secret scanner. The optional Git comparison is read-only, requires a full existing commit SHA, compares its tree using Git objects, categorizes same/added/changed/remote-only/path conflicts, and preserves remote-only files. It does not rewrite history, merge, push or resolve conflicts. Actual R91 archive: 739 source blobs verified. Synthetic Git test proves changes classified correctly, remote-only retained, worktree and ref unchanged, unsafe archives refused. Direct Git DNS remains unavailable; canonical complete tree comparison is still pending.

Example on an already authenticated, independently verified canonical Git checkout (replace the local path and pin with reviewed values):

```sh
python3 tools/plan-native-reconciliation.py /path/to/SysPulse-R91-source.zip d40e57e88fd07dd05c71e0ae46f8945a1541025d6cb6874059ebcc0a089836cb --repo /path/to/canonical-checkout --commit FULL_REVIEWED_COMMIT_SHA > reconciliation.json
```

Review differences against branch history before isolated-branch import. Do not commit generated archives, original personal scripts or private data. No automatic CI, publication, forced branch updates or destructive overwrite.

## Remaining boundaries
Cloudflare readback still shows QUOTA, QUOTA_SALT, SYSPULSE_MODE=disabled, no GEMINI_API_KEY and both routes disabled. Account Free plan is owner-confirmed. Secure owner-side secret entry and live quota and native inference qualification are not completed. AI Horde and BeaverNet, three recovery-environment cases, actual Mint PolicyKit and online signed successive native update remain open. A new native feed requires owner-signed exact canonical releases, a verified full-source reconciliation and review under the existing acceptance hold. No paid services, GitHub Actions or CircleCI activated in this checkpoint.
