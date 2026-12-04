// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/task_view.hpp"
#include <iostream>
#include <cstdlib>
#include <algorithm>
#include <random>
#include <limits>
using namespace syspulse::native;
unsigned checks=0;
void require(bool pass,const char* msg){++checks;if(!pass){std::cerr<<msg<<'\n';std::exit(1);}}
TaskRow row(unsigned pid,unsigned parent,std::uint64_t start,const std::string& name){TaskRow r{};r.process={pid,parent,name,'S',0,start,0};return r;}
int main(){
 TaskView v;v.rows={row(1,0,1,"init"),row(2,1,2,"shell"),row(3,2,3,"worker"),row(4,2,4,"other")};
 auto a=filterTasks(v,"worker",TaskSort::Tree);require(a.size()==3,"ancestors retained");require(a[0].contextOnly&&a[1].contextOnly&&!a[2].contextOnly&&a[2].depth==2,"context flags and depth");
 auto c=moveTaskCursor(a,{},0,TaskMove::First,1);require(c.selection&&c.selection->pid==3&&c.page==2,"skip context-only parents");
 require(!reconcileTaskCursor(a,v.rows[1].process,0).selection,"context cannot become action selection");
 v.rows[1].process.startTicks=10;auto b=filterTasks(v,"worker",TaskSort::Tree);require(b.size()==1&&b[0].depth==0,"reused parent PID detached");
 auto old=v.rows[2].process;v.rows[2].process.startTicks=11;require(!reconcileTaskCursor(filterTasks(v,"worker",TaskSort::Tree),old,0).selection,"reused PID dropped");
 require(!reconcileTaskCursor({},old,99).selection,"empty selection");require(reconcileTaskCursor(a,{},99,2).page==1,"page clamped");require(!moveTaskCursor(a,{},0,TaskMove::Last,0).selection,"invalid page size refused");
 TaskView many;for(unsigned i=1;i<=42;++i)many.rows.push_back(row(i,0,i,"job"));
 c=moveTaskCursor(many.rows,{},0,TaskMove::Last);require(c.page==4&&c.selection->pid==42,"End across pages");c=moveTaskCursor(many.rows,c.selection,c.page,TaskMove::PageUp);require(c.page==3&&c.selection->pid==32,"page up moves selection");
 std::reverse(many.rows.begin(),many.rows.end());c=reconcileTaskCursor(many.rows,c.selection,c.page);require(c.page==1&&c.selection->pid==32,"selection follows reorder");
 std::mt19937 gen(123);for(unsigned trial=0;trial<1000;++trial){std::shuffle(many.rows.begin(),many.rows.end(),gen);auto target=many.rows[gen()%many.rows.size()].process;auto p=1u+gen()%15;auto got=reconcileTaskCursor(many.rows,target,999,p);auto idx=taskRowIndex(many.rows,got.selection);require(idx&&got.page==*idx/p&&got.selection->startTicks==target.startTicks,"random identity reconciliation");for(auto move:{TaskMove::Up,TaskMove::Down,TaskMove::PageUp,TaskMove::PageDown,TaskMove::First,TaskMove::Last}){auto m=moveTaskCursor(many.rows,got.selection,got.page,move,p);auto j=taskRowIndex(many.rows,m.selection);require(j&&m.page==*j/p,"random cursor in bounds");}}
 TaskView malformed;malformed.rows={row(8,0,8,"one"),row(8,0,9,"two")};
 for(auto sort:{TaskSort::Pid,TaskSort::Name,TaskSort::Memory,TaskSort::Cpu,TaskSort::Tree})require(filterTasks(malformed,"",sort).empty(),"duplicate PID rejected for every sort");
 require(!taskReviewable(malformed.rows,malformed.rows[0].process,false),"ambiguous PID action refused");
 require(!retainTaskSelection(malformed,malformed.rows[0].process),"ambiguous PID retention refused");
 require(taskReviewable(a,a.back().process,false),"live matching row reviewable");
 require(!taskReviewable(a,a.back().process,true),"frozen row not reviewable");
 require(!taskReviewable(a,a.front().process,false),"context review refused");
 TaskView invalidRate;invalidRate.rows={row(1,0,1,"nan"),row(2,0,2,"valid"),row(3,0,3,"negative")};invalidRate.rows[0].cpuPercent=std::numeric_limits<double>::quiet_NaN();invalidRate.rows[1].cpuPercent=2.;invalidRate.rows[2].cpuPercent=-1.;auto sorted=filterTasks(invalidRate,"",TaskSort::Cpu);require(sorted.size()==3&&sorted.front().process.pid==2&&!sorted[1].cpuPercent&&!sorted[2].cpuPercent,"invalid rates sort as unknown");
 TaskView queryView;queryView.rows={row(12,0,12,"parent"),row(123,12,123,"worker"),row(312,0,312,"other")};
 for(auto sort:{TaskSort::Pid,TaskSort::Cpu,TaskSort::Memory,TaskSort::Name}){auto exact=filterTasks(queryView,"PID:12",sort);require(exact.size()==1&&exact[0].process.pid==12,"exact PID excludes substrings");}
 auto tree=filterTasks(queryView,"pid:123",TaskSort::Tree);require(tree.size()==2&&tree[0].contextOnly&&!tree[1].contextOnly,"exact PID retains parent context");
 for(const char* bad:{"pid:","pid:-1","pid:0","pid:4294967296","pid:12x","pid: 12","pid:+12"})require(filterTasks(queryView,bad,TaskSort::Pid).empty(),"malformed exact PID rejected");
 require(filterTasks(queryView,"12",TaskSort::Pid).size()==3,"legacy substring search preserved");
 auto invalidTree=filterTasks(invalidRate,"",TaskSort::Tree);require(invalidTree.size()==3&&!invalidTree[0].cpuPercent&&!invalidTree[2].cpuPercent,"invalid tree rates cleared");
 std::cout<<checks<<" task navigation assertions passed\n";
}
