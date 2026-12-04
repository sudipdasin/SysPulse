// SPDX-License-Identifier: GPL-3.0-or-later
// Disposable filesystem qualification; never mount or touch a block device.
#include "syspulse/native/admin_session.hpp"
#include <array>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>
#include <cerrno>
#include <fcntl.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <unistd.h>
namespace syspulse::native {int storageFixtureFsck(int,bool);bool storageFixtureRestrict(int,bool);}
using namespace syspulse::native;
namespace fs=std::filesystem;
namespace {
int run(const char* exe,const std::vector<std::string>& args){std::vector<char*> av{const_cast<char*>(exe)};for(auto& a:args)av.push_back(const_cast<char*>(a.c_str()));av.push_back(nullptr);const auto p=fork();if(p<0)return -1;if(!p){int n=open("/dev/null",O_RDONLY);if(n<0||dup2(n,0)<0)_exit(125);close(n);char path[]="PATH=/usr/sbin:/usr/bin",locale[]="LC_ALL=C";char* env[]={path,locale,nullptr};execve(exe,av.data(),env);_exit(125);}int st{};pid_t w;do{w=waitpid(p,&st,0);}while(w<0&&errno==EINTR);return w==p&&WIFEXITED(st)?WEXITSTATUS(st):-1;}
bool same(const fs::path& a,const fs::path& b){std::ifstream x(a,std::ios::binary),y(b,std::ios::binary);if(!x||!y)return false;std::array<char,65536> p{},q{};while(x||y){x.read(p.data(),p.size());y.read(q.data(),q.size());if(x.gcount()!=y.gcount()||!std::equal(p.begin(),p.begin()+x.gcount(),q.begin()))return false;}return x.eof()&&y.eof()&&!x.bad()&&!y.bad();}
}
int main(){
 if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()){std::cout<<"SKIP: ordinary account required\n";return 77;}
 for(auto exe:{"/usr/sbin/mke2fs","/usr/sbin/debugfs","/usr/sbin/e2fsck"})if(!adminTrustedExecutable(exe)){std::cout<<"SKIP: trusted tool unavailable: "<<exe<<'\n';return 77;}
 char dir[]="/tmp/sp63-real-ext-XXXXXX";if(!mkdtemp(dir))return 1;struct Clean{fs::path p;~Clean(){std::error_code e;fs::remove_all(p,e);}}clean{dir};
 auto original=clean.p/"original.img",preserved=clean.p/"preserved.img",work=clean.p/"working.img";int fd=open(original.c_str(),O_CREAT|O_EXCL|O_RDWR|O_NOFOLLOW|O_CLOEXEC,0600);if(fd<0)return 1;
 if(ftruncate(fd,32*1024*1024)){close(fd);return 1;}
 pid_t p=fork();if(p<0){close(fd);return 1;}if(!p)_exit(storageFixtureRestrict(fd,true)?0:77);int st{};if(waitpid(p,&st,0)!=p||!WIFEXITED(st)){close(fd);return 1;}if(WEXITSTATUS(st)==77){close(fd);std::cout<<"SKIP: Landlock write isolation unavailable\n";return 77;}close(fd);if(WEXITSTATUS(st)!=0)return 1;
 if(run("/usr/sbin/mke2fs",{"-q","-t","ext4","-F",original.string()})!=0)return 1;
 fd=open(original.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return 1;const int cleanBefore=storageFixtureFsck(fd,false);close(fd);std::cout<<"Native isolated pristine check: "<<cleanBefore<<'\n';if(cleanBefore!=0)return 1;
 // Deliberate free-block counter inconsistency in a newly created disposable image.
 if(run("/usr/sbin/debugfs",{"-w","-R","set_super_value free_blocks_count 1",original.string()})!=0)return 1;
 std::error_code ec;if(!fs::copy_file(original,preserved,ec)||ec||!fs::copy_file(original,work,ec)||ec||!same(original,preserved)||!same(original,work))return 1;
 fd=open(work.c_str(),O_RDWR|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return 1;const int before=storageFixtureFsck(fd,false);std::cout<<"Native isolated read-only check: "<<before<<'\n';if(before!=4){close(fd);return 1;}
 const int repair=storageFixtureFsck(fd,true);std::cout<<"Native isolated preen: "<<repair<<'\n';if((repair!=0&&repair!=1)||fsync(fd)){close(fd);return 1;}
 const int after=storageFixtureFsck(fd,false);close(fd);std::cout<<"Native isolated post-check: "<<after<<'\n';if(after||!same(original,preserved)||same(original,work))return 1;
 std::cout<<"Real ext4 image preen and verification passed; original bytes unchanged. This is checker isolation qualification, not independent-disk or physical recovery acceptance.\n";return 0;
}
