// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/gui_visual_edit.hpp"
#include <iostream>
#include <cstdlib>
#include <random>
using namespace syspulse::native;
int main(){auto* map=pango_cairo_font_map_get_default();auto* context=pango_font_map_create_context(map);auto* layout=pango_layout_new(context);g_object_unref(context);unsigned n=0;auto check=[&](bool ok){++n;if(!ok){std::cerr<<"failed assertion "<<n<<'\n';std::exit(1);}};
 GuiEditor e;std::string s="abc";e.reset(s);check(visualArrow(layout,s,e,-1,false)&&e.cursor==2);check(visualArrow(layout,s,e,1,false)&&e.cursor==3);check(visualArrow(layout,s,e,1,false)&&e.cursor==3);
 s=u8"אבג";e.reset(s);check(visualArrow(layout,s,e,1,false)&&e.cursor==4);check(visualArrow(layout,s,e,-1,false)&&e.cursor==6);check(visualArrow(layout,s,e,1,true)&&e.anchor==6&&e.cursor==4);check(e.apply(s,EditKey::Delete)&&s==u8"אב");
 s=u8"a אבג z";e.reset(s);const auto original=s;for(int i=0;i<20;++i){PangoRectangle before{},after{};pango_layout_set_text(layout,s.data(),static_cast<int>(s.size()));pango_layout_get_cursor_pos(layout,static_cast<int>(e.cursor),&before,nullptr);check(visualArrow(layout,s,e,-1,false));pango_layout_get_cursor_pos(layout,static_cast<int>(e.cursor),&after,nullptr);check(after.x<=before.x);check(s==original);}check(e.cursor==0);
 std::mt19937 rng(33);const std::string parts[]={"a",u8"א",u8"ب",u8"e\u0301",u8"কা",u8"👍🏽","/"," "};for(int i=0;i<1500;++i){s.clear();for(unsigned j=0;j<1+rng()%16;++j)s+=parts[rng()%8];auto b=guiGraphemes(s);e.reset(s);e.cursor=e.anchor=b[rng()%b.size()];for(int j=0;j<8;++j){const int direction=rng()%2?1:-1;const auto old=e.cursor;const bool extend=rng()%2;const auto anchor=e.anchor;check(visualArrow(layout,s,e,direction,extend));check(std::binary_search(b.begin(),b.end(),e.cursor));check(extend?e.anchor==anchor:e.anchor==e.cursor);(void)old;}}
 e.cursor=1;e.anchor=1;s=u8"אב";check(!visualArrow(layout,s,e,-1,false));g_object_unref(layout);std::cout<<n<<" visual editing assertions passed\n";}
