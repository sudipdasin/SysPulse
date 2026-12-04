# R86 preview1 — anonymous provider intake and live network evidence

Status: internal native C++ review candidate, not a public beta. Prior R85 source retained; changes in archive_admission.cpp, intelligent_diagnosis.cpp, dashboard_x11.cpp and focused diagnostic test. Canonical continuity policy commit d5372c557274ee061c0f02027239153bda72a956.

## Source review
- Duck.ai terms prohibit automated querying: https://duckduckgo.com/duckai/privacy-terms
- Proton Lumo guest terms restrict scripted use: https://proton.me/lumo/terms
- Brave Leo browser chat is not a verified anonymous third-party API: https://support.brave.app/hc/en-us/articles/20958609786637-How-do-I-use-Brave-Leo
- helpmypc.ai guided troubleshooting concept: https://helpmypc.ai/how-to-use (no verified public inference API).
- DiagnoseMyPc Windows-specific evidence review concept: https://diagnosemypc.com/
- SystemBoy exact upstream not verified; no code imported.
- Noah for Tinkerers provides playbook and safety-harness inspiration but is AGPL-3.0 and BYOK: https://github.com/noahapp/noah-for-tinkerers. No source copied. Native review playbooks independently authored.
- Kilo: https://kilo.ai/docs/gateway/authentication ; https://kilo.ai/docs/gateway/models-and-providers ; https://kilo.ai/docs/gateway/usage-and-billing . Anonymous free models only, 200 requests/hour/IP. Fixed explicitly free Baidu ERNIE model, no paid fallback or account. Its live catalog indicated possible training use. UI disclosure expanded; fixed categories and public excerpts only.

## Live hosted synthetic-input probe (Vercel, isolated sandbox)
No owner evidence or credentials transmitted. Short-lived 1-vCPU sandbox syspulse-r86-network-check expired and was verified stopped. Billing allowance not independently verified. Kilo and Horde model catalog HTTP GETs succeeded; Stack Exchange search HTTP GET returned public results. Kilo catalog confirmed selected model `baidu/ernie-5.5-flash-preview:free` with prompt/completion pricing both zero and mayTrainOnYourPrompts=true. Three concurrent synthetic diagnostic requests: package inconsistency flagged; choose numeric read-only checks 0 (storage review), 3 (package audit).
- Kilo HTTP 200, model baidu/ernie-5.5-flash-preview:free, finish_reason stop, content {"checks":[3]}.
- OVHcloud HTTP 200, model Olala-v1.0-mini-7A1B, content {"checks":[0,3]}.
- Horde model catalog reachable, generation read timed out after 40 seconds.
Only external API probes; not packaged application end-to-end live inference. Native direct DNS remains unavailable. No shared relay, quota circumvention or resolver modification. No paid inference.

## Implementation and tests
Three concurrent provider routes; fixed third free model admission; no first-response-wins. Three-vote comparison reports degraded coverage. Seven native review playbooks linked to local flags or corroborated unknown evidence. Independent native follow-up remains read-only. No model-generated command, target, or mutation authority. Eight focused regression suites passed; diagnostic suite 30,185 assertions. Package admission, seven binary symbol ceiling checks, actual packaged X11 mouse navigation, cancellation, local diagnosis and repair catalog passed. Full regression, real three-response app run, complete typed mutation handoff, Mint desktop PolicyKit, online signed update and physical recovery qualification pending. No remote source merge or public release. No GitHub Actions or CircleCI.
