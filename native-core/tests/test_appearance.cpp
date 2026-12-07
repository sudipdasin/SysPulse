// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/appearance.hpp"
#include "syspulse/native/gui_layout.hpp"
#include <cstdlib>
#include <iostream>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool v){++n;if(!v){std::cerr<<"Failed "<<n<<"\n";std::exit(1);}};for(auto v:{"","SPUI120","SPUI130\n","SPUI1x1\n","SPUI121\nextra"})check(!parseAppearance(v));auto a=parseAppearance("SPUI120\n");check(a&&a->theme==AppearanceTheme::Dark&&!a->artwork);for(int w=648;w<=2560;++w){bool seen[36]{};for(int g=0;g<5;++g){ToolGrid grid{w,g};check(grid.end()<=442);for(int i=0;i<grid.count();++i){auto r=grid.tile(i);auto id=grid.hit(r.x+r.w/2,r.y+r.h/2);check(id>=0&&id<36&&!seen[id]);seen[id]=true;check(!grid.tile(i).contains(r.x+r.w,r.y));check(r.x+r.w<=w-38);}}for(bool v:seen)check(v);bool desktop[12]{};for(int g=0;g<2;++g){DesktopGrid grid{w,g};for(int i=0;i<6;++i){auto r=grid.tile(i);auto id=grid.hit(r.x+r.w/2,r.y+r.h/2);check(id>=0&&id<12&&!desktop[id]);desktop[id]=true;check(r.y+r.h<344&&r.x+r.w<=w-38);}}for(bool v:desktop)check(v);}std::cout<<n<<" appearance and tile geometry checks\n";}
