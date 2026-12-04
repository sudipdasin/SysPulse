// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/gui_search.hpp"
#include <cstdlib>
#include <iostream>
using namespace syspulse::native;
int main(){unsigned checks=0;auto check=[&](bool ok){++checks;if(!ok){std::cerr<<"failed check "<<checks<<'\n';std::exit(1);}};
 auto first=[&](std::string_view q,GuiPage page){auto hits=guiSearch(q);check(!hits.empty()&&hits.front().page==page);};
 check(guiSearch("").size()==guiPages.size());check(guiSearch(" \t\n").size()==guiPages.size());check(guiSearch("!!!").empty());check(guiSearch(std::string(129,'a')).empty());check(guiSearch("no-such-destination-567").empty());
 for(const auto& item:guiPages)first(item.label,item.page);
 first("CPU RAM",GuiPage::Performance);first("pid",GuiPage::Processes);first("systemd apt",GuiPage::Services);first("touchpad",GuiPage::Reports);first("backup RESTORE",GuiPage::Recovery);first("battery wifi",GuiPage::Network);first("SMART filesystem",GuiPage::Storage);first("autostart",GuiPage::Startup);first("diagnostics repair",GuiPage::SystemTools);first("dashboard",GuiPage::Overview);first("ollama",GuiPage::AiRecovery);
 for(unsigned n=0;n<256;++n){std::string q(1,static_cast<char>(n));auto hits=guiSearch(q);check(hits.size()<=guiPages.size());for(std::size_t i=1;i<hits.size();++i)check(hits[i-1].score>=hits[i].score);}
 for(const auto& a:guiPages)for(const auto& b:guiPages){auto hits=guiSearch(std::string(a.label)+" "+b.label);check(hits.size()<=guiPages.size());}
 std::cout<<checks<<" search assertions passed\n";
}
