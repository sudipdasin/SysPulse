// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/gui_edit.hpp"
#include <cstdlib>
#include <iostream>
#include <random>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool ok){++n;if(!ok){std::cerr<<"failed "<<n<<'\n';std::exit(1);}};
 GuiEditor e;std::string s=u8"aéz";e.reset(s);check(e.apply(s,EditKey::Left));check(e.cursor==3);check(e.apply(s,EditKey::Backspace));check(s=="az"&&e.cursor==1);check(e.apply(s,EditKey::Insert,false,u8"é"));check(s==u8"aéz");check(e.apply(s,EditKey::Home));check(e.apply(s,EditKey::Right,true));check(e.apply(s,EditKey::Insert,false,"X"));check(s==u8"Xéz");check(e.apply(s,EditKey::SelectAll));check(!e.apply(s,EditKey::Insert,false,"\n"));check(s==u8"Xéz");check(!e.apply(s,EditKey::Insert,false,std::string(241,'a')));check(e.apply(s,EditKey::Delete));check(s.empty());
#if defined(SYSPULSE_TEXT_PANGO)
 for(auto t:{std::string(u8"e\u0301"),std::string(u8"🇮🇳"),std::string(u8"👍🏽"),std::string(u8"কা")}){s="a"+t+"z";auto b=guiGraphemes(s);check(b.size()==4);e.reset(s);check(e.apply(s,EditKey::Left));check(e.apply(s,EditKey::Backspace));check(s=="az");}
#endif
#if defined(SYSPULSE_TEXT_GLIB)
 check(guiCasefold(u8"Straße")=="strasse");check(guiCasefold(u8"CAFÉ")==u8"café");check(guiCasefold(u8"Σςσ")==u8"σσσ");
#endif
 s="a";e.reset(s);check(e.apply(s,EditKey::Insert,false,u8"é"));check(e.apply(s,EditKey::Undo)&&s=="a");check(e.apply(s,EditKey::Redo)&&s==u8"aé");check(e.apply(s,EditKey::Undo));check(e.apply(s,EditKey::Insert,false,"x"));check(!e.apply(s,EditKey::Redo)&&s=="ax");e.reset(s);check(!e.apply(s,EditKey::Undo));for(int i=0;i<40;++i)check(e.apply(s,EditKey::Insert,false,"a"));check(e.undo.size()==32);for(int i=0;i<32;++i)check(e.apply(s,EditKey::Undo));check(!e.apply(s,EditKey::Undo));check(e.redo.size()==32);
 std::mt19937 rng(28);s.clear();e.reset(s);const std::string inputs[]={"a",u8"é",u8"e\u0301",u8"👍🏽",u8"কা","\x80","\n","/"};
 for(int i=0;i<30000;++i){auto action=static_cast<EditKey>(rng()%10);auto old=s;bool changed=e.apply(s,action,rng()%2,inputs[rng()%8],240);check(visibleUtf8(s)&&s.size()<=240);auto b=guiGraphemes(s);check(std::binary_search(b.begin(),b.end(),e.cursor));check(std::binary_search(b.begin(),b.end(),e.anchor));if(!changed)check(s==old);}
 std::cout<<n<<" editor and Unicode assertions passed\n";
}
