// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/technology_live.hpp"
#include "syspulse/native/technology_qualification.hpp"
#include "../src/local_socket_policy.hpp"
#include "../src/technology_fixture_capture.hpp"
#include "syspulse/native/admin_session.hpp"
#include <iostream>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>
#include <cstdlib>
#include <limits>
#include <sys/statvfs.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
using namespace syspulse::native;
int main(){unsigned n=0;auto ck=[&](bool v,const char* m){++n;if(!v){std::cerr<<"FAIL: "<<m<<'\n';std::exit(1);}};
 ck(technologyQualificationPrerequisites("partclone").size()==5,"all Partclone dependencies");ck(technologyQualificationPrerequisites("restic")==std::vector<std::string>{"/usr/bin/restic"},"Restic dependency");ck(technologyQualificationPrerequisites("/tmp/evil").empty(),"unknown fixture refused");
 const std::string ida(64,'a'),idb(64,'b');
 const auto entry=[](const std::string& id){return "{\"id\":\""+id+"\",\"paths\":[\"/private/not-reported\"]}";};
 const auto listing="["+entry(ida)+","+entry(idb)+"]";
 auto ids=resticSnapshotIds(listing+" \n");ck(ids&&*ids==std::vector<std::string>{ida,idb},"Restic full IDs only, preserve order");
 ids=resticSnapshotIds("[]");ck(ids&&ids->empty(),"empty repository listing");
 ck(!resticSnapshotIds(listing+"garbage"),"trailing junk");ck(!resticSnapshotIds(listing+"[]"),"second JSON document");
 ck(!resticSnapshotIds(listing.substr(0,listing.size()-1)),"truncated list");ck(!resticSnapshotIds("["+entry(ida)+","+entry(ida)+"]"),"duplicate IDs");
 ck(!resticSnapshotIds("["+entry(std::string(64,'A'))+"]"),"uppercase rejected");ck(!resticSnapshotIds("["+entry(ida.substr(0,8))+"]"),"short ID rejected");
 ck(!resticSnapshotIds("[{\"id\":null}]"),"null ID rejected");ck(!resticSnapshotIds("[{}]"),"missing ID rejected");ck(!resticSnapshotIds("{}"),"object rejected");
 ck(!resticSnapshotIds("["+entry(ida+"\\u0000")+"]"),"escaped NUL rejected");ck(!resticSnapshotIds(listing+std::string(1,'\0')),"raw NUL rejected");
 ck(!resticSnapshotIds(std::string(256*1024+1,' ')),"bounded JSON");ck(!resticSnapshotIds("["+entry(ida)+",]"),"trailing comma rejected");
 ck(!resticSnapshotIds("[{\"id\":\""+ida+"\",\"host\":\""+std::string(1,static_cast<char>(0xff))+"\"}]"),"invalid UTF8 rejected");
 ck(!resticSnapshotIds("[{\"id\":\""+ida+"\",\"id\":\""+idb+"\"}]"),"duplicate JSON member rejected");
 ck(!resticSnapshotIds("[{\"id\":\""+ida+"\",\"\\u0069d\":\""+idb+"\"}]"),"escaped duplicate member rejected");
 ck(!resticSnapshotIds("[{\"id\":\""+ida+"\",\"meta\":{\"x\":1,\"x\":2}}]"),"nested duplicate member rejected");
 ck(!resticSnapshotIds("[{\"id\":\""+ida+"\",\"x\\u0000\":1}]"),"NUL member rejected");
 ck(resticSnapshotIds("[{\"id\":\""+ida+"\",\"meta\":{\"id\":\"other\",\"description\":\"braces {[} and escaped quote \\\"\"}}]").has_value(),"distinct object scope and escaped strings");
 const auto stats=[](std::string size,std::string count,std::string snapshots){return "{\"total_size\":"+size+",\"total_file_count\":"+count+",\"snapshots_count\":"+snapshots+"}";};
 ck(resticRestoreSizeAdmitted(stats("33554432","4096","1")+" \n"),"restore admission boundary");
 ck(resticRestoreSizeAdmitted(stats("0","1","1")),"empty file allowed");
 ck(!resticRestoreSizeAdmitted(R"({"total_size":999999999,"total_size":1,"total_file_count":1,"snapshots_count":1})"),"duplicate restore-size field rejected");
 for(const auto& bad:{stats("33554433","1","1"),stats("1","4097","1"),stats("1","0","1"),stats("1","1","2"),stats("1","1","0"),stats("-1","1","1"),stats("1.0","1","1"),stats("\"1\"","1","1"),stats("18446744073709551616","1","1"),stats("1","1","1")+"{}",std::string("{}"),std::string("[]")})ck(!resticRestoreSizeAdmitted(bad),"reject invalid restore size evidence");
 if(getuid()!=0){
  char path[]="/tmp/syspulse-r182-tree-XXXXXX";auto* tmp=mkdtemp(path);ck(tmp!=nullptr,"private tree fixture");
  const std::string tree(tmp),file=tree+"/file",sub=tree+"/sub";{std::ofstream f(file);f<<"fixture";}chmod(file.c_str(),0600);
  ck(stagedRecoveryTreeAdmitted(tree),"actual staged regular file admitted");
  {char second[]="/tmp/syspulse-r187-tree-XXXXXX";auto* other=mkdtemp(second);ck(other!=nullptr,"independent tree fixture");const std::string copy(other),member=copy+"/file";{std::ofstream f(member);f<<"fixture";}chmod(member.c_str(),0600);
   ck(stagedRecoveryTreesEqual(tree,copy),"equal independent staged content");{std::ofstream f(member);f<<"changed";}ck(!stagedRecoveryTreesEqual(tree,copy),"same-size content difference");{std::ofstream f(member);f<<"fixture";}chmod(member.c_str(),0644);ck(!stagedRecoveryTreesEqual(tree,copy),"mode difference");chmod(member.c_str(),0600);
   std::filesystem::rename(member,copy+"/renamed");ck(!stagedRecoveryTreesEqual(tree,copy),"name difference");std::filesystem::rename(copy+"/renamed",member);std::filesystem::create_directory(copy+"/empty");ck(!stagedRecoveryTreesEqual(tree,copy),"empty directory difference");std::filesystem::remove(copy+"/empty");std::filesystem::create_hard_link(member,copy+"/alias");ck(!stagedRecoveryTreesEqual(tree,copy),"hardlink rejection in manifest");std::filesystem::remove_all(copy);}

  ck(stagedWorkspaceMemberAdmitted(tree,"file",false),"direct staged member");
  struct statvfs available{};ck(!statvfs(tree.c_str(),&available),"actual workspace capacity fixture");
  const auto block=static_cast<std::uint64_t>(available.f_frsize);ck(block>0,"nonzero allocation unit");
  const auto need=(16ull*1024*1024)/block+((16ull*1024*1024)%block!=0);
  ck(stagedWorkspaceCapacityAdmitted(tree,0)==(!(available.f_flag&ST_RDONLY)&&available.f_bavail>=need),"capacity matches actual filesystem reserve");
  ck(!stagedWorkspaceCapacityAdmitted(tree,std::numeric_limits<std::uint64_t>::max()),"capacity arithmetic overflow refused");
  ck(!stagedWorkspaceCapacityAdmitted(file,0),"non-directory capacity refused");
  ck(!stagedWorkspaceMemberAdmitted(tree,"file",true),"wrong member type");
  ck(!stagedWorkspaceMemberAdmitted(tree,"../file",false),"member traversal");
  ck(!stagedWorkspaceMemberAdmitted(tree,"missing",false),"missing member");
  ck(!stagedWorkspaceMemberAdmitted(tree,".",true),"self member refused");
  chmod(file.c_str(),04600);ck(!stagedRecoveryTreeAdmitted(tree),"setuid file refused");chmod(file.c_str(),02600);ck(!stagedResticRepositoryAdmitted(tree),"setgid repository file refused");chmod(file.c_str(),0600);
  chmod(tree.c_str(),01700);ck(!stagedRecoveryTreeAdmitted(tree),"special root mode refused");chmod(tree.c_str(),0700);
  std::filesystem::create_directory(sub);ck(stagedRecoveryTreeAdmitted(tree),"ordinary nested directory admitted");ck(stagedWorkspaceMemberAdmitted(tree,"sub",true),"direct directory member");
  chmod(sub.c_str(),0777);ck(!stagedRecoveryTreeAdmitted(tree),"writable child rejected");chmod(sub.c_str(),0700);
  std::filesystem::create_symlink(file,tree+"/alias");ck(!stagedRecoveryTreeAdmitted(tree),"symlink rejected");ck(!stagedWorkspaceMemberAdmitted(tree,"alias",false),"symlink member refused");std::filesystem::remove(tree+"/alias");
  std::filesystem::create_hard_link(file,tree+"/alias");ck(!stagedRecoveryTreeAdmitted(tree),"hardlink rejected");ck(!stagedWorkspaceMemberAdmitted(tree,"alias",false),"hardlink member refused");std::filesystem::remove(tree+"/alias");
  ck(mkfifo((tree+"/fifo").c_str(),0600)==0,"FIFO fixture");ck(!stagedRecoveryTreeAdmitted(tree),"FIFO rejected");std::filesystem::remove(tree+"/fifo");
  std::filesystem::resize_file(file,32ull*1024*1024+1);ck(!stagedRecoveryTreeAdmitted(tree),"aggregate size rejected");std::filesystem::resize_file(file,7);
  chmod(tree.c_str(),0755);ck(!stagedRecoveryTreeAdmitted(tree),"nonprivate root rejected");chmod(tree.c_str(),0700);
  ck(stagedResticRepositoryAdmitted(tree),"bounded regular repository tree admitted");
  std::filesystem::resize_file(file,64ull*1024*1024);ck(!stagedRecoveryTreeAdmitted(tree)&&stagedResticRepositoryAdmitted(tree),"distinct repository byte budget");
  std::filesystem::resize_file(file,256ull*1024*1024+1);ck(!stagedResticRepositoryAdmitted(tree),"repository byte cap");std::filesystem::resize_file(file,7);
  std::filesystem::create_symlink(file,sub+"/alias");ck(!stagedResticRepositoryAdmitted(tree),"repository nested symlink refusal");std::filesystem::remove(sub+"/alias");
  std::filesystem::create_hard_link(file,sub+"/alias");ck(!stagedResticRepositoryAdmitted(tree),"repository nested hardlink refusal");std::filesystem::remove(sub+"/alias");
  std::string deep=sub;for(int i=0;i<17;++i){deep+="/d";std::filesystem::create_directory(deep);}ck(!stagedResticRepositoryAdmitted(tree),"repository depth cap");
  std::filesystem::remove_all(tree);
 }
 if(getuid()!=0){
  char path[]="/tmp/syspulse-tool-fixture-XXXXXX";auto* tmp=mkdtemp(path);ck(tmp!=nullptr,"capture fixture directory");const std::string w(tmp);
  ck(!captureTechnologyFixture({"/usr/bin/true"},w),"nonfixture executable refused");
  if(adminTrustedExecutable("/usr/bin/rsync")){
   {std::ofstream f(w+"/source");f<<"private cwd fixture";}chmod((w+"/source").c_str(),0644);
   ck(captureTechnologyFixture({"/usr/bin/rsync","--no-perms","--","source","target"},w).has_value(),"real rsync executes within pinned workspace");
   struct stat st{};ck(!stat((w+"/target").c_str(),&st)&&(st.st_mode&0777)==0600,"new output private umask");
   std::ifstream f(w+"/target");std::string content;std::getline(f,content);ck(content=="private cwd fixture","relative output readback");
   chmod(w.c_str(),01700);ck(!captureTechnologyFixture({"/usr/bin/rsync","--version"},w),"special workspace permissions refused");chmod(w.c_str(),0755);ck(!captureTechnologyFixture({"/usr/bin/rsync","--version"},w),"nonprivate workspace refused");chmod(w.c_str(),0700);
   std::filesystem::create_directory_symlink(w,w+"-alias");ck(!captureTechnologyFixture({"/usr/bin/rsync","--version"},w+"-alias"),"workspace symlink refused");std::filesystem::remove(w+"-alias");
   ck(!captureTechnologyFixture({"/usr/bin/rsync",std::string("--version\0bad",13)},w),"NUL argument refused");
  }
  std::filesystem::remove_all(w);
 }
 const std::string good=R"({"type":"a{oa{sa{sv}}}","data":[{"/org/freedesktop/UDisks2/block_devices/sda1":{"org.freedesktop.UDisks2.Block":{"Device":{"type":"ay","data":[47,100,101,118,47,115,100,97,49,0]},"Size":{"type":"t","data":123456},"HintSystem":{"type":"b","data":true},"ReadOnly":{"type":"b","data":false}},"org.freedesktop.UDisks2.Filesystem":{"MountPoints":{"type":"aay","data":[[47,0]]}}}}]})";
 auto result=structuredUdisks(good);ck(result.has_value(),"typed object manager reply");ck(result->find("/dev/sda1 | 123456 bytes | system: yes | read-only: no")!=std::string::npos,"block fields");ck(result->find("Mount points: 1\n  /\n")!=std::string::npos,"mount path");ck(!structuredUdisks(good+"junk"),"trailing data");ck(!structuredUdisks("{}"),"invalid schema");ck(!structuredUdisks(std::string(256*1024+1,'x')),"size limit");ck(!structuredUdisks(good.substr(0,good.size()-1)),"truncated JSON");
 auto change=[&](std::string from,std::string to){auto a=good;auto p=a.find(from);ck(p!=a.npos,"test fixture replacement");a.replace(p,from.size(),to);return a;};
 ck(!structuredUdisks(change("123456","1,\"data\":123456")),"duplicate typed field rejected");
 ck(!structuredUdisks(change("123456","-1")),"negative size");ck(!structuredUdisks(change("\"b\",\"data\":true","\"s\",\"data\":\"true\"")),"bad type");ck(!structuredUdisks(change("49,0]","49,1]")),"missing terminator");ck(!structuredUdisks(change("47,0]","47,10,0]")),"control byte");ck(!structuredUdisks(change("sda1\"","sda/1\"")),"malformed object path");ck(structuredUdisks("{\"type\":\"a{oa{sa{sv}}}\",\"data\":[{}]}")->find("Block objects: 0")!=std::string::npos,"empty inventory");
 ck(!structuredUdisks(change("47,0]","47,46,46,0]")),"traversal mount rejected");
 ck(!structuredUdisks(change("47,0]","47,47,0]")),"double slash mount rejected");
 ck(!structuredUdisks(change("47,0]","47,97,47,0]")),"trailing slash mount rejected");
 auto escaped=structuredUdisks(change("47,0]","47,195,169,92,0]"));ck(escaped&&escaped->find("/\\xC3\\xA9\\x5C")!=std::string::npos,"unambiguous non-ASCII and backslash bytes");
 ck(!structuredUdisks(change("123456","9223372036854775808")),"size above signed supported range rejected");
 const auto second=change("sda1\"","sda2\"");
 const auto start=good.find("{\"/org/");
 const std::string duplicate=good.substr(0,good.size()-3)+","+second.substr(start+1);
 auto distinct=duplicate;auto last=distinct.rfind("49,0]");ck(last!=distinct.npos,"second device fixture");distinct.replace(last,5,"50,0]");
 auto distinctResult=structuredUdisks(distinct);ck(distinctResult&&distinctResult->find("Block objects: 2")!=std::string::npos,"two distinct devices admitted");
 ck(!structuredUdisks(duplicate),"duplicate device rejected");
 ck(!structuredUdisks(R"({"type":"a{oa{sa{sv}}}","data":[{"/org/freedesktop/UDisks2/Manager":null}]})"),"non-object interfaces rejected");
 auto pid=fork();ck(pid>=0,"fork socket fixture");if(!pid){if(!restrictLocalToolSockets())_exit(2);int fd=socket(AF_INET,SOCK_STREAM,0);if(fd>=0||errno!=EPERM)_exit(3);int fds[2];if(socketpair(AF_UNIX,SOCK_STREAM,0,fds)>=0||errno!=EPERM)_exit(4);_exit(0);}int status=0;ck(waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0,"direct socket policy");
 pid=fork();ck(pid>=0,"fork local IPC fixture");if(!pid){if(!restrictLocalToolSockets(true))_exit(2);if(socket(AF_INET,SOCK_STREAM,0)>=0||errno!=EPERM)_exit(3);int fds[2];if(socketpair(AF_UNIX,SOCK_STREAM,0,fds))_exit(4);close(fds[0]);close(fds[1]);if(socketpair(AF_INET,SOCK_STREAM,0,fds)>=0||errno!=EPERM)_exit(5);_exit(0);}ck(waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0,"fixture socket isolation allows only anonymous local IPC");
 std::cout<<n<<" typed inventory and socket policy assertions passed\n";
}
