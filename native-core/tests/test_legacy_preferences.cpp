// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/legacy_preferences.hpp"
#include <iostream>
#include <cstdlib>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool ok){++n;if(!ok){std::cerr<<"Legacy preference test "<<n<<" failed\n";std::exit(1);}};
 auto p=parseLegacyPreferences("[appearance]\r\nartwork=false\r\n[updates]\nautomaticSignedCheck=true\nchannel=beta\nautomaticCachedCheck=true\n[boost]\nlastReceipt=ignored\n");check(p&&p->artwork==false&&p->automaticSignedCheck==true&&p->channel=="beta");
 p=parseLegacyPreferences("[updates]\nautomaticCachedCheck=true\n[untrusted]\nartwork=false\nchannel=stable\n");check(p&&!p->artwork&&!p->automaticSignedCheck&&p->channel.empty());
 p=parseLegacyPreferences("[appearance]\n artwork = 1 \n[updates]\nautomaticSignedCheck=0\nchannel=stable\n");check(p&&p->artwork==true&&p->automaticSignedCheck==false&&p->channel=="stable");
 for(auto s:{"[appearance]\nartwork=false\nartwork=true\n","[updates]\nchannel=wrong\n","[appearance]\nartwork=maybe\n","[updates]\nautomaticSignedCheck=maybe\n","[updates]\nchannel=alpha\nchannel=alpha\n","[appearance\nartwork=true\n","[updates]\nautomaticSignedCheck=true\nautomaticSignedCheck=false\n"})check(!parseLegacyPreferences(s));
 check(!parseLegacyPreferences(std::string(65537,'x')));check(!parseLegacyPreferences(std::string("a\0b",3)));check(parseLegacyPreferences("").has_value());
 std::cout<<n<<" migration parser assertions passed\n";
}
