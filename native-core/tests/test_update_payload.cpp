// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/update_check.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
using namespace syspulse::native;
namespace fs=std::filesystem;
int main(){
    unsigned n=0;auto check=[&](bool b){if(!b){std::cerr<<"failed check "<<n+1<<'\n';std::exit(1);}++n;};
    char name[]="/tmp/sp-payload-XXXXXX";auto tmp=mkdtemp(name);check(tmp!=nullptr);fs::path root(tmp),a=root/"actual",b=root/"expected";
    struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
    const char* names[]={"usr/bin/syspulse-native-preview","usr/bin/syspulse-native-inspect","usr/bin/syspulse-native-sample","usr/bin/syspulse-native-admin-session","usr/bin/syspulse-native-memory-helper","usr/bin/syspulse-native-package-helper","usr/bin/syspulse-native-update-helper","usr/share/polkit-1/actions/org.syspulse.native.admin-session.policy","usr/share/syspulse-native-preview/update-keys/alpha.gpg","usr/share/applications/syspulse-native-preview.desktop","usr/share/doc/syspulse-native-preview/BUILD-TESTS.txt","usr/share/doc/syspulse-native-preview/COPYING","usr/share/doc/syspulse-native-preview/README.Debian","usr/share/doc/syspulse-native-preview/copyright","usr/share/doc/syspulse-native-preview/gcc-runtime-copyright","usr/share/icons/hicolor/scalable/apps/syspulse-native-preview.svg"};
    for(auto p:{a,b}){for(auto f:names){fs::create_directories((p/f).parent_path());std::ofstream(p/f)<<f;check(chmod((p/f).c_str(),std::string_view(f).rfind("usr/bin/",0)==0?0755:0644)==0);}for(const auto& e:fs::recursive_directory_iterator(p))if(e.is_directory())check(chmod(e.path().c_str(),0755)==0);}
    check(nativeFullPayloadMatches(a,b));
    check(nativeFullPayloadMatches(a,b,geteuid()));
    check(!nativeFullPayloadMatches(a,b,geteuid()==0?1000:0));
    for(auto f:names){std::ofstream(a/f)<<"tampered";check(!nativeFullPayloadMatches(a,b));std::ofstream(a/f)<<f;check(nativeFullPayloadMatches(a,b));}
    std::ofstream(b/"unexpected")<<"extra";check(!nativeFullPayloadMatches(a,b));fs::remove(b/"unexpected");fs::create_directory(b/"unexpected");check(!nativeFullPayloadMatches(a,b));fs::remove(b/"unexpected");
    check(chmod((a/names[9]).c_str(),0666)==0);check(!nativeFullPayloadMatches(a,b));check(chmod((a/names[9]).c_str(),0644)==0);
    fs::create_hard_link(a/names[9],root/"alias");check(!nativeFullPayloadMatches(a,b));fs::remove(root/"alias");
    fs::remove(b/names[9]);fs::create_symlink(a/names[9],b/names[9]);check(!nativeFullPayloadMatches(a,b));fs::remove(b/names[9]);std::ofstream(b/names[9])<<names[9];check(chmod((b/names[9]).c_str(),0644)==0);check(nativeFullPayloadMatches(a,b));
    const char* setup[]={"usr/bin/syspulse-native-setup","usr/share/applications/syspulse-native-setup.desktop"};
    for(auto path:{a,b})for(auto file:setup){std::ofstream(path/file)<<file;check(chmod((path/file).c_str(),std::string_view(file).rfind("usr/bin/",0)==0?0755:0644)==0);}
    check(nativeFullPayloadMatches(a,b));std::ofstream(a/setup[0])<<"modified wizard";check(!nativeFullPayloadMatches(a,b));std::ofstream(a/setup[0])<<setup[0];check(nativeFullPayloadMatches(a,b));
    fs::remove(b/setup[0]);check(!nativeFullPayloadMatches(a,b));std::ofstream(b/setup[0])<<setup[0];check(chmod((b/setup[0]).c_str(),0755)==0);fs::remove(b/setup[1]);check(!nativeFullPayloadMatches(a,b));
    fs::remove(b/setup[0]);check(nativeFullPayloadMatches(a,b));
    const std::string old="3.0.0~native.r17+preview1",next="3.0.0~native.r18+preview1";
    auto plan="1 upgraded, 0 newly installed, 0 to remove and 0 not upgraded.\nInst syspulse-native-preview ["+old+"] ("+next+" local-deb [amd64])\nConf syspulse-native-preview ("+next+" local-deb [amd64])\n";
    check(nativeUpdatePlanMatches(plan,next,false,old));check(!nativeUpdatePlanMatches(plan,next,false,"3.0.0~native.r16+preview1"));check(!nativeUpdatePlanMatches(plan,next,false,next));
    auto lock=root/"dpkg.lock";check(nativePackageLockFree(lock,getuid()));int fd=open(lock.c_str(),O_CREAT|O_RDWR|O_CLOEXEC,0600);check(fd>=0);check(nativePackageLockFree(lock,getuid()));int ready[2],stop[2];check(pipe(ready)==0&&pipe(stop)==0);auto child=fork();check(child>=0);
    if(child==0){close(ready[0]);close(stop[1]);struct flock f{};f.l_type=F_WRLCK;f.l_whence=SEEK_SET;if(fcntl(fd,F_SETLK,&f)||write(ready[1],"x",1)!=1)_exit(1);char c;if(read(stop[0],&c,1)!=1)_exit(2);_exit(0);}
    close(ready[1]);close(stop[0]);char c;check(read(ready[0],&c,1)==1);check(!nativePackageLockFree(lock,getuid()));check(write(stop[1],"x",1)==1);int status=0;check(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);check(nativePackageLockFree(lock,getuid()));close(fd);close(ready[0]);close(stop[1]);
    fs::remove(lock);fs::create_symlink("/dev/null",lock);check(!nativePackageLockFree(lock,getuid()));fs::remove(lock);check(mkfifo(lock.c_str(),0600)==0);check(!nativePackageLockFree(lock,getuid()));
    std::cout<<n<<" full-payload, exact source-version and real POSIX lock checks passed\n";
}
