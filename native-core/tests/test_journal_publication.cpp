// SPDX-License-Identifier: GPL-3.0-or-later
// Disposable fault injection at the journal temporary file fsync boundary.
#include "syspulse/native/update_journal.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
namespace fs=std::filesystem;
using namespace syspulse::native;
namespace {fs::path directory;int injection=0;bool injected=false;unsigned checks=0;
void require(bool b){++checks;if(!b){std::cerr<<"assertion "<<checks<<" failed\n";std::exit(1);}}
std::string read(const fs::path& p){std::ifstream f(p);return {std::istreambuf_iterator<char>(f),{}};}
void put(const fs::path& p,const std::string& text){std::ofstream(p)<<text;chmod(p.c_str(),0600);}
}
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){
 if(injection&&!injected){struct stat st{};if(!fstat(fd,&st)&&(((injection==7||injection==9)&&S_ISDIR(st.st_mode))||((injection!=7&&injection!=9)&&S_ISREG(st.st_mode)))){
  injected=true;
  if(injection==7){errno=EIO;return -1;}
  if(injection==1){put(directory/"current","unexpected-new-record\n");}
  else if(injection==2){fs::rename(directory/"current",directory/"old");put(directory/"current","unexpected-replacement\n");}
  else if(injection==3){for(const auto& entry:fs::directory_iterator(directory)){auto name=entry.path().filename().string();if(name.rfind(".journal-",0)==0){fs::rename(entry.path(),directory/"pinned-original");put(entry.path(),"substituted-temp\n");break;}}}
  else if(injection==4){errno=EIO;return -1;}
  else if(injection==5){fs::rename(directory,directory.string()+"-detached");fs::create_directory(directory);chmod(directory.c_str(),0700);put(directory/"current","replacement-directory-record\n");}
  else if(injection==6){chmod(directory.c_str(),0755);}
  else if(injection==8||injection==9){
   auto path=directory/"current";
   if(injection==8){for(const auto& entry:fs::directory_iterator(directory))if(entry.path().filename().string().rfind(".journal-",0)==0){path=entry.path();break;}}
   auto bytes=read(path);auto pos=bytes.find(std::string(64,'b'));require(pos!=std::string::npos);bytes[pos]='d';put(path,bytes);
  }
 }}
 return __real_fsync(fd);
}
int main(){char pattern[]="/tmp/sp-r106-journal-XXXXXX";const char* p=mkdtemp(pattern);require(p);const fs::path root(p);directory=root/"state";auto uid=getuid();require(ensureJournalDirectory(directory,uid));
 UpdateJournal j{"installing","3.0.0~native.r104+preview1","3.0.0~native.r105+preview1",std::string(64,'a'),std::string(64,'b'),std::string(64,'c'),"syspulse-native-recovery-ABC123",1800000000,1800000001};
 injection=1;require(!persistUpdateJournal(directory,uid,j));require(injected);require(read(directory/"current")=="unexpected-new-record\n");require(readUpdateJournal(directory,uid).status==JournalStatus::Unsafe);fs::remove(directory/"current");
 injection=0;require(persistUpdateJournal(directory,uid,j));require(readUpdateJournal(directory,uid).status==JournalStatus::Valid);
 j.phase="installed";injection=2;injected=false;require(!persistUpdateJournal(directory,uid,j));require(injected);require(read(directory/"current")=="unexpected-replacement\n");require(fs::exists(directory/"old"));fs::remove(directory/"current");fs::rename(directory/"old",directory/"current");require(readUpdateJournal(directory,uid).record.phase=="installing");
 injection=3;injected=false;require(!persistUpdateJournal(directory,uid,j));require(injected);require(readUpdateJournal(directory,uid).record.phase=="installing");bool found=false;for(const auto& entry:fs::directory_iterator(directory)){if(entry.path().filename().string().rfind(".journal-",0)==0){found=true;require(read(entry.path())=="substituted-temp\n");fs::remove(entry.path());}}require(found);require(fs::exists(directory/"pinned-original"));fs::remove(directory/"pinned-original");
 injection=4;injected=false;require(!persistUpdateJournal(directory,uid,j));require(injected);require(readUpdateJournal(directory,uid).record.phase=="installing");
 injection=5;injected=false;require(!persistUpdateJournal(directory,uid,j));require(injected);require(read(directory/"current")=="replacement-directory-record\n");require(readUpdateJournal(directory,uid).status==JournalStatus::Unsafe);fs::remove_all(directory);fs::rename(directory.string()+"-detached",directory);require(readUpdateJournal(directory,uid).record.phase=="installing");
 injection=6;injected=false;require(!persistUpdateJournal(directory,uid,j));require(injected);require(readUpdateJournal(directory,uid).status==JournalStatus::Unsafe);chmod(directory.c_str(),0700);require(readUpdateJournal(directory,uid).record.phase=="installing");
 injection=8;injected=false;require(!persistUpdateJournal(directory,uid,j));require(injected);require(readUpdateJournal(directory,uid).record.phase=="installing");
 injection=7;injected=false;require(!persistUpdateJournal(directory,uid,j));require(injected);require(readUpdateJournal(directory,uid).record.phase=="installed"); // publication happened; durability not acknowledged
 injection=0;require(persistUpdateJournal(directory,uid,j));require(readUpdateJournal(directory,uid).record.phase=="installed");injection=9;injected=false;require(!persistUpdateJournal(directory,uid,j));require(injected);require(readUpdateJournal(directory,uid).record.releaseDigest!=j.releaseDigest); // report uncertain, never erase a published record
 for(const auto& entry:fs::directory_iterator(directory)){require(entry.path().filename()=="current");}fs::remove_all(root);std::cout<<checks<<" journal publication checks passed\n";
}
