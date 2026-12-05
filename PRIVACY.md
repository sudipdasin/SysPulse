# Project privacy

Developer attribution is intentional: the package credits its developer. Repository ownership and public development activity are not confidential machine diagnostics.

Keep private computer information out of the repository:

- Do not commit personal home paths, external-drive layouts, hostnames, device serial numbers, UUIDs, private network addresses, credentials or tokens.
- Do not upload real diagnostic reports, environment files, local configuration, Wine registries, installation logs or debug traces. Use synthetic examples with generic paths.
- Review exports before sharing. Commands display real information about the computer where the app runs; reports are saved locally and are not uploaded automatically.
- Ignore rules reduce accidental staging; they do not remove files already tracked or guarantee that arbitrary filenames are protected.

Before public visibility, review the tracked files and complete Git history, branches, tags, issues, pull requests and CI artifacts. Review new contributions for private data. Publishing the source does not publish the original reference attachments or local files unless they are explicitly added or uploaded.

The initial source review used private reference scripts without copying their contents or diagnostic logs into this repository. No automatic telemetry or report-upload feature is implemented.

## Process report defaults

Task Manager's standard export omits usernames and command lines. A detailed report requires an explicit opt-in for each export and may contain local paths or secrets in arguments. Process names, PIDs, timestamps and activity metrics remain in standard reports; standard does not mean anonymous. No report is uploaded automatically.


## Startup undo data

Startup changes create owner-only undo records under the user's Tux Steward configuration directory. These records contain original desktop-entry contents and can include local paths or command arguments. Keep this directory private and do not add its contents to source control or support attachments. No startup data is uploaded automatically. Developer attribution remains intentional.

## Maintenance report defaults

Maintenance exports now require a preview before saving. Summary mode uses an allowlist of known tool names, exit codes, durations and truncation flags; it does not copy diagnostic text or command arguments. Unknown action labels become “Unrecognized task”. Full recorded details require explicit consent on each export. This is omission, not regular-expression anonymization: summaries can still reveal tool activity and outcomes. Detailed reports can include arbitrary sensitive output. Review before sharing; neither mode uploads anything. Live output and in-memory session records remain detailed so the local user can diagnose problems.

## Explicit diagnostic sharing (alpha.20 candidate)
No automatic telemetry. Optional user-initiated sharing uses a new, separate allowlist schema with three disclosure levels. Minimum sends only aggregate check counts, medium adds fixed catalog outcome IDs, maximum adds recognized audit check outcomes. No raw logs, paths, account names, hardware models, serials, network addresses or free text are included. Import discards all unapproved fields. Preview and fresh consent are required for each submission; no identity, persistent client ID or retry queue. Local export is available without network. Network providers may still observe IP/connection metadata; public repository data can persist. Relay remains disabled until an approved server-side credential, privacy/abuse review and deployment exist. Never store repository write credentials in the desktop client. No report can authorize a system change.

## Application update checks
Optional signed update checks contact the selected official repository; no diagnostic report or tracking identifier is sent. Network providers may observe connection metadata. Legacy cached-check opt-in does not silently authorize network checks. Installing a newer package requires explicit review and administrator authorization.

## Session administrator authorization
Optional per-process maintenance authorization uses the desktop's PolicyKit dialog. SysPulse never reads, stores, logs or transmits the password. The private helper accepts only seven fixed catalog actions. Closing the app or locking revokes the connection; an already authorized operation may finish. External tools and other privilege paths remain independently authorized.

## R96 optional online diagnostics

With explicit online consent, fixed seven-category status indicators and bounded advisory check IDs can be sent to approved external AI services, including the project-managed Cloudflare Workers AI Llama and Gemini gateway. Public research excerpts remain separate from model requests. No raw system logs or arbitrary user prompts are transmitted by this path. Network providers may observe and retain connection or request metadata; this is not an anonymity guarantee. Cloudflare gateway credentials remain server-side. Local diagnosis remains available without online consent or quota. Online advice cannot authorize repair or override a local safety hold.


## Planned user-owned cloud backup (owner directive 2026-12-05)
See [cloud backup blueprint](docs/NATIVE_CLOUD_BACKUP_BLUEPRINT.md). Explicitly selected, locally encrypted backups to a user's own authorized provider are separate from diagnostic sharing. No developer relay, Central Backup Vault, automatic telemetry or credential export. Store remembered authorization only via protected local credential store. This is a planned feature, not a current data transfer capability.
