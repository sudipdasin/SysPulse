// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <optional>
#include <functional>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <set>
#include <iosfwd>
namespace syspulse::native {
// Bounded desktop evidence; property values and raw logs are not emitted.
struct XfcePropertyEvidence {unsigned paths{},panelPluginLists{};bool complete{},panelRoot{};};
XfcePropertyEvidence xfcePropertyEvidence(std::string_view);
struct XfceSessionSignals {unsigned lines{},componentWarnings{};bool partial{};};
XfceSessionSignals xfceSessionSignals(std::string_view);
std::optional<bool> xfceBusReply(std::string_view);
struct InputSignals { unsigned debounce{}, reconnect{}, driver{}, dropped{}, lifecycle{}, themeErrors{}; };
InputSignals inputLogSignals(std::string_view);
struct InputJournalEvidence {InputSignals signals;unsigned valid{},malformed{},duplicates{};bool partial{};};
// Only MESSAGE is classified; cursors deduplicate across overlapping journal probes.
InputJournalEvidence inputJournalEvidence(std::string_view,std::set<std::string>& cursors);
std::optional<int> pointerInteger(std::string_view);
struct PointerDevice { unsigned id{}; bool touchpad{}; };
std::vector<PointerDevice> pointerDevices(std::string_view);
struct PointerProperties { std::optional<int> enabled,tapping,drag,dragLock; bool libinput{},synaptics{}; };
PointerProperties pointerProperties(std::string_view);
std::vector<std::string> inputUpdateHistory(std::string_view);
struct PointerRepair { unsigned slot{}; int before{},after{}; };
std::optional<PointerRepair> pointerRepairProposal(const std::array<std::optional<int>,3>&);
std::optional<PointerRepair> collectPointerRepair();
bool validPointerRepair(PointerRepair);
std::string pointerRepairReview(PointerRepair);
// Call only after explicit review. A timeout or failed readback is uncertain, never retried.
std::string applyPointerRepair(PointerRepair);
// Internal transaction engine; callbacks are local typed operations, never model output.
enum class PointerRepairState { Invalid, Stale, ReceiptFailed, Verified, Uncertain, Busy };
struct PointerRepairExecution {PointerRepairState state;std::string report;bool durableOutcome{};};
// Guided control flow; services are bound internally to typed local operations.
struct DiagnosisWizardServices {
    std::function<std::string(bool)> collect;
    std::function<std::optional<PointerRepair>()> proposal;
    std::function<bool(const std::string&)> save;
    std::function<PointerRepairExecution(PointerRepair)> execute;
    std::function<bool(unsigned,bool)> learn{};
};
int runDiagnosisWizard(std::istream&,std::ostream&,const DiagnosisWizardServices&);
PointerRepairExecution executePointerRepair(PointerRepair);
// A reversible, reviewed XFCE GTK theme trial; no arbitrary path or shell.
struct KeyboardRepair { unsigned slot{}; bool before{},after{}; };
std::optional<KeyboardRepair> parseKeyboardRecovery(std::string_view);
std::optional<bool> readKeyboardSetting(unsigned);
// Read-only fail-closed conflict check for the existing manual compositor control.
bool desktopBooleanRecoveryClear();
struct ThemeRepair {std::string before,after;};
bool validThemeName(std::string_view);
bool validThemeRepair(const ThemeRepair&);
std::optional<ThemeRepair> collectThemeRepair();
template<class Plan> struct DesktopRepairReview {std::optional<Plan> plan;bool reversal{};std::string message;bool originalPresent{};};
DesktopRepairReview<PointerRepair> reviewPointerRepair();
DesktopRepairReview<ThemeRepair> reviewThemeRepair();
DesktopRepairReview<KeyboardRepair> reviewKeyboardRepair(unsigned);
PointerRepairExecution executeKeyboardRepair(KeyboardRepair);
bool keepKeyboardRepair(KeyboardRepair);
std::string keyboardRepairReview(KeyboardRepair);
std::optional<PointerRepair> parsePointerRecovery(std::string_view);
std::optional<ThemeRepair> parseThemeRecovery(std::string_view);
// Explicit acceptance of the CURRENT value; does not claim symptom resolution.
bool keepPointerRepair(PointerRepair reversal);
bool keepThemeRepair(const ThemeRepair& reversal);
struct ThemeRepairExecution {PointerRepairState state;std::string report;bool durableOutcome{};};
struct ThemeRepairServices {
    std::function<std::optional<std::string>()> read;
    std::function<bool()> receipt;
    std::function<bool(const std::string&)> write;
};
PointerRepairState themeRepairTransaction(const ThemeRepair&,const ThemeRepairServices&);
ThemeRepairExecution executeThemeRepair(const ThemeRepair&);
struct GuidedPointerTrial {PointerRepair plan; std::string report; bool eligible{}, reversible{};};
std::optional<PointerRepair> reviewedPointerReversal(const GuidedPointerTrial&);
GuidedPointerTrial prepareGuidedPointerTrial(PointerRepair,const DiagnosisWizardServices&);
enum class SymptomAcceptance { Ineligible, Stale, ReceiptFailed, LearningFailed, Recorded };
SymptomAcceptance acceptGuidedPointerTrial(GuidedPointerTrial&,bool,const std::function<std::optional<int>()>&,const std::function<bool(const std::string&)>&,const std::function<bool(unsigned,bool)>&);
GuidedPointerTrial applyGuidedPointerTrial(PointerRepair);
SymptomAcceptance recordGuidedPointerTrial(GuidedPointerTrial&,bool);
struct PointerRepairOutcome {PointerRepairState state;std::optional<int> observed;};
PointerRepairOutcome pointerRepairTransaction(PointerRepair,const std::function<std::optional<int>()>& read,const std::function<bool()>& receipt,const std::function<bool(int)>& write);
struct PointerTrial {
    unsigned presses{},releases{},duplicatePresses{},unpairedReleases{},rapidRepeats{},dragMotions{};
    std::uint32_t longestHoldMs{},pressedAt{},releasedAt{};bool held{},hasRelease{};
    void press(std::uint32_t);void release(std::uint32_t);void motion(bool);
    std::string report()const;
};
std::string intelligentDiagnosis(bool pointerOnly=false,bool receiptBounded=false);
const char* diagnosticResearchUrl() noexcept;
// Fixed public tracker queries, no local data or credentials. Consent required by caller.
std::string publicIssueResearch();
struct PublicIssue {unsigned iid{};std::string title,state,url;};
std::optional<std::vector<PublicIssue>> parsePublicIssues(unsigned source,std::string_view json);
std::optional<std::vector<std::string>> parsePublicNotes(std::string_view json);
// Explicit consent for local report transfer and fixed public searches is required.
std::optional<std::string> chooseInstalledAdvisoryModel(std::string_view json,std::string_view preferred={});
std::optional<std::string> communityResearchLeads(std::string_view json);
std::optional<std::string> communityAnswerExcerpt(unsigned expected,std::string_view json);
std::string boundedAdvisoryEvidence(std::string_view report,std::string_view sources);
std::optional<std::string> hostedAdvisoryRequest(std::string_view report,std::string_view publicSources);
std::optional<std::string> hostedAdvisoryResponse(std::string_view json);
std::string publicSystemResearch();
std::string assistedDiagnosis(std::string_view reviewedReport);
// Native expert summaries never count as independent online AI votes.
using LocalPriorityReviewer=std::function<std::optional<std::string>(std::string_view)>;
std::optional<std::vector<unsigned>> admitLocalPriorityOrder(std::string_view report,std::string_view reply);
std::string localExpertReport(std::string_view report,const LocalPriorityReviewer& reviewer={});
std::string localHybridSummary(std::string_view report,bool allowLocalModel=true);
std::string offlineHybridDiagnosis(std::string_view report);

std::optional<std::string> anonymousModel(std::string_view json);
std::optional<std::string> anonymousRequest(unsigned tier,std::string_view model,std::string_view report,std::string_view sources);
std::optional<std::set<unsigned>> anonymousVotes(std::string_view json);
std::optional<std::set<unsigned>> anonymousProviderVotes(unsigned tier,std::string_view requested,std::string_view json);
inline constexpr unsigned AnonymousTierCount=5;
using AnonymousPanel=std::array<std::optional<std::set<unsigned>>,AnonymousTierCount>;
bool anonymousTierEnabled(unsigned tier) noexcept;
bool relevantProviderVote(std::string_view report,const std::set<unsigned>& vote);
struct AdvisoryCheck { unsigned id{},support{}; bool localPriority{}; };
struct AdvisoryPlan { std::vector<AdvisoryCheck> checks; unsigned accepted{}; };
AdvisoryPlan buildAdvisoryPlan(std::string_view report,const AnonymousPanel& votes);
std::optional<std::string> synthesisRequest(std::string_view report,const AnonymousPanel& votes);
bool validSynthesisReply(std::string_view envelope,std::string_view response);
bool validSynthesisEnvelope(std::string_view json);
std::optional<AdvisoryPlan> admitSynthesis(std::string_view report,const AnonymousPanel& votes,std::string_view response);
using SynthesisService=std::function<std::optional<std::string>(std::string_view)>;
struct AdvisoryResolution { AdvisoryPlan plan; bool synthesisAccepted{}; };
// Internal typed, bounded adapters. Online consent is an explicit input, never
// inferred from provider availability. The local report always remains primary.
struct AdvisoryPipelineServices {
    std::function<std::string()> research;
    std::function<std::optional<std::set<unsigned>>(unsigned)> provider;
    SynthesisService synthesis;
    std::function<std::string()> followup;
    std::array<bool,AnonymousTierCount> enabled{};
};
std::string runAdvisoryPipeline(std::string_view local,bool online,const AdvisoryPipelineServices&);

AdvisoryResolution resolveAdvisoryPlan(std::string_view report,const AnonymousPanel& votes,const SynthesisService& service);
std::string advisoryFollowupReport(std::string_view before,std::string_view fresh,const AdvisoryPlan& plan);
std::string anonymousConsensus(std::string_view report,const AnonymousPanel& votes);
std::string advisoryResolutionReport(std::string_view report,const AnonymousPanel& votes,const AdvisoryResolution& resolution);
bool validAdvisoryModel(std::string_view);
std::optional<std::string> advisoryRequest(std::string_view model,std::string_view reviewedReport);
std::optional<std::string> advisoryResponse(std::string_view json);
}
