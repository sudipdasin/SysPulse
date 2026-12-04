// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/recovery_evidence.hpp"
#include <iostream>
#include <cstdlib>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool b){++n;if(!b){std::cerr<<"failure "<<n<<'\n';std::exit(1);}};check(validKernelRelease("6.8.0-52-generic"));for(auto s:{"","../evil","6/abc","6..0","6\nfoo","6;sh","-6","6 0"})check(!validKernelRelease(s));
const std::string h="Iface Destination Gateway Flags RefCnt Use Metric Mask MTU Window IRTT\n",r="eth0 00000000 0100000A 0003 0 0 100 00000000 0 0 0\n";check(ipv4DefaultRoutes(h)==0);check(ipv4DefaultRoutes(h+r)==1);check(ipv4DefaultRoutes(h+r+r)==2);check(!ipv4DefaultRoutes(h+r.substr(0,r.size()-1)));check(!ipv4DefaultRoutes(h+r+"bad\n"));check(!ipv4DefaultRoutes(h+r+std::string(65536,'x')));check(ipv4DefaultRoutes(h+"lo 00000000 00000000 0001 0 0 0 00000000 0 0 0\n")==0);check(ipv4DefaultRoutes(h+"eth0 00000000 00000000 0201 0 0 0 00000000 0 0 0\n")==0);
for(unsigned f=0;f<1024;++f){auto hex=[](unsigned v){constexpr char d[]="0123456789ABCDEF";std::string s(4,'0');for(int i=3;i>=0;--i){s[i]=d[v%16];v/=16;}return s;};auto x=ipv4DefaultRoutes(h+"eth0 00000000 00000000 "+hex(f)+" 0 0 0 00000000 0 0 0\n");check(x&&*x==((f&1)&&!(f&0x200)?1u:0u));}
for(unsigned mask=0;mask<256;++mask){BootRecoveryEvidence b{static_cast<RecoveryArtifact>(mask&3),static_cast<RecoveryArtifact>((mask>>2)&3),static_cast<RecoveryArtifact>((mask>>4)&3),static_cast<RecoveryArtifact>((mask>>6)&3)};auto s=bootRecoveryReport(b);check((s.find("unresolved")==s.npos)==(mask==170));check(s.find("not a bootability test")!=s.npos);}
std::cout<<n<<" recovery evidence assertions passed\n";}
