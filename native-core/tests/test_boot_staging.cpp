// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/recovery_evidence.hpp"
#include "syspulse/native/backup.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
using namespace syspulse::native;
namespace fs=std::filesystem;
int main(){
 unsigned count=0;auto check=[&](bool ok){++count;if(!ok){std::cerr<<"boot staging failure "<<count<<'\n';std::exit(1);}};
 char tmp[]="/tmp/sp57-stage-XXXXXX";check(mkdtemp(tmp)!=nullptr);struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{tmp};
 auto dir=cleanup.p/"SysPulse-boot-recovery-test",source=cleanup.p/"vmlinuz-6.8.0-test",dest=dir/source.filename();fs::create_directory(dir);chmod(dir.c_str(),0700);std::ofstream(source)<<"abc";
 const std::string hash="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
 auto run=[&](std::string s,std::string d,std::string k,std::string r,std::string h,std::string consent){std::istringstream in(consent);std::ostringstream out;return stageBootArtifact(s,d,k,r,h,in,out);};
 auto stage=[&](std::string h,std::string c){return run(source,dir,"kernel","6.8.0-test",h,c);};
 if(!getuid()){check(stage(hash,"STAGE BOOT\n")==2&&!fs::exists(dest));std::cout<<"Root refusal passed; ordinary-user test required.\n";return 0;}
 check(stage(hash,"NO\n")==2&&!fs::exists(dest));check(stage(hash,"STAGE BOOT\r\n")==2&&!fs::exists(dest));check(stage(std::string(64,'0'),"STAGE BOOT\n")==1&&!fs::exists(dest));check(fs::is_empty(dir));check(stage("bad","STAGE BOOT\n")==2);check(run(source,dir,"kernel","../../x",hash,"STAGE BOOT\n")==2);check(run(source,dir,"grub","6.8.0-test",hash,"STAGE BOOT\n")==2);check(run(source,dir,"initramfs","6.8.0-test",hash,"STAGE BOOT\n")==2);
 chmod(dir.c_str(),0755);check(stage(hash,"STAGE BOOT\n")==2);chmod(dir.c_str(),0700);auto link=cleanup.p/"SysPulse-boot-recovery-link";fs::create_directory_symlink(dir,link);check(run(source,link,"kernel","6.8.0-test",hash,"STAGE BOOT\n")==2);
 auto srcdir=cleanup.p/"backup";fs::create_directory(srcdir);auto symlink=srcdir/source.filename();fs::create_symlink(source,symlink);check(run(symlink,dir,"kernel","6.8.0-test",hash,"STAGE BOOT\n")==2);fs::remove(symlink);fs::create_hard_link(source,symlink);check(stage(hash,"STAGE BOOT\n")==2);fs::remove(symlink);
 fs::create_symlink(source,dest);check(stage(hash,"STAGE BOOT\n")==2&&fs::is_symlink(dest));fs::remove(dest);
 BackupReview review;check(review.prepareVerified(source,dest,hash).has_value());std::ofstream(source,std::ios::app)<<"x";check(!review.apply().published&&!fs::exists(dest));std::ofstream(source)<<"abc";
 check(review.prepareVerified(source,dest,hash).has_value());std::ofstream(dest)<<"existing";check(!review.apply().published);std::ifstream old(dest);std::string text;old>>text;check(text=="existing");fs::remove(dest);
 check(review.prepareVerified(source,dest,hash).has_value());chmod(dir.c_str(),0755);check(!review.apply().published&&!fs::exists(dest));chmod(dir.c_str(),0700);
 check(stage(hash,"STAGE BOOT\n")==0);std::ifstream actual(dest);actual>>text;check(text=="abc");check(stage(hash,"STAGE BOOT\n")==2);std::ifstream original(source);original>>text;check(text=="abc");
 auto oversized=cleanup.p/"vmlinuz-6.8.0-huge";std::ofstream(oversized).close();fs::resize_file(oversized,256ULL*1024*1024+1);check(run(oversized,dir,"kernel","6.8.0-huge",hash,"STAGE BOOT\n")==2);auto empty=cleanup.p/"vmlinuz-6.8.0-empty";std::ofstream(empty).close();check(run(empty,dir,"kernel","6.8.0-empty",hash,"STAGE BOOT\n")==2);check(run(source,"/boot/SysPulse-boot-recovery-test","kernel","6.8.0-test",hash,"STAGE BOOT\n")==2);
 auto init=cleanup.p/"initrd.img-6.8.0-test";std::ofstream(init)<<"abc";check(run(init,dir,"initramfs","6.8.0-test",hash,"STAGE BOOT\n")==0);check(fs::file_size(dir/init.filename())==3);check(std::distance(fs::directory_iterator(dir),fs::directory_iterator{})==2);
 std::cout<<count<<" boot staging checks passed (synthetic bytes, real file transactions, no boot test).\n";
}
