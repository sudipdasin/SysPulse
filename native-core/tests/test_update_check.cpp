// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/update_check.hpp"
#include <fstream>
#include <iostream>
#include <cstdlib>
#include <unistd.h>
using namespace syspulse::native;
int main(int argc,char** argv){unsigned n=0;auto check=[&](bool b){++n;if(!b){std::cerr<<"failed "<<n<<'\n';std::exit(1);}};check(argc==2);std::filesystem::path p(argv[1]);std::tm t{};t.tm_year=126;t.tm_mon=10;t.tm_mday=28;auto now=timegm(&t);auto key=p/"owner-alpha-public.gpg",release=p/"InRelease",index=p/"Packages";
 const std::string version="3.0.0~native.r12+preview1";
 auto r=verifyNativeSnapshot(key,release,index,version,now);check(r.authenticated&&!r.newer&&r.reason.find("not the native update channel")!=std::string::npos);
 check(!verifyNativeSnapshot(key,release,index,version,now+10*86400).authenticated);check(!verifyNativeSnapshot(key,release,index,version,now-3*86400).authenticated);
 check(!verifyNativeSnapshot(index,release,index,version,now).authenticated);check(!verifyNativeSnapshot(key,index,index,version,now).authenticated);check(!verifyNativeSnapshot(key,release,release,version,now).authenticated);
 r=verifyNativeSnapshot(key,release,index,"3.0.0~alpha32",now);check(r.authenticated&&!r.newer&&r.reason.find("unsupported")!=std::string::npos);
 auto fixture=p.parent_path()/"signed-native";
 check(!verifyNativeSnapshot(fixture/"test-public.gpg",fixture/"InRelease",fixture/"Packages",version,now).authenticated);
 check(!verifyNativeBootstrapSnapshot(key,release,index,version,now).newer);check(!verifyNativeBootstrapSnapshot(fixture/"test-public.gpg",fixture/"InRelease",fixture/"Packages","3.0.0~native.r13+preview1",now).authenticated);
 if(getuid()==0)check(checkNativeUpdate().find("ordinary desktop")!=std::string::npos);
 std::cout<<n<<" actual gpgv, signed index, identity, time and wrong-key checks passed\n";
}
