// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/task_view.hpp"
#include <algorithm>
#include "syspulse/native/gui_edit.hpp"
#include <cmath>
#include <charconv>
#include <map>
#include <set>
#include "syspulse/native/health.hpp"
namespace syspulse::native {
namespace {
std::string lower(std::string_view s){return guiCasefold(s);}
}
TaskView buildTaskView(const Inspection& before,const Inspection& after,double seconds,std::uint64_t ticks,std::uint64_t page){TaskView out;out.partial=!after.processAvailable||after.processTruncated;if(after.processes.size()>4096||before.processes.size()>4096){out.partial=true;return out;}std::map<std::uint32_t,const Process*> old;std::set<std::uint32_t> ambiguous,seen;for(const auto& p:before.processes)if(!old.emplace(p.pid,&p).second)ambiguous.insert(p.pid);for(const auto& p:after.processes)if(!p.pid||!seen.insert(p.pid).second){out.partial=true;return out;}for(const auto& p:after.processes){TaskRow row{p,{},{}};if(page&&p.rssPages&&*p.rssPages<=UINT64_MAX/page)row.rssBytes=*p.rssPages*page;if(ticks&&seconds>0&&seconds<=30&&std::isfinite(seconds)&&!ambiguous.count(p.pid)){auto i=old.find(p.pid);if(i!=old.end()){auto rate=processTicksPerSecond(*i->second,p,seconds);if(rate){const double v=*rate*100/static_cast<double>(ticks);if(std::isfinite(v))row.cpuPercent=v;}}}out.rows.push_back(std::move(row));}return out;}
std::vector<TaskRow> filterTasks(const TaskView& view,std::string_view search,TaskSort sort){
    std::vector<TaskRow> out;if(search.size()>128||view.rows.size()>4096)return out;const auto query=lower(search);
    std::set<std::uint32_t> seen;for(const auto& row:view.rows)if(!row.process.pid||!seen.insert(row.process.pid).second)return {};
    // An explicit PID query never matches another PID by substring.
    const bool exactPid=query.rfind("pid:",0)==0;std::uint32_t pid=0;
    if(exactPid){const auto value=std::string_view(query).substr(4);if(value.empty()||value.size()>10)return {};const auto parsed=std::from_chars(value.data(),value.data()+value.size(),pid);if(parsed.ec!=std::errc{}||parsed.ptr!=value.data()+value.size()||!pid)return {};}
    auto matches=[&](const TaskRow& row){return exactPid?row.process.pid==pid:query.empty()||lower(row.process.name).find(query)!=std::string::npos||std::to_string(row.process.pid).find(query)!=std::string::npos;};
    auto cleanRate=[](TaskRow& row){if(row.cpuPercent&&(!std::isfinite(*row.cpuPercent)||*row.cpuPercent<0))row.cpuPercent.reset();};
    if(sort==TaskSort::Tree){
        std::vector<Process> processes;std::map<std::uint32_t,const TaskRow*> rows;
        for(const auto& row:view.rows){if(!rows.emplace(row.process.pid,&row).second)return {};processes.push_back(row.process);}
        if(!processForest(processes))return {};
        // A parent PID reused after its child started cannot identify the original parent.
        for(auto& p:processes){auto it=rows.find(p.parent);if(it!=rows.end()&&p.startTicks&&it->second->process.startTicks>p.startTicks)p.parent=0;}
        auto forest=processForest(processes);if(!forest)return {};
        std::map<std::uint32_t,std::vector<std::uint32_t>> children;std::map<std::uint32_t,std::uint32_t> parents;
        for(const auto& node:*forest){children[node.parent.value_or(0)].push_back(node.pid);parents[node.pid]=node.parent.value_or(0);}
        std::set<std::uint32_t> direct,visible;
        for(const auto& [pid,row]:rows)if(matches(*row)){direct.insert(pid);for(auto at=pid;at&&visible.insert(at).second;at=parents.at(at)){} }
        std::vector<std::pair<std::uint32_t,unsigned>> stack;for(auto i=children[0].rbegin();i!=children[0].rend();++i)stack.emplace_back(*i,0);
        while(!stack.empty()){const auto [pid,depth]=stack.back();stack.pop_back();if(!visible.count(pid))continue;auto row=*rows.at(pid);cleanRate(row);row.depth=depth;row.contextOnly=!direct.count(pid);out.push_back(row);const auto& ch=children[pid];for(auto i=ch.rbegin();i!=ch.rend();++i)stack.emplace_back(*i,depth+1);}
        return out;
    }
    for(auto row:view.rows)if(matches(row)){cleanRate(row);row.depth=0;row.contextOnly=false;out.push_back(std::move(row));}
    // Cache normalized names once rather than repeatedly allocating during comparisons.
    std::map<std::uint32_t,std::string> names;if(sort==TaskSort::Name)for(const auto& row:out)names.emplace(row.process.pid,lower(row.process.name));
    std::stable_sort(out.begin(),out.end(),[&](const auto& a,const auto& b){switch(sort){case TaskSort::Cpu:if(a.cpuPercent!=b.cpuPercent)return a.cpuPercent>b.cpuPercent;break;case TaskSort::Memory:if(a.rssBytes!=b.rssBytes)return a.rssBytes>b.rssBytes;break;case TaskSort::Name:{const auto& x=names.at(a.process.pid);const auto& y=names.at(b.process.pid);if(x!=y)return x<y;break;}case TaskSort::Tree:case TaskSort::Pid:break;}return a.process.pid<b.process.pid;});return out;
}
std::optional<std::size_t> taskRowIndex(const std::vector<TaskRow>& rows,const std::optional<Process>& selected){
    if(!selected||!selected->startTicks)return {};
    std::optional<std::size_t> index;bool seen=false;
    for(std::size_t i=0;i<rows.size();++i)if(rows[i].process.pid==selected->pid){if(seen)return {};seen=true;if(rows[i].process.startTicks==selected->startTicks&&!rows[i].contextOnly)index=i;}
    return index;
}
bool taskReviewable(const std::vector<TaskRow>& rows,const std::optional<Process>& selected,bool frozen){return !frozen&&taskRowIndex(rows,selected).has_value();}
TaskCursor reconcileTaskCursor(const std::vector<TaskRow>& rows,const std::optional<Process>& selected,std::size_t page,std::size_t per){
    if(!per||rows.empty())return {};
    if(auto i=taskRowIndex(rows,selected))return {rows[*i].process,*i/per};
    return {{},std::min(page,(rows.size()-1)/per)};
}
TaskCursor moveTaskCursor(const std::vector<TaskRow>& rows,const std::optional<Process>& selected,std::size_t page,TaskMove move,std::size_t per){
    auto out=reconcileTaskCursor(rows,selected,page,per);if(!per||rows.empty())return out;
    std::vector<std::size_t> selectable;for(std::size_t i=0;i<rows.size();++i)if(!rows[i].contextOnly&&rows[i].process.startTicks)selectable.push_back(i);
    if(selectable.empty())return out;
    auto current=taskRowIndex(rows,selected);std::size_t idx=0;const auto last=selectable.size()-1;
    if(current){idx=static_cast<std::size_t>(std::lower_bound(selectable.begin(),selectable.end(),*current)-selectable.begin());switch(move){case TaskMove::Up:if(idx)--idx;break;case TaskMove::Down:if(idx<last)++idx;break;case TaskMove::PageUp:idx=idx>per?idx-per:0;break;case TaskMove::PageDown:idx+=std::min(per,last-idx);break;case TaskMove::First:idx=0;break;case TaskMove::Last:idx=last;break;}}
    else if(move==TaskMove::Last)idx=last;
    else if(move!=TaskMove::First){auto it=std::lower_bound(selectable.begin(),selectable.end(),out.page*per);idx=it==selectable.end()?last:static_cast<std::size_t>(it-selectable.begin());}
    return {rows[selectable[idx]].process,selectable[idx]/per};
}
std::optional<Process> retainTaskSelection(const TaskView& view,const std::optional<Process>& selected){if(!selected||!selected->startTicks)return {};auto index=taskRowIndex(view.rows,selected);return index?std::optional<Process>(view.rows[*index].process):std::nullopt;}
}
