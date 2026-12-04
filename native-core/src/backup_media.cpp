// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/backup_media.hpp"
#include <algorithm>
#include <fstream>
namespace syspulse::native {
namespace fs=std::filesystem;
namespace {
bool number(const std::string& s){return !s.empty()&&s.size()<=10&&std::all_of(s.begin(),s.end(),[](char c){return c>='0'&&c<='9';});}
bool deviceId(const std::string& s){auto colon=s.find(':');return colon!=s.npos&&number(s.substr(0,colon))&&number(s.substr(colon+1));}
std::string readId(const fs::path& p){std::ifstream f(p/"dev");std::string s,extra;if(!(f>>s)||f>>extra||!deviceId(s))return {};return s;}
std::string devType(const fs::path& p){std::ifstream f(p/"uevent");std::string line,type;size_t bytes=0;while(std::getline(f,line)){bytes+=line.size()+1;if(bytes>8192)return {};if(line.rfind("DEVTYPE=",0)==0){if(!type.empty())return {};type=line.substr(8);}}return type;}
bool under(const fs::path& p,const fs::path& parent){auto a=p.string(),b=parent.string();return a.size()>b.size()&&a.compare(0,b.size(),b)==0&&a[b.size()]=='/';}
struct Walk {
 fs::path root,devices;std::set<fs::path> active;size_t count=0;DiskLeaves leaves;
 bool visit(const fs::path& p,unsigned depth){
  std::error_code ec;const auto path=fs::canonical(p,ec);if(ec||!under(path,devices)||depth>24||++count>256||!active.insert(path).second)return false;
  struct Pop{std::set<fs::path>& a;fs::path p;~Pop(){a.erase(p);}} pop{active,path};
  auto id=readId(path);if(id.empty()||fs::canonical(root/"dev/block"/id,ec)!=path||ec)return false;
  auto type=devType(path);
  if(type=="partition")return visit(path.parent_path(),depth+1);
  if(type!="disk")return false;
  bool any=false;auto slaveDir=path/"slaves";
  if(!fs::is_directory(slaveDir,ec)||ec)return false;
  for(fs::directory_iterator it(slaveDir,ec),end;!ec&&it!=end;it.increment(ec)){any=true;if(!visit(it->path(),depth+1))return false;}
  if(ec)return false;
  if(any)return true;
  // Unresolved virtual disks (loop, zram, NBD, etc.) are not independent media.
  if(under(path,devices/"virtual")||!fs::exists(path/"device",ec)||ec)return false;
  leaves.insert(id);return true;
 }
};
}
std::optional<DiskLeaves> backupDiskLeaves(const fs::path& sysRoot,const std::string& device){
 if(!deviceId(device))return {};
 std::error_code ec;auto root=fs::canonical(sysRoot,ec);if(ec)return {};
 Walk w{root,root/"devices",{},0,{}};
 auto path=fs::canonical(root/"dev/block"/device,ec);if(ec||!under(path,w.devices)||readId(path)!=device||!w.visit(path,0)||w.leaves.empty())return {};
 return w.leaves;
}
bool separateBackupDisks(const fs::path& sysRoot,const std::string& backup,const std::vector<std::string>& protectedDevices){
 if(protectedDevices.empty())return false;
 auto target=backupDiskLeaves(sysRoot,backup);if(!target)return false;
 for(const auto& id:protectedDevices){auto source=backupDiskLeaves(sysRoot,id);if(!source)return false;for(const auto& leaf:*source)if(target->count(leaf))return false;}
 return true;
}
}
