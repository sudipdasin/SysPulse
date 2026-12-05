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
 auto retained=[&](const UpdateCheck& review,const std::filesystem::path& k,const std::filesystem::path& signedMeta,const std::filesystem::path& signedIndex,const std::filesystem::path& prior,const std::filesystem::path& target,const std::string& baseline,std::time_t at){return nativeRetainedUpdateMatches(review,k,signedMeta,signedIndex,prior,target,baseline,at);};
 const auto priorDeb=p/(old+".deb"),candidateDeb=p/(next+".deb");
 check(retained(r,key,release,index,priorDeb,candidateDeb,old,now));
 check(!retained(r,key,release,index,priorDeb,candidateDeb,old,now+7*86400));
 check(!retained(r,key,release,index,priorDeb,candidateDeb,old,now-7*86400));
 check(!retained(r,key,release,index,candidateDeb,priorDeb,old,now));
 check(!retained(r,key,release,index,p/"missing",candidateDeb,old,now));
 check(!retained(r,key,release,index,priorDeb,p/"missing",old,now));
 check(!retained(r,key,release,release,priorDeb,candidateDeb,old,now));
 check(!retained(r,index,release,index,priorDeb,candidateDeb,old,now));
 check(!retained(r,key,release,index,priorDeb,candidateDeb,next,now));
 auto wrong=r;wrong.releaseDigest=std::string(64,'a');check(!retained(wrong,key,release,index,priorDeb,candidateDeb,old,now));
 wrong=r;wrong.issued++;check(!retained(wrong,key,release,index,priorDeb,candidateDeb,old,now));
 wrong=r;wrong.token.clear();check(!retained(wrong,key,release,index,priorDeb,candidateDeb,old,now));
 wrong=r;wrong.authenticated=false;check(!retained(wrong,key,release,index,priorDeb,candidateDeb,old,now));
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
