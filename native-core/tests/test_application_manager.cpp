// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/application_manager.hpp"
#include <iostream>
#include <cstdlib>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool v){++n;if(!v){std::cerr<<"FAIL "<<n<<'\n';std::exit(1);}};
 for(auto s:{"vlc","libc6:amd64","python3.13","foo+bar","7zip"})check(validApplicationPackage(s));
 for(auto s:{"","-y","a","a/../x","a b","foo*","foo?","foo=1","foo+","foo-","foo:amd64:other","foo:--","Foo","foo\n"})check(!validApplicationPackage(s));
 const std::string state="install ok installed\t3.0.0~native.r161+preview1\n",purge="Reading package lists...\nPurg syspulse-native-preview [3.0.0~native.r161+preview1]\n",remove="Remv syspulse-native-preview [3.0.0~native.r161+preview1]\n";
 auto token=selfRemovalToken("self-purge",state,purge);check(token&&token->size()==64);check(selfRemovalToken("self-purge",state,"NOTE: simulation\n"+purge)==token);check(selfRemovalToken("self-remove",state,remove).has_value());check(selfRemovalToken("self-purge",state,remove)==std::nullopt);check(selfRemovalToken("self-remove",state,purge)==std::nullopt);
 for(auto s:{"Remv libc6 [2.0]\n","Purg other [1]\n","Inst helper [1]\n","Conf helper [1]\n","E: error\n","Purg syspulse-native-preview [1]\n"})check(!selfRemovalToken("self-purge",state,purge+s));
 check(!selfRemovalToken("self-purge","install ok half-configured\t3\n",purge));check(!selfRemovalToken("self-remove","deinstall ok config-files\t3\n",remove));check(selfRemovalToken("self-purge","deinstall ok config-files\t3\n",purge).has_value());check(selfRemovalToken("self-purge","install ok installed\t4\n",purge)!=token);check(!selfRemovalToken("upgrade",state,purge));
 check(!selfRemovalToken("self-purge",state,""));check(!selfRemovalToken("self-purge",state,"Purg syspulse-native-preview-other [1]\n"));check(!selfRemovalToken("self-purge",state+"evil\n",purge));check(!selfRemovalToken("self-purge",state,std::string(66000,'x')));check(!selfRemovalToken("self-purge",state,purge+std::string("\0",1)));std::cout<<n<<" application management checks passed\n";
}
