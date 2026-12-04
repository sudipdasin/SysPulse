// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/update_check.hpp"
#include "syspulse/native/admin_request.hpp"
#include <cstdlib>
#include <iostream>
using namespace syspulse::native;
int main(int argc,char** argv){unsigned n=0;auto check=[&](bool b){++n;if(!b){std::cerr<<"failed "<<n<<'\n';std::exit(1);}};check(argc==2);std::filesystem::path p(argv[1]);std::tm t{};t.tm_year=126;t.tm_mon=10;t.tm_mday=28;auto now=timegm(&t);
 const std::string old="3.0.0~native.r12+preview1",next="3.0.0~native.r13+preview1";
 auto key=p/"test-public.gpg",release=p/"InRelease",index=p/"Packages";
 auto r=verifyNativeSnapshot(key,release,index,old,now);check(r.authenticated&&r.newer&&r.version==next);check(r.token.size()==64&&r.previousBytes>0&&r.previousDigest.size()==64);check(nativePayloadMatches(r,p/(next+".deb")));check(!nativePayloadMatches(r,p/(old+".deb")));check(!nativePayloadMatches(r,index));
 auto previous=r;previous.digest=r.previousDigest;previous.bytes=r.previousBytes;check(nativePayloadMatches(previous,p/(old+".deb")));check(!nativePayloadMatches(previous,p/(next+".deb")));previous.authenticated=false;check(!nativePayloadMatches(previous,p/(old+".deb")));
 check(!verifyNativeSnapshot(key,release,index,next,now).newer);auto missing=verifyNativeSnapshot(key,release,index,"3.0.0~native.r11+preview1",now);check(missing.authenticated&&!missing.newer&&missing.reason.find("recovery package")!=std::string::npos);check(!verifyNativeSnapshot(key,release,index,old,now+7*86400).authenticated);check(!verifyNativeSnapshot(key,release,release,old,now).authenticated);
 auto initial=verifyNativeBootstrapSnapshot(key,release,index,next,now);check(initial.authenticated&&initial.newer&&initial.version==next&&initial.token.empty()&&initial.previousBytes==0);check(nativePayloadMatches(initial,p/(next+".deb")));check(!nativePayloadMatches(initial,p/(old+".deb")));check(!verifyNativeBootstrapSnapshot(key,release,index,old,now).newer);check(!verifyNativeBootstrapSnapshot(key,release,index,"3.0.0~native.r14+preview1",now).newer);check(!verifyNativeBootstrapSnapshot(key,release,index,next,now+7*86400).authenticated);check(!verifyNativeBootstrapSnapshot(key,release,release,next,now).authenticated);
 const std::string plan="1 upgraded, 0 newly installed, 0 to remove and 20 not upgraded.\nInst syspulse-native-preview ["+old+"] ("+next+" local-deb [amd64])\nConf syspulse-native-preview ("+next+" local-deb [amd64])\n";
 check(nativeUpdatePlanMatches(plan,next));check(!nativeUpdatePlanMatches(plan,old));check(!nativeUpdatePlanMatches(plan+"Remv libexample [1.0]\n",next));check(!nativeUpdatePlanMatches(plan+"Inst other (2.0 repo [amd64])\n",next));check(!nativeUpdatePlanMatches(plan+"Conf other (2.0 repo [amd64])\n",next));check(!nativeUpdatePlanMatches(plan+plan,next));check(!nativeUpdatePlanMatches("",next));
 check(!nativeUpdatePlanMatches("1 upgraded, 0 newly installed, 0 to remove and 20 not upgraded.\nConf syspulse-native-preview ("+next+" local-deb [amd64])\nInst syspulse-native-preview ["+old+"] ("+next+" local-deb [amd64])\n",next));
 check(!nativeUpdatePlanMatches("1 upgraded, 0 newly installed, 0 to remove and 20 not upgraded.\nInst syspulse-native-preview ["+old+"] ("+old+" local-deb [amd64]) ("+next+" local-deb [amd64])\nConf syspulse-native-preview ("+next+" local-deb [amd64])\n",next));
 check(!nativeUpdatePlanMatches(plan+std::string(1,'\0'),next));
 auto malformed=plan;malformed.replace(malformed.find("20 not upgraded"),15,"unexpected text");check(!nativeUpdatePlanMatches(malformed,next));
 auto route=encodeAdminRequest({Operation::InstallNativeUpdate,r.token});check(route&&parseAdminRequest(*route)->operation==Operation::InstallNativeUpdate);check(!parseAdminRequest("native-update-install /tmp/test.deb"));check(!parseAdminRequest("native-update-install "+r.token+" --force"));
 std::cout<<n<<" signed native candidate, prior recovery archive, payload, reviewed plan and route checks passed\n";
}
