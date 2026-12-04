# SysPulse R96 — AI provider qualification

**Engineering candidate** | 2026-12-04 | native AMD64 Linux Mint XFCE target

## Live results and changes

- Kilo: earlier 429 remains provider-side; native Kilo cooldown increased to one hour across app launches. No new inference retry.
- Horde: live strict-schema probe returned HTTP 404 `no_worker_supports_features`. Native now filters catalog for `response_format` capability, requests `json_object`, identifies SysPulse via X-Title and independently rate-limits catalog discovery. The changed native request is not yet live-qualified.
- BeaverNet: prior 429/timeout; retired from the active slot. No new retry.
- OVH: HTTP 200 but truncated at the 256-token test limit, rejected. Native retains 1024-token cap.
- JarvisClaw: auto/free returned glm-4-flash rather than pinned Nemotron; rejected.
- Cloudflare Workers AI Llama 3.3 70B: binding-based live tests returned exactly [3] and [0,3]; separate public advisory request returned [0,3,5] with one unknown allowed for read-only verification. All HTTP 200. No new owner key. Direct connector AI REST returned 401; the normal Worker binding succeeded.
- Gemini: initial public limited corroboration returned 502 invalid-advice. Corrected prompt exposes only established hold/flag items. Distinct live internal test with simulated Llama vote [1,2,4], local flags 2 and 4, unknown 1: real Gemini HTTP 200, returned [2,4], one upstream call. Final corrected external two-stage sequence not rerun to conserve quota.

## Contract and operational state

Exact pinned model `@cf/meta/llama-3.3-70b-instruct-fp8-fast`. New `/api/advisory` accepts consent plus seven enum states only. Relevant responses must include all local flags/holds, exclude clear states and select at most two unknowns. Public research stays separate from model requests. No raw logs or arbitrary prompts. New limited slot-4-only Gemini mode requires relevant Llama vote and existing local priorities; cannot promote unknowns. The original strict multi-provider majority for unknown findings remains. Limited corroboration is not independent multi-provider consensus or mutation authority.

Shared persistent quota across both model endpoints: 10 UTC/day global, 2/client/day. One two-stage workflow per client/day at most. Eight reservations recorded on 2026-12-04 at last readback; no resets or additional calls. Free account confirmed by owner previously; no paid subscriptions activated. Vercel free allowance not independently measured. Two short-lived test sandboxes stopped. All temporary Cloudflare qualification Workflows removed; no scheduled triggers or preview routes.

Worker: syspulse-ai-intelligence-r88, version 4caa2201-8857-41d7-92a0-d8f256962afa, deployment 73dd6a6e-b2fe-45b2-964f-91f2bc168415. Source SHA256 fe5ee2f1cd22ba3034567529a59f3421ea9c022f9c98e9e6e9f4b4eb1f7e9acf. Public review mode, ADVISORY_ENABLED=true; inherited secret bindings intact. No new user credential. Checked-in configuration disabled by default; review binary explicitly pinned. Do not run historic fresh-Worker setup against existing live service.

## Validation

Strict C++ build passed; 85/92 ordinary-account tests passed, 7 skipped; four isolated root fixtures passed, giving 89/92 unique passes, zero failures. Initial launch-directory ownership failure corrected in fixture and full serial regression rerun. Remaining real EXT repair, GRUB EFI, UEFI boot skipped. Gateway 19/19 local tests pass (mock provider transport, real SQLite adapter); seven ABI checks GLIBC <=2.38 and static C++ runtime; offline package admission passed. Extracted exact packaged GUI title, six workspaces, consent cancellation and local diagnosis/repair catalog tested; no live packaged online confirmation or mutation. DEB SHA256 3624436214fa9025488646001773767d6290922563f712234de522f3a0479c51.

## Holds

No claim of perfect AI accuracy or availability. Kilo, Horde, OVH and Jarvis remain conditional/unqualified in the latest live tests; new model is qualified on bounded fixtures only. Final external combined sequence and actual packaged native AI workflow not qualified. No source reconciliation with canonical remote tree, production signing, signed online update or actual Mint PolicyKit/recovery acceptance. No public production release or installation recommendation. No original uploaded scripts executed or newly promoted. No GitHub Actions/CircleCI triggered deliberately.
