// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/runtime.hpp"
namespace syspulse::native {
enum class TaskSort { Pid, Cpu, Memory, Name, Tree };
struct TaskRow {Process process;std::optional<double> cpuPercent;std::optional<std::uint64_t> rssBytes;unsigned depth{};bool contextOnly{};};
struct TaskView {std::vector<TaskRow> rows;bool partial{};};
TaskView buildTaskView(const Inspection& before,const Inspection& after,double seconds,std::uint64_t ticksPerSecond,std::uint64_t pageBytes);
std::vector<TaskRow> filterTasks(const TaskView&,std::string_view search,TaskSort sort);
std::optional<std::size_t> taskRowIndex(const std::vector<TaskRow>&,const std::optional<Process>&);
// Frozen samples are inspection-only; actions require a unique live identity.
bool taskReviewable(const std::vector<TaskRow>&,const std::optional<Process>&,bool frozen);
struct TaskCursor {std::optional<Process> selection;std::size_t page{};};
TaskCursor reconcileTaskCursor(const std::vector<TaskRow>&,const std::optional<Process>&,std::size_t page,std::size_t rowsPerPage=10);
enum class TaskMove {Up,Down,PageUp,PageDown,First,Last};
TaskCursor moveTaskCursor(const std::vector<TaskRow>&,const std::optional<Process>&,std::size_t page,TaskMove,std::size_t rowsPerPage=10);
std::optional<Process> retainTaskSelection(const TaskView&,const std::optional<Process>& selected);
}
