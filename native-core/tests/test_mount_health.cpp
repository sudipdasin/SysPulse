// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/mount_health.hpp"
#include "syspulse/native/storage_recovery.hpp"
#include <cstdlib>
#include <iostream>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool ok){if(!ok){std::cerr<<"failed "<<n<<'\n';std::exit(1);}++n;};
 const std::string root="1 0 8:1 / / rw,relatime - ext4 /dev/sda1 rw\n",loop="2 1 7:0 / /media/private\\040name rw - ext4 /dev/loop0 rw\n",ex="3 1 8:2 / /media/SECRET ro - exfat /dev/sda2 rw\n";
 auto m=parseMountHealth(root+loop+ex);check(m.available&&!m.partial&&m.rootSeen&&!m.rootReadOnly);check(m.rows==3&&m.loops==1&&m.extFamily==2&&m.exfat==1&&m.readOnlyData==1);auto report=mountHealthReport(m);check(report.find("SECRET")==report.npos&&report.find("/dev/")==report.npos&&report.find("private")==report.npos);check(report.find("exFAT:")!=report.npos);check(m.loopExt==1&&m.loopReadOnly==0);check(report.find("backing relationship unknown")!=report.npos);auto alias=parseMountHealth(root+"4 1 7:19 / /alias ro - ext4 /dev/alias rw\n");check(alias.loops==1&&alias.loopExt==1&&alias.loopReadOnly==1);check(mountHealthReport(alias).find("/alias")==std::string::npos);
 m=parseMountHealth("1 0 8:1 / / rw - ext4 /dev/sda1 ro\n");check(m.rootReadOnly);check(parseMountHealth(root+root).partial);check(parseMountHealth(loop).partial);check(parseMountHealth(root+"broken\n").invalid==1);check(!parseMountHealth(std::string(262145,'x')).available);check(!parseMountHealth(root+std::string(1,'\0')).available);check(!parseMountHealth("1 0 8:1 / / rw,ro - ext4 /dev/sda1 rw\n").available);check(parseMountHealth(root+std::string(8193,'x')).partial);check(parseMountHealth(root+"01 0 8:2 / /other rw - ext4 /dev/sda2 rw\n").invalid==1);check(parseMountHealth("0 0 8:1 / / rw - ext4 /dev/sda1 rw\n").invalid==1);check(parseMountHealth(root.substr(0,root.size()-1)).partial);// Both report and mutation admission must agree on completeness.
 const auto agree=[&](const std::string& input,bool complete){auto h=parseMountHealth(input);auto r=parseRecoveryMounts(input);check((h.available&&!h.partial)==complete);check(r.complete==complete);};
 agree(root,true);agree(root+loop+ex,true);agree(root+"4 1 7:19 / /alias ro - ext4 /dev/alias rw\n",true);
 for(const std::string bad:{"4 1 07:0 / /m rw - ext4 /dev/alias rw\n","04 1 7:0 / /m rw - ext4 /dev/alias rw\n","4 01 7:0 / /m rw - ext4 /dev/alias rw\n","4 1 7:4294967296 / /m rw - ext4 /dev/alias rw\n","4 1 7:0 relative /m rw - ext4 /dev/alias rw\n","4 1 7:0 / /m rw, - ext4 /dev/alias rw\n","4 1 7:0 / /m rw,rw - ext4 /dev/alias rw\n","4 1 7:0 / /m rw - ext4 /dev/alias ro,rw\n","4 1 7:0 / /m rw - ext4 /dev/alias relatime\n","4 1 7:0 / /m rw - ext4 /dev/alias rw,rw\n","4 1 7:0 / /m rw - ext4 /dev/alias ,rw\n","4 1 7:0 / /m\\999 rw - ext4 /dev/alias rw\n","4 1 7:0 / /m\\012 rw - ext4 /dev/alias rw\n","4 1 7:0 / /m rw - ext4 /dev/alias rw","4 1 7:0 / / rw - ext4 /dev/alias ro\n","\n","4  1 7:0 / /m rw - ext4 /dev/alias rw\n","4 1 7:0 / /m rw - ext4 /dev/alias rw\r\n"})agree(root+bad,false);
 check(parseMountHealth(root+loop.substr(0,loop.size()-1)).rows==1);
 agree(root+"4 1 7:19 /a\\040b /x\\134y rw shared:1 - ext4 /dev/alias rw\n",true);
 const auto rootRo=parseRecoveryMounts("1 0 0:1 / / ro - overlay overlay rw\n");check(rootRo.complete&&criticalReadOnlyMount(rootRo));
 const auto superRo=parseRecoveryMounts(root+"4 1 7:19 / /alias rw - ext4 /dev/alias ro\n");check(superRo.complete&&criticalReadOnlyMount(superRo));
 const auto aliasRo=parseRecoveryMounts(root+"4 1 8:1 / /alias ro - ext4 /dev/sda1 rw\n");check(aliasRo.complete&&!criticalReadOnlyMount(aliasRo));
 StorageRecoveryEvidence hold{true,{},true};check(storageMutationHold(hold));check(storageRecoveryReport(hold).find("superblock is read-only")!=std::string::npos);
 check(!storageMutationHold({true,{},false}));
 // Systematic truncation at every position: only complete record boundaries
 // can produce a complete inventory.
 const auto full=root+loop+ex;for(std::size_t i=0;i<=full.size();++i)agree(full.substr(0,i),i==root.size()||i==root.size()+loop.size()||i==full.size());
 std::string many=root;for(unsigned i=2;i<=4096;++i)many+=std::to_string(i)+" 1 0:1 / /m rw - tmpfs tmpfs rw\n";agree(many,true);agree(many+"4097 1 0:1 / /n rw - tmpfs tmpfs rw\n",false);
 auto live=collectMountHealth();check(!live.available||live.rows>0);std::cout<<n<<" mount evidence checks passed\n";}
