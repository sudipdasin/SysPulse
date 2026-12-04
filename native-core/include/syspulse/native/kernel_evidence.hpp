// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/health.hpp"
#include <string>
namespace syspulse::native {
struct KernelEvidence {
    std::optional<std::uint64_t> taint;
    std::optional<unsigned> mglruMask, dirtyRatio, dirtyBackgroundRatio;
    std::optional<std::string> thp;
    std::optional<triage::Counters> rootInodes;
};
std::optional<std::string> selectedThp(std::string_view);
std::optional<unsigned> parseMglruMask(std::string_view);
KernelEvidence collectKernelEvidence();
std::string kernelEvidenceReport(const KernelEvidence&,const Inspection&);
}
