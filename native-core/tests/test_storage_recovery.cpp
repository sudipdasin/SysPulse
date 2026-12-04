// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/storage_recovery.hpp"
#include "syspulse/native/maintenance.hpp"
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <fcntl.h>
#include <unistd.h>
#include <sys/wait.h>
#include <cerrno>
namespace syspulse::native {bool storageFixtureTransfer(int,int,std::uint64_t,bool);int storageFixtureFsck(int,bool);bool storageFixtureInternalJournal(int);bool storageFixtureRestrict(int,bool);int storageFixtureClassifyFsck(int,const std::string&);}
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool ok){++n;if(!ok){std::cerr<<"storage recovery check failed "<<n<<'\n';std::exit(1);}};
const std::string root="1 0 8:2 / / rw - ext4 /dev/sda2 rw\n",host="2 1 8:4 / /media/backup rw - exfat /dev/sda4 rw\n",loop="3 2 7:0 / /media/backup/Linux\\040Image rw - ext4 /dev/loop0 rw\n";
auto inv=parseRecoveryMounts(root+host+loop);check(inv.complete&&inv.mounts.size()==3);check(inv.mounts[2].target=="/media/backup/Linux Image"&&inv.mounts[2].device=="7:0");check(!parseRecoveryMounts(root+root).complete);check(!parseRecoveryMounts(loop).complete);check(!parseRecoveryMounts(root+"garbage\n").complete);check(!parseRecoveryMounts(root+std::string(262145,'x')).complete);check(!parseRecoveryMounts(root+std::string(1,'\0')).complete);check(!parseRecoveryMounts("1 0 8:2 / / ro,rw - ext4 /dev/sda2 rw\n").complete);check(parseRecoveryMounts("1 0 8:2 / / rw - ext4 /dev/sda2 ro\n").mounts.front().readOnly);
check(!parseRecoveryMounts(root.substr(0,root.size()-1)).complete);check(!parseRecoveryMounts(root+"01 0 8:2 / / rw - ext4 /dev/sda2 rw\n").complete);check(!parseRecoveryMounts("0 0 8:2 / / rw - ext4 /dev/sda2 rw\n").complete);check(!parseRecoveryMounts("1 0 08:2 / / rw - ext4 /dev/sda2 rw\n").complete);
for(auto bad:{"","-1","+1"," 1","1x","1\n\n","18446744073709551616"}){check(!storageCounter(bad));}check(storageCounter("8980\n")==8980);check(storageCounter("0\n")==0);check(storageCounter("18446744073709551615").has_value());
StorageRecoveryEvidence evidence{true,{{"loop0","/private/mount","/private/image","exfat",8978,1,2,false}}};check(storageMutationHold(evidence));auto report=storageRecoveryReport(evidence);check(report.find("8978")!=report.npos&&report.find("HOLD")!=report.npos&&report.find("/private")==report.npos);check(storageRecoveryReport(evidence,true).find("/private/image")!=report.npos);auto after=evidence;after.filesystems[0].errors=8980;check(storageRecoveryDelta(evidence,after).find("CRITICAL increase")!=report.npos);after.filesystems[0].errors=0;check(storageRecoveryDelta(evidence,after).find("reset")!=report.npos);check(!storageMutationHold(after));after.filesystems[0].errors.reset();check(storageMutationHold(after));check(storageMutationHold({false,{}}));check(!storageMutationHold({true,{}}));check(storageSensitive(Operation::Clean)&&storageSensitive(Operation::TrimRoot)&&storageSensitive(Operation::InstallNativeUpdate)&&!storageSensitive(Operation::DiskInventory)&&!storageSensitive(Operation::OfflineCheck));check(!commandFor(Operation::OfflineRepair,"/org/freedesktop/UDisks2/block_devices/loop0"));check(commandFor(Operation::OfflineCheck,"/org/freedesktop/UDisks2/block_devices/loop0").has_value());
char a[]="/tmp/sp43-a-XXXXXX",b[]="/tmp/sp43-b-XXXXXX";int x=mkstemp(a),y=mkstemp(b);check(x>=0&&y>=0);unlink(a);unlink(b);std::string data(1048577,'q');data[2000]='x';check(write(x,data.data(),data.size())==static_cast<ssize_t>(data.size()));check(storageFixtureTransfer(x,y,data.size(),false));check(storageFixtureTransfer(x,y,data.size(),true));check(pwrite(y,"!",1,2000)==1);check(!storageFixtureTransfer(x,y,data.size(),true));check(!storageFixtureTransfer(x,y,data.size()-1,true));check(!storageFixtureTransfer(x,y,data.size()+1,true));close(x);close(y);
// Header and external journal checks: synthetic metadata, never an actual disk.
char image[]="/tmp/sp43-img-XXXXXX",other[]="/tmp/sp43-other-XXXXXX";int img=mkstemp(image),victim=mkstemp(other);check(img>=0&&victim>=0);check(ftruncate(img,4096)==0);
unsigned char magic[]={0x53,0xef};check(pwrite(img,magic,2,1080)==2);check(storageFixtureInternalJournal(img));unsigned char bit=4;check(pwrite(img,&bit,1,1024+92)==1);check(!storageFixtureInternalJournal(img));unsigned char inode=8;check(pwrite(img,&inode,1,1024+224)==1);check(storageFixtureInternalJournal(img));unsigned char external=1;check(pwrite(img,&external,1,1024+208)==1);check(!storageFixtureInternalJournal(img));
// Exact owner-device zero-exit mismatch must not be certified as clean.
const std::string passes="e2fsck 1.47.0 (5-Feb-2023)\nPass 1: Checking inodes, blocks, and sizes\nPass 2: Checking directory structure\nPass 3: Checking directory connectivity\nPass 4: Checking reference counts\nPass 5: Checking group summary information\n";
const std::string summary="/proc/self/fd/9: 11/8192 files (9.1% non-contiguous), 8191/8192 blocks\n";
const std::string wrong="Free blocks count wrong (1, counted=6643).\nFix? no\n\n";
check(storageFixtureClassifyFsck(0,passes+summary)==0);
check(storageFixtureClassifyFsck(0,passes+wrong+summary)==4);
check(storageFixtureClassifyFsck(0,passes+"Free inodes count wrong (1, counted=4).\nFix? no\n"+summary)==4);
check(storageFixtureClassifyFsck(0,passes+"ERROR: Couldn't open /dev/null (Permission denied)\n"+summary)==-1);
check(storageFixtureClassifyFsck(0,passes+"Unexpected output\n"+summary)==-1);
check(storageFixtureClassifyFsck(0,passes+"Fix? no\n"+summary)==-1);
check(storageFixtureClassifyFsck(0,passes)==-1);
check(storageFixtureClassifyFsck(0,summary)==-1);
check(storageFixtureClassifyFsck(0,passes+wrong)==-1);
check(storageFixtureClassifyFsck(0,passes+summary+"unexpected\n")==-1);
check(storageFixtureClassifyFsck(0,passes+std::string(131073,'x'))==-1);
check(storageFixtureClassifyFsck(4,passes+wrong+summary)==4);
check(storageFixtureClassifyFsck(8,passes+summary)==8);
std::cout<<"13 checker transcript admission tests passed.\n";
// Real kernel restriction test. A missing Landlock ABI is explicitly recorded, never substituted by unrestricted fsck.
pid_t child=fork();check(child>=0);if(child==0){close(victim);if(!storageFixtureRestrict(img,true))_exit(77);int nullfd=open("/dev/null",O_WRONLY);if(nullfd<0)_exit(5);close(nullfd);int zero=open("/dev/zero",O_WRONLY);if(zero>=0){close(zero);_exit(6);}if(errno!=EACCES&&errno!=EPERM)_exit(7);int denied=open(other,O_WRONLY|O_TRUNC);if(denied>=0){close(denied);_exit(1);}if(errno!=EACCES&&errno!=EPERM)_exit(2);int allowed=open(image,O_WRONLY);if(allowed<0)_exit(3);if(pwrite(allowed,"z",1,0)!=1)_exit(4);close(allowed);_exit(0);}int status{};check(waitpid(child,&status,0)==child&&WIFEXITED(status));if(WEXITSTATUS(status)==77)std::cout<<"Landlock unavailable; real checker route must refuse.\n";else{check(WEXITSTATUS(status)==0);std::cout<<"Landlock: working-file write permitted, unrelated-file write refused.\n";}
pid_t ro=fork();check(ro>=0);if(ro==0){close(victim);if(!storageFixtureRestrict(img,false))_exit(77);int denied=open(image,O_WRONLY);if(denied>=0){close(denied);_exit(1);}if(errno!=EACCES&&errno!=EPERM)_exit(2);int nullfd=open("/dev/null",O_WRONLY);if(nullfd<0)_exit(3);close(nullfd);_exit(0);}check(waitpid(ro,&status,0)==ro&&WIFEXITED(status));if(WEXITSTATUS(status)==77)std::cout<<"Landlock read-only unavailable.\n";else{check(WEXITSTATUS(status)==0);std::cout<<"Landlock: read-only image write denied, null device permitted.\n";}
close(img);close(victim);unlink(image);unlink(other);
std::istringstream consent("COPY OFFLINE\nREPAIR COPY\n");std::ostringstream output;check(recoverImageCopy("/dev/null","/tmp",consent,output)==2);check(output.str().find("REFUSED")!=output.str().npos);auto live=collectStorageRecovery();check(!storageRecoveryReport(live).empty());std::cout<<n<<" storage recovery checks passed\n";
}
