// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/update_check.hpp"
#include <array>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>
using namespace syspulse::native;
namespace fs=std::filesystem;
int main(int argc,char** argv){
 unsigned checks=0;auto check=[&](bool b){++checks;if(!b){std::cerr<<"failed "<<checks<<'\n';std::exit(1);}};
 char name[]="/tmp/syspulse-recovery-test-XXXXXX";auto d=mkdtemp(name);check(d);fs::path root(d),a=root/"installed",b=root/"prior";
 struct Cleanup{fs::path p;~Cleanup(){std::error_code e;fs::remove_all(p,e);}} cleanup{root};
 std::array<const char*,9> names{{"usr/bin/syspulse-native-preview","usr/bin/syspulse-native-inspect","usr/bin/syspulse-native-sample","usr/bin/syspulse-native-admin-session","usr/bin/syspulse-native-memory-helper","usr/bin/syspulse-native-package-helper","usr/bin/syspulse-native-update-helper","usr/share/polkit-1/actions/org.syspulse.native.admin-session.policy","usr/share/syspulse-native-preview/update-keys/alpha.gpg"}};
 for(auto p:{a,b})for(auto n:names){fs::create_directories((p/n).parent_path());std::ofstream(p/n)<<n;}
 check(nativeRecoveryMatches(a,b));
 for(auto n:names){std::ofstream(b/n)<<"changed";check(!nativeRecoveryMatches(a,b));std::ofstream(b/n)<<n;check(nativeRecoveryMatches(a,b));}
 fs::remove(b/names[0]);check(!nativeRecoveryMatches(a,b));fs::create_symlink(a/names[0],b/names[0]);check(!nativeRecoveryMatches(a,b));fs::remove(b/names[0]);check(mkfifo((b/names[0]).c_str(),0600)==0);check(!nativeRecoveryMatches(a,b));fs::remove(b/names[0]);std::ofstream(b/names[0])<<names[0];
 fs::rename(b/"usr/bin",b/"usr/bin-real");fs::create_directory_symlink(b/"usr/bin-real",b/"usr/bin");check(!nativeRecoveryMatches(a,b));fs::remove(b/"usr/bin");fs::rename(b/"usr/bin-real",b/"usr/bin");check(nativeRecoveryMatches(a,b));
 check(argc==2);
 check(!nativeCandidateLayout(b));
 fs::copy_file(argv[1],b/names.back(),fs::copy_options::overwrite_existing);
 for(unsigned i=0;i<7;++i)check(chmod((b/names[i]).c_str(),0755)==0);
 for(const auto name:{"usr/share/applications/syspulse-native-preview.desktop","usr/share/doc/syspulse-native-preview/BUILD-TESTS.txt","usr/share/doc/syspulse-native-preview/COPYING","usr/share/doc/syspulse-native-preview/README.Debian","usr/share/doc/syspulse-native-preview/copyright","usr/share/doc/syspulse-native-preview/gcc-runtime-copyright","usr/share/icons/hicolor/scalable/apps/syspulse-native-preview.svg"}){fs::create_directories((b/name).parent_path());std::ofstream(b/name)<<name;chmod((b/name).c_str(),0644);}
 for(auto it=fs::recursive_directory_iterator(b);it!=fs::recursive_directory_iterator();++it)if(it->is_directory())chmod(it->path().c_str(),0755);
 chmod((b/names[7]).c_str(),0644);chmod((b/names[8]).c_str(),0644);
 check(nativeCandidateLayout(b));check(chmod((b/names[0]).c_str(),0777)==0);check(!nativeCandidateLayout(b));check(chmod((b/names[0]).c_str(),0755)==0);
 check(chmod((b/names[1]).c_str(),04755)==0);check(!nativeCandidateLayout(b));check(chmod((b/names[1]).c_str(),0755)==0);
 fs::create_hard_link(b/names[0],root/"alias");check(!nativeCandidateLayout(b));fs::remove(root/"alias");check(nativeCandidateLayout(b));
 std::ofstream(b/names.back())<<"not pinned";check(!nativeCandidateLayout(b));
 UpdateCheck r;r.authenticated=r.newer=true;r.bytes=1;r.digest=std::string(64,'a');check(!nativePayloadMatches(r,root/"missing"));check(mkfifo((root/"fifo").c_str(),0600)==0);check(!nativePayloadMatches(r,root/"fifo"));fs::create_symlink(a/names[0],root/"link");check(!nativePayloadMatches(r,root/"link"));
 std::cout<<checks<<" recovery baseline and non-regular file checks passed\n";
}
