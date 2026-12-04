// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/backup_media.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unistd.h>
using namespace syspulse::native;
namespace fs=std::filesystem;
int main(){
 unsigned n=0;auto check=[&](bool v,const char* what){++n;if(!v){std::cerr<<"FAIL: "<<what<<'\n';std::exit(1);}};
 char name[]="/tmp/sp75-topology-XXXXXX";check(mkdtemp(name)!=nullptr,"fixture");fs::path root(name);struct Clean{fs::path p;~Clean(){std::error_code e;fs::remove_all(p,e);}}clean{root};fs::create_directories(root/"dev/block");
 auto make=[&](const fs::path& path,const std::string& id,const std::string& type,bool physical){auto p=root/"devices"/path;fs::create_directories(p/"slaves");std::ofstream(p/"dev")<<id<<'\n';std::ofstream(p/"uevent")<<"DEVTYPE="<<type<<'\n';if(physical)fs::create_directory(p/"device");fs::create_directory_symlink(p,root/"dev/block"/id);return p;};
 auto disk=make("pci/a/block/sda","8:0","disk",true),part=make("pci/a/block/sda/sda1","8:1","partition",false),otherPart=make("pci/a/block/sda/sda2","8:2","partition",false),other=make("pci/b/block/sdb","8:16","disk",true),target=make("pci/b/block/sdb/sdb1","8:17","partition",false),third=make("pci/c/block/sdc","8:32","disk",true);
 auto dm=make("virtual/block/dm-0","253:0","disk",false),raid=make("virtual/block/md0","9:0","disk",false),loop=make("virtual/block/loop0","7:0","disk",false);
 fs::create_directory_symlink(part,dm/"slaves/sda1");fs::create_directory_symlink(otherPart,raid/"slaves/sda2");fs::create_directory_symlink(target,raid/"slaves/sdb1");
 check(backupDiskLeaves(root,"8:1")==DiskLeaves{"8:0"},"partition resolves parent");check(backupDiskLeaves(root,"253:0")==DiskLeaves{"8:0"},"device mapper slave resolves");check(backupDiskLeaves(root,"9:0")==DiskLeaves{"8:0","8:16"},"RAID resolves all leaves");
 check(separateBackupDisks(root,"8:17",{"8:1"}),"different backing disk");check(!separateBackupDisks(root,"8:2",{"8:1"}),"same disk different partition refused");check(!separateBackupDisks(root,"8:0",{"8:1"}),"same disk whole device refused");check(!separateBackupDisks(root,"8:2",{"253:0"}),"mapped root overlap refused");check(!separateBackupDisks(root,"9:0",{"8:1"}),"RAID target overlap refused");check(!separateBackupDisks(root,"8:17",{"9:0"}),"RAID source overlap refused");check(!separateBackupDisks(root,"8:17",{"8:1","8:16"}),"secondary protected mount overlap refused");check(separateBackupDisks(root,"8:32",{"9:0","253:0"}),"multiple layers disjoint");check(!separateBackupDisks(root,"7:0",{"8:1"}),"loop target refused");check(!separateBackupDisks(root,"8:17",{"7:0"}),"loop source refused");check(!separateBackupDisks(root,"8:17",{"0:55"}),"unknown source refused");check(!separateBackupDisks(root,"8:17",{}),"empty protected set refused");check(!backupDiskLeaves(root,"../8:0"),"invalid id refused");
 fs::create_directory_symlink(dm,dm/"slaves/cycle");check(!backupDiskLeaves(root,"253:0"),"cycle refused");fs::remove(dm/"slaves/cycle");fs::remove(dm/"slaves/sda1");check(!backupDiskLeaves(root,"253:0"),"unknown virtual device refused");
 fs::remove(root/"dev/block/8:1");fs::create_directory_symlink(other,root/"dev/block/8:1");check(!backupDiskLeaves(root,"8:1"),"mismatched device alias refused");
 fs::remove(root/"dev/block/8:1");fs::create_directory_symlink(root,root/"dev/block/8:1");check(!backupDiskLeaves(root,"8:1"),"outside device graph refused");
 if(fs::exists("/sys/dev/block/254:0")){auto real=backupDiskLeaves("/sys","254:0");if(real){check(!separateBackupDisks("/sys","254:0",{"254:0"}),"actual kernel same device refused");std::cout<<"Real sysfs disk topology resolved, same-disk refusal verified.\n";}}
 if(fs::exists("/sys/dev/block/7:0"))check(!backupDiskLeaves("/sys","7:0"),"actual loop device refused");
 std::cout<<n<<" topology assertions passed\n";
}
