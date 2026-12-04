// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/gui_palette.hpp"
#include <iostream>
#include <cstdlib>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool ok){++n;if(!ok){std::cerr<<"failed "<<n<<'\n';std::exit(1);}};
 GuiPalette p;check(!p.open(false));check(!p.active());check(!p.accept());p.append("cpu");check(p.query().empty());check(p.open(true));check(p.hits().size()==guiPages.size());p.move(-1);check(p.selected()==guiPages.size()-1);p.move(1);check(p.selected()==0);p.append("CPU RAM");check(p.hits().front().page==GuiPage::Performance);check(p.accept()==GuiPage::Performance);check(!p.active());check(!p.accept());
 check(p.open(true));p.append("unmatched xyz");check(p.hits().empty());p.move(1);check(!p.accept());check(p.active());p.close();check(p.query().empty());check(p.hits().empty());
 check(p.open(true));p.append(std::string(300,'x'));check(p.query().size()==128);p.backspace();check(p.query().size()==127);p.close();check(p.open(true));p.append("\x01\xff");check(p.query().empty());check(!p.choose(guiPages.size()));check(p.choose(2)==GuiPage::Processes);
 for(int w=700;w<=2560;w+=5)for(int h=620;h<=1440;h+=10){PaletteLayout l(w,h);check(l.panel.x>=0&&l.panel.y>=0&&l.panel.x+l.panel.w<=w&&l.panel.y+l.panel.h<=h);check(l.field.y+l.field.h<=l.rowTop);for(std::size_t i=0;i<guiPages.size();++i){auto r=l.row(i);check(r.y+r.h<=l.panel.y+l.panel.h-30);check(l.hit(r.x,r.y,guiPages.size())==i);check(!l.hit(r.x+r.w,r.y,guiPages.size()));check(!l.hit(r.x,r.y,0));}check(!l.hit(l.panel.x,l.panel.y,guiPages.size()));}
 check(!PaletteLayout(699,620).hit(0,0,10));check(!PaletteLayout(700,619).hit(0,0,10));
 std::cout<<n<<" palette state and geometry assertions passed\n";}
