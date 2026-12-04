// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/gui_utf8.hpp"
#include "syspulse/native/gui_scale.hpp"
#include <cstdlib>
#include <iostream>
#include <random>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool b){++n;if(!b){std::cerr<<"failure "<<n<<'\n';std::exit(1);}};
 for(const auto& s:{std::string(u8"বাংলা"),std::string(u8"日本語"),std::string(u8"café"),std::string(u8"😀"),std::string(u8"مرحبا")}){check(visibleUtf8(s));check(displayUtf8(s)==s);auto t=s;const auto b=utf8Boundaries(t);popGuiUtf8(t);check(t==s.substr(0,b[b.size()-2]));check(visibleUtf8(t));}
 for(auto s:{"\x80","\xc0\xaf","\xed\xa0\x80","\xf4\x90\x80\x80","\xe2\x80\xae","\xe2\x81\xa6","\xc2\x85","\xef\xbb\xbf","\xf0\x9f","\n"}){check(!visibleUtf8(s));check(visibleUtf8(displayUtf8(s)));std::string t="abc";check(!appendGuiUtf8(t,s,240)&&t=="abc");}
 std::string t="a";check(appendGuiUtf8(t,u8"é",3));check(!appendGuiUtf8(t,"b",3));check(t==u8"aé");popGuiUtf8(t);check(t=="a");check(escapedPath(u8"/a/é\\x") == "/a/\\xC3\\xA9\\\\x");check(escapedPath("/a/\\xC3\\xA9")!=escapedPath(u8"/a/é"));
 check(parseScalePreference("SPUS1:AUTO\n")==0);for(int v:{100,125,150,175,200})check(parseScalePreference("SPUS1:"+std::to_string(v)+"\n")==v);for(auto s:{"","SPUS1:111\n","SPUS1:100","SPUS1:AUTO\nextra","SPUS2:100\n"})check(!parseScalePreference(s));
 std::mt19937 rng(27);for(int i=0;i<30000;++i){std::string a;for(unsigned j=0,m=rng()%50;j<m;++j)a+=static_cast<char>(rng()&255);const auto clean=displayUtf8(a);check(visibleUtf8(clean));auto b=utf8Boundaries(clean);check(b.front()==0&&b.back()==clean.size());for(auto off:b)check(visibleUtf8(std::string_view(clean).substr(0,off)));auto copy=clean;while(!copy.empty()){popGuiUtf8(copy);check(visibleUtf8(copy));}}
 std::cout<<n<<" Unicode, path identity and preference assertions\n";
}
