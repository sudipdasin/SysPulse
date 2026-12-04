# SysPulse R91 — evidence integrity and release readiness

**Date:** 2026-12-04. **Build:** 3.0.0~native.r91+preview1, AMD64. Internal engineering candidate only. The prior installation acceptance hold is unchanged.

## Completed engineering milestones

1. Native triage status matching uses token boundaries and known field separators for composite root-capacity, service, memory and graphics rows. Review and hold take precedence over unknown and clear. Repeated category rows cannot suppress a previously encountered hold. This is conservative interpretation of native report text, not an independent proof of hardware health or a fully typed collection pipeline.
2. JarvisClaw admission now requires the exact previously qualified `nvidia/nemotron-3.5-bolt` response model and `auto/free` request. Model changes require renewed qualification. The report names all five anonymous services and does not imply independent upstream operators.
3. When an advisory plan has checks, the application obtains a fresh read-only whole-system sample, compares states, identifies newly flagged evidence and explicitly invalidates stale online suggestions when the evidence changes. Previous local priorities remain for review. No mutation or automatic clearing of persistent holds is authorized. This comparison is explanatory, not a newly qualified autonomous repair executor.
4. Both CLI online-diagnosis aliases use whole-system indicators; consent text discloses potential training use and broader scope. The GUI explains that comparison is advisory only.
5. Recovery and release audit: direct Git DNS failed. Authenticated GitHub connector verified the canonical head `dc016a7e17bb9086063d1898a784d7c58c7a291e`; native CMake and dashboard blobs differ from the local candidate, while the intelligent diagnosis, archive admission, online cooldown and Cloudflare gateway source paths were not found at that ref. This is a targeted divergence audit, not a complete tree or branch reconciliation. No native source was overwritten remotely. A six-file patch was applied successfully to a clean R90 extraction, and all resulting SHA-256 hashes match the tested sources. Generated Python cache files excluded from handoff.
6. Alpha `InRelease` metadata retrieved from the existing repository branch has `Valid-Until: Fri, 04 Dec 2026 09:57:48 GMT` (15:27:48 IST). The metadata is expired at this checkpoint. This inspection is of the published metadata text, not a new independent signature verification or successful update. Beta/stable ref lookups returned not found. Do not renew with test keys or bypass expiry; owner-controlled signing remains necessary.
7. Cloudflare metadata recheck: deployed dedicated Worker `syspulse-ai-intelligence-r88`, `QUOTA` and `QUOTA_SALT` bindings present, `SYSPULSE_MODE=disabled`, public and preview routes disabled. Gemini secret absent. No new deployment or billing change, live quota transaction, or inference claimed. Existing owner Free-plan confirmation retained.

## Verified results

- Debian 13 amd64 isolated container, not actual Mint desktop. Strict compiler warnings (`-Wall -Wextra -Wpedantic -Werror`, Release `-O1 -UNDEBUG`) and static libstdc++/libgcc linking. Initial test compilation failed because a new test variable collided with an existing name; corrected, full build succeeded.
- Ordinary-account CTest: 84 passed, 7 skipped, 0 failed, 91 registered. Four isolated root offline tree/rollback/interrupted rollback/restored userspace tests passed. 88 unique passes out of 91; remaining skips real EXT repair, GRUB EFI and UEFI boot. Diagnostic suite 30,235 assertions; whole-system and guarded repair suite 4,324 assertions (part of the regression inventory, not extra independent test suites).
- Gateway local Node tests 11/11 passed using existing real SQLite adapter and simulated cloud/provider calls.
- Seven binary compatibility checks passed (GLIBC ceiling 2.38 and no external libstdc++). Exact full DEB passed offline admission as ordinary user. SHA-256 `af73073877734f2d341f5e725d3112338e3847c1678fc4d760c9b63746a197cb`.
- Packaged X11 GUI launched as ordinary test user, actual title and six workspaces visually reviewed. Consent opened/cancelled, local diagnosis and repair catalog captured. Initial harness assumed incorrect height; corrected to actual window geometry. No confirmed online request, privileged operation or real Mint acceptance.
- Reviewed source intake ledger and existing SysDiag maintenance patterns; no new intake ID promoted, original scripts not run or redistributed. No GitHub Actions, CircleCI, paid services, release or production activation.

## Remaining gates

Secure Gemini secret provisioning, live Cloudflare quota and inference qualification, Horde and BeaverNet response qualification, end-to-end native AI workflow, full repository reconciliation, owner-signed fresh canonical native update metadata and successive actual upgrade, genuine Mint XFCE PolicyKit session authorization, physical/recovery VM tests. Keep the release acceptance hold. R91 changes advisory reliability and review, not unrestricted autonomous repair.
