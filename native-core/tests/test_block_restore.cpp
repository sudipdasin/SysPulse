// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/block_capture.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
namespace fs=std::filesystem;
using namespace syspulse::native;
namespace {
struct Fd{int n;~Fd(){if(n>=0)close(n);}};
std::string read(const fs::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
void put(const fs::path& p,const std::string& data){std::ofstream(p,std::ios::binary|std::ios::trunc)<<data;if(chmod(p.c_str(),0600))throw std::runtime_error("chmod");}
}
int main(){
 unsigned checks=0;auto check=[&](bool v,const char* name){if(!v)throw std::runtime_error(name);++checks;std::cout<<"PASS: "<<name<<'\n';};
 char tmp[]="/tmp/syspulse-restore-fixture-XXXXXX";if(!mkdtemp(tmp))return 1;fs::path root(tmp);struct Cleanup{fs::path p;~Cleanup(){std::error_code e;fs::remove_all(p,e);}} cleanup{root};
 const std::string original(1024*1024,'o'),replacement(1024*1024,'x'),expected="8f990ba0b577b51cf009ea049368c16bbda1b21e1b93be07a824758bb253c39b";
 auto src=root/"healthy.img",dst=root/"damaged.img";put(src,replacement);put(dst,original);Fd dir{open(root.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC)};check(dir.n>=0,"private fixture directory");
 auto restore=[&](const std::string& leaf,const std::string& hash,const std::function<bool()>& valid){Fd a{open(src.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC)},b{open(dst.c_str(),O_RDWR|O_NOFOLLOW|O_CLOEXEC)};return detail::restoreVerifiedImageFd(a.n,b.n,dir.n,leaf,original.size(),hash,valid);};
 auto yes=[](){return true;};
 auto recover=[&](const std::string& leaf,const std::string& pre,const std::string& observed,const std::function<bool()>& valid){Fd b{open(dst.c_str(),O_RDWR|O_NOFOLLOW|O_CLOEXEC)};return detail::recoverInterruptedImageFd(b.n,dir.n,leaf,original.size(),expected,pre,observed,valid);};
 check(!restore("bad-hash",std::string(64,'0'),yes).writeStarted&&read(dst)==original&&!fs::exists(root/"bad-hash"),"incorrect expected hash prevents write and preimage");
 check(!restore("../bad",expected,yes).writeStarted,"traversal refused");
 check(!restore("no-review",expected,[]{return false;}).writeStarted,"initial stale review refused");
 auto r=restore("preimage.img",expected,yes);
 check(r.intentDurable&&r.writeStarted&&r.verified&&r.complete,"actual in-place file-image restoration committed");
 check(read(dst)==replacement&&read(src)==replacement,"target restored, source unchanged");
 check(read(root/"preimage.img")==original,"entire pre-change image preserved independently");
 auto intent=read(root/"preimage.img.restore-intent"),done=read(root/"preimage.img.restore-complete");
 check(intent.find("preimage_sha256="+r.preimageSha256)!=std::string::npos&&intent.find("source_sha256="+expected)!=std::string::npos&&done==intent+"result=verified\n","durable intent and completion linked to both hashes");
 check(!restore("preimage.img",expected,yes).writeStarted,"no duplicate transaction or overwrite");
 put(dst,original);
 auto late=restore("cancelled.img",expected,[&]{return !fs::exists(root/"cancelled.img.restore-intent");});
 check(late.intentDurable&&!late.writeStarted&&!late.complete&&read(dst)==original&&read(root/"cancelled.img")==original,"post-intent stale review blocks mutation; retains backup");
 check(!restore("different-name.img",expected,yes).writeStarted&&!fs::exists(root/"different-name.img"),"held target refuses differently named transaction");
 check(!recover("cancelled.img",r.preimageSha256,expected,yes).complete,"stale observed digest refuses recovery");
 check(recover("cancelled.img",r.preimageSha256,r.preimageSha256,yes).complete&&read(dst)==original&&read(root/"cancelled.img.interrupted-image")==original,"reviewed pre-write recovery releases target hold");
 // Actually corrupt the target after the copy, before the independent readback.
 auto corrupt=restore("corrupt.img",expected,[&]{if(fs::exists(root/"corrupt.img.restore-intent")&&read(dst)==replacement){std::fstream f(dst,std::ios::in|std::ios::out|std::ios::binary);f.put('z');}return true;});
 check(corrupt.writeStarted&&!corrupt.verified&&!corrupt.complete&&!fs::exists(root/"corrupt.img.restore-complete"),"unexpected target write prevents success");
 check(read(root/"corrupt.img")==original&&read(src)==replacement,"failed verification retains source and preimage");
 const auto corrupted=read(dst);
 check(!restore("bypass.img",expected,yes).writeStarted,"corrupted target cannot bypass hold with alternate preimage");
 check(!recover("corrupt.img",std::string(64,'0'),expected,yes).complete,"incorrect preimage digest refused");
 check(recover("corrupt.img",r.preimageSha256,"fc0f1b9f243554b642ae2af60d8f5a1116f175ce2a5fd8c1c4d130aec15b4437",yes).complete&&read(dst)==original&&read(root/"corrupt.img.interrupted-image")==corrupted,"actual partial/corrupt target rollback preserves observed bytes");
 // Real abrupt process termination once intent has been fsynced, before write.
 auto pid=fork();if(pid==0){restore("killed-before.img",expected,[&]{if(fs::exists(root/"killed-before.img.restore-intent"))kill(getpid(),SIGKILL);return true;});_exit(99);}int status=0;
 check(pid>0&&waitpid(pid,&status,0)==pid&&WIFSIGNALED(status)&&WTERMSIG(status)==SIGKILL,"actual child SIGKILL before image write");
 check(read(dst)==original&&read(root/"killed-before.img")==original&&fs::exists(root/"killed-before.img.restore-intent")&&!fs::exists(root/"killed-before.img.restore-complete"),"interrupted pre-write retains original and intent");
 check(!restore("killed-before.img",expected,yes).writeStarted,"interrupted transaction cannot replay with same preimage path");
 check(!restore("another-preimage.img",expected,yes).writeStarted,"SIGKILL hold survives across receipt names");
 check(recover("killed-before.img",r.preimageSha256,r.preimageSha256,yes).complete,"explicit pre-write interruption reconciliation");
 pid=fork();if(pid==0){restore("killed-after.img",expected,[&]{if(fs::exists(root/"killed-after.img.restore-intent")&&read(dst)==replacement)kill(getpid(),SIGKILL);return true;});_exit(99);}status=0;
 check(pid>0&&waitpid(pid,&status,0)==pid&&WIFSIGNALED(status)&&WTERMSIG(status)==SIGKILL,"actual child SIGKILL after target copy and flush");
 check(read(dst)==replacement&&read(root/"killed-after.img")==original&&fs::exists(root/"killed-after.img.restore-intent")&&!fs::exists(root/"killed-after.img.restore-complete"),"interrupted post-write remains uncommitted and preserves preimage");
 check(!restore("killed-after.img",expected,yes).writeStarted,"post-write uncertainty cannot automatically replay");
 // Recovery after actual abrupt termination of rollback itself, post-write.
 pid=fork();if(pid==0){recover("killed-after.img",r.preimageSha256,expected,[&]{if(fs::exists(root/"killed-after.img.rollback-intent")&&read(dst)==original)kill(getpid(),SIGKILL);return true;});_exit(99);}status=0;
 check(pid>0&&waitpid(pid,&status,0)==pid&&WIFSIGNALED(status)&&WTERMSIG(status)==SIGKILL,"actual child SIGKILL after recovery copy");
 check(read(dst)==original&&read(root/"killed-after.img.interrupted-image")==replacement&&!fs::exists(root/"killed-after.img.rollback-complete"),"interrupted recovery preserves previous observed bytes and restored target");
 check(!restore("post-recovery-bypass.img",expected,yes).writeStarted,"interrupted rollback remains held");
 check(recover("killed-after.img",r.preimageSha256,r.preimageSha256,yes).complete,"reviewed reconciliation finalizes already-restored target without replay");
 check(!recover("killed-after.img",r.preimageSha256,r.preimageSha256,yes).complete,"completed rollback cannot replay");
 check(restore("new-reviewed.img",expected,yes).complete&&read(dst)==replacement,"new reviewed restoration after hold cleared");
 {Fd a{open(src.c_str(),O_RDONLY|O_CLOEXEC)},b{open(src.c_str(),O_RDWR|O_CLOEXEC)};check(!detail::restoreVerifiedImageFd(a.n,b.n,dir.n,"alias.img",original.size(),expected,yes).writeStarted,"same-inode target refused");}
 {Fd a{open(src.c_str(),O_RDONLY|O_CLOEXEC)},b{open("/dev/null",O_RDWR|O_CLOEXEC)};check(!detail::restoreVerifiedImageFd(a.n,b.n,dir.n,"device.img",original.size(),expected,yes).writeStarted,"nonregular target explicitly refused");}
 check(chmod(dst.c_str(),0644)==0&&!restore("public.img",expected,yes).writeStarted,"nonprivate target refused");
 check(chmod(dst.c_str(),0600)==0,"fixture private again");
 {Fd a{open(src.c_str(),O_RDONLY|O_CLOEXEC)},b{open(dst.c_str(),O_RDWR|O_APPEND|O_CLOEXEC)};check(!detail::restoreVerifiedImageFd(a.n,b.n,dir.n,"append.img",original.size(),expected,yes).writeStarted,"append descriptor refused");}
 std::ostringstream report;check(runBlockRestoreReadiness(src.string(),dst.string(),(root/"block.img").string(),expected,report)==2,"public physical preflight refuses ordinary files");
 check(runBlockRestoreReadiness(src.string(),"/dev/null",(root/"block.img").string(),expected,report)==2&&!fs::exists(root/"block.img"),"public physical preflight refuses character device without writes");
 std::cout<<checks<<" real image restoration, rollback and interruption checks passed; physical writes disabled\n";
}
