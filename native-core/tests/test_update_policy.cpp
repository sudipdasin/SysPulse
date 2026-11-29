// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/update_policy.hpp"
#include <iostream>
#include <fstream>
#include <iterator>
#include <cstdlib>
using namespace syspulse::native;
int main(int argc,char** argv){unsigned n=0;auto check=[&](bool ok){++n;if(!ok){std::cerr<<"failed "<<n<<'\n';std::exit(1);}};
 using E=UpdateEligibility;
 check(alphaUpdateEligibility("syspulse","amd64","3.0.0~alpha26","3.0.0~alpha39")==E::EligibleForSignatureReview);
 check(alphaUpdateEligibility("syspulse","amd64","3.0.0~alpha39","3.0.0~alpha26")==E::NotNewer);
 check(alphaUpdateEligibility("syspulse","amd64","3.0.0~alpha26","3.0.0~alpha26")==E::NotNewer);
 check(alphaUpdateEligibility("syspulse-native-preview","amd64","3.0.0~alpha26","3.0.0~alpha39")==E::WrongIdentity);
 check(alphaUpdateEligibility("syspulse","arm64","3.0.0~alpha26","3.0.0~alpha39")==E::WrongIdentity);
 for(auto v:{"","3.0.0","3.0.0~beta1","3.0.0~native.r11+preview1","3.0.0-alpha.26","3.0.0~alpha26~local1","1:3.0.0~alpha26","03.0.0~alpha26","3.0.0~alpha026","3.0.0~alpha1000000","3.0.0~alpha26\n","3.0.0~alpha-1"})check(!parseAlphaVersion(v));
 for(unsigned i=0;i<100;++i)for(unsigned j=0;j<100;++j){const auto a="3.0.0~alpha"+std::to_string(i),b="3.0.0~alpha"+std::to_string(j);check(alphaUpdateEligibility("syspulse","amd64",a,b)==(i<j?E::EligibleForSignatureReview:E::NotNewer));}
 check(alphaUpdateEligibility("syspulse","amd64","3.0.0~alpha26","3.0.0~alpha32~render1")==E::EligibleForSignatureReview);
 check(alphaUpdateEligibility("syspulse","amd64","3.0.0~alpha32","3.0.0~alpha32~render1")==E::NotNewer);
 check(alphaUpdateEligibility("syspulse","amd64","3.0.0~alpha32~render1","3.0.0~alpha32")==E::EligibleForSignatureReview);
 check(alphaUpdateEligibility("syspulse","amd64","3.0.0~alpha32~render9","3.0.0~alpha32~render10")==E::EligibleForSignatureReview);
 check(alphaUpdateEligibility("syspulse","amd64","3.0.0~alpha32~render10","3.0.0~alpha32~render9")==E::NotNewer);
 for(auto v:{"3.0.0~alpha32~render0","3.0.0~alpha32~render01","3.0.0~alpha32~render","3.0.0~alpha32~render1000000","3.0.0~alpha32~render1~local1"})check(!parseAlphaVersion(v));
 check(!alphaKeyMatches(""));check(!alphaKeyMatches("not a key"));check(!alphaKeyMatches(std::string(65537,'a')));
 if(argc==2){std::ifstream f(argv[1],std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(f)),{});check(alphaKeyMatches(bytes));for(std::size_t i=0;i<bytes.size();++i){bytes[i]^=1;check(!alphaKeyMatches(bytes));bytes[i]^=1;}check(!alphaKeyMatches(bytes.substr(1)));}
 std::cout<<n<<" native update eligibility and key-pin assertions passed\n";
}
