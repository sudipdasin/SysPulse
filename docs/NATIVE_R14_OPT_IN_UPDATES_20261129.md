# Native R14 opt-in updates and release-channel tooling — 2026-11-29

Base canonical commit 198fd82c8203deac167653b4035470119c60e9e6, native tree 4a2207dec564aff887ec5218915804b2dca44392. The recovered full offline source tree was 7aeb7d50957e674fd92fd3774d78291c8b1e6cc0. Development branch uses reconstructed local history; do not push that history as canonical.

- Real Reports workspace has an explicit automatic signed discovery toggle. Off by default; private ordinary-account marker (0600), no link following, bounded data, no environment HOME trust, malformed preference fails closed. On startup after 10 seconds and thereafter every six hours while the application is visible and idle. Manual checking remains available. Automatic check does not prevent workspace navigation or replace the report. Results are deferred during reviewed actions and discarded if opted out. Existing read-only discovery and independent root-side install validation unchanged. No automatic installation, elevation or maintenance. A check already in flight can finish; close waits for completion. Per-process monotonic schedule, not a system service or cross-process schedule.
- Native signing tool tools/build-native-update-snapshot.py generates a flat native Suite with two or more exact amd64 DEBs, including preceding recovery version(s), signed index digest and seven-day validity. Verifies both signatures with the pinned owner public key before materializing the output. Does not publish or install. Owner key must be supplied through the operator's protected local GPG keyring; never upload private keys. Disposable test key overrides are internal test-only, absent from production CLI. Package builder now rejects noncanonical native versions and reissuing R13 or older. It requires the new scheduler CTest suite.
- Strict Release and UBSan: 30/30 CTest each under a disposable ordinary user. Actual private preference test: 35 assertions. Ordinary-user Xvfb actual GUI: default off, opt-in, restart persistence, automatic result with source-build refusal, navigation, disable, manual check. Signing builder: two unittest methods, multiple invalid-input subtests, real GPG signatures with ephemeral disposable key, production trust refusal, and exact native C++ verifier compiled with disposable test pin accepts generated two-version feed. Package builder rejected R13 reuse, non-native version and noncanonical version. No actual production update or package installation. No new DEB built. Existing R13 acceptance hold remains.

Current limitations: production signed native feed absent, real Mint PolicyKit session not verified, automatic rollback not implemented, actual target and owner acceptance pending. One initial GUI fixture reused a home containing a cache and correctly refused; fresh registered home passed. CTest initially could not write root-owned testing directory; fixed test-directory ownership and reran. No GitHub Actions, CircleCI, hosted CI, paid infrastructure or production publication.

## Operator signing preparation (not publication)
Run as an ordinary user in an operator-owned output parent, only after release admission. Supply independently verified SHA256 and exact versions for at least the candidate and every supported preceding recovery package. Use the existing protected signing key, not a disposable one:

```sh
python3 tools/build-native-update-snapshot.py \
  --package PREVIOUS_VERSION PREVIOUS_SHA256 /path/to/previous.deb \
  --package CANDIDATE_VERSION CANDIDATE_SHA256 /path/to/candidate.deb \
  --fingerprint OWNER_SIGNING_FINGERPRINT --gnupg-home /protected/keyring \
  --inspector /trusted/source-build/syspulse-inspect \
  --output /trusted/new-native-snapshot
```

Verify the exact immutable artifacts and authorization/upgrade on the real desktop before releasing. Never reuse the legacy feed as native source. No changes to existing release keys or feed refs.
