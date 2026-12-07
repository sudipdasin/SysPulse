// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/cloud_backup.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <cstdlib>
#include <ctime>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/file.h>
#include <fcntl.h>
#include <openssl/evp.h>
using namespace syspulse::native;
namespace fs=std::filesystem;
int main(){if(!getuid())return 1;char p[]="/tmp/syspulse-tree-XXXXXX";if(!mkdtemp(p))return 1;const std::string d=p;struct Cleanup{std::string p;~Cleanup(){fs::remove_all(p);}}cleanup{d};int checks=0;auto c=[&](bool b){++checks;if(!b){std::cerr<<"check "<<checks<<" failed\n";std::exit(1);}};auto write=[](const std::string& p,const std::string& s){std::ofstream f(p,std::ios::binary);f<<s;};auto read=[](const std::string& p){std::ifstream f(p,std::ios::binary);return std::string(std::istreambuf_iterator<char>(f),{});};const auto key=d+"/key",key2=d+"/key2",source=d+"/source",arc=d+"/archive",dest=d+"/restore";std::ostringstream out;for(auto k:{key,key2}){std::istringstream in("CREATE KEY\n");c(runCloudBackup(CloudBackupAction::CreateKey,"",k,"",in,out)==0);}fs::create_directories(source+"/sub/empty-dir");std::string payload(65536,'z');write(source+"/a",payload+payload);write(source+"/sub/b",payload);write(source+"/sub/empty","");std::string noisy;unsigned x=1531;for(unsigned i=0;i<65536;i++){x=x*1664525u+1013904223u;noisy+=static_cast<char>(x>>24);}write(source+"/raw",noisy);auto call=[&](bool seal,const std::string& s,const std::string& k,const std::string& o,const char* consent,bool stop=false){std::istringstream in(consent);out.str("");int r=runCloudTree(seal,s,k,o,in,out,[stop]{return stop;});if(r!=0)std::cerr<<out.str();return r;};
 c(call(true,source,key,arc,"NO\n")==2&&!fs::exists(arc));c(call(true,source,key,arc,"SEAL TREE\n")==0);c(fs::file_size(arc)<payload.size()*2);c(call(false,arc,key,dest,"RESTORE TREE\n")==0);c(read(dest+"/a")==payload+payload);c(read(dest+"/sub/b")==payload);c(read(dest+"/raw")==noisy);c(fs::is_directory(dest+"/sub/empty-dir")&&fs::file_size(dest+"/sub/empty")==0);c(call(false,arc,key,dest,"RESTORE TREE\n")!=0&&read(dest+"/raw")==noisy);c(call(false,arc,key2,d+"/bad-dest","RESTORE TREE\n")!=0&&!fs::exists(d+"/bad-dest"));auto enc=read(arc);for(auto off:{std::size_t(0),std::size_t(9),enc.size()-1}){auto b=enc;b[off]^=1;write(d+"/bad",b);c(call(false,d+"/bad",key,d+"/bad-dest","RESTORE TREE\n")!=0&&!fs::exists(d+"/bad-dest"));}write(d+"/bad",enc.substr(0,enc.size()-1));c(call(false,d+"/bad",key,d+"/bad-dest","RESTORE TREE\n")!=0);c(call(true,source,key,d+"/cancel","SEAL TREE\n",true)!=0);fs::create_symlink(source+"/a",source+"/link");c(call(true,source,key,d+"/link-archive","SEAL TREE\n")!=0);fs::remove(source+"/link");fs::create_hard_link(source+"/a",source+"/hard");c(call(true,source,key,d+"/hard-archive","SEAL TREE\n")!=0);fs::remove(source+"/hard");write(source+"/.secret","private");c(call(true,source,key,d+"/hidden-archive","SEAL TREE\n")!=0);fs::remove(source+"/.secret");c(!mkfifo((source+"/pipe").c_str(),0600));c(call(true,source,key,d+"/pipe-archive","SEAL TREE\n")!=0);fs::remove(source+"/pipe");fs::create_directory(source+"/out");chmod((source+"/out").c_str(),0700);c(call(true,source,key,source+"/out/archive","SEAL TREE\n")!=0);fs::remove(source+"/out");c(call(true,d,key,d+"/self-archive","SEAL TREE\n")!=0);c(call(true,source,key,d+"/second","SEAL TREE\n")==0&&read(d+"/second")!=enc);struct stat st{};c(!stat((dest+"/a").c_str(),&st)&&(st.st_mode&0777)==0600);c(!stat(dest.c_str(),&st)&&(st.st_mode&0777)==0700);fs::create_directory(d+"/empty");c(call(true,d+"/empty",key,d+"/empty-arc","SEAL TREE\n")==0);c(call(false,d+"/empty-arc",key,d+"/empty-out","RESTORE TREE\n")==0&&fs::is_empty(d+"/empty-out"));// Authenticated hostile archive paths must still be rejected after decryption.
 auto num=[](std::uint64_t x){std::string r(8,'\0');for(int i=7;i>=0;--i){r[static_cast<std::size_t>(i)]=static_cast<char>(x&255);x>>=8;}return r;};
 auto invalidTree=[&](const std::string& raw,unsigned i){auto src=d+"/invalid-raw-"+std::to_string(i),encp=d+"/invalid-enc-"+std::to_string(i),outp=d+"/invalid-out-"+std::to_string(i);write(src,raw);std::istringstream yes("SEAL FILE\n");c(runCloudBackup(CloudBackupAction::Seal,src,key,encp,yes,out)==0);c(call(false,encp,key,outp,"RESTORE TREE\n")!=0&&!fs::exists(outp));};
 std::string h="SPTREE01",end(1,'\0'),dirrec(1,'\1'),filerec(1,'\2');invalidTree(h+dirrec+num(4)+"../x"+end,1);invalidTree(h+dirrec+num(2)+"/x"+end,2);invalidTree(h+dirrec+num(1)+"x"+dirrec+num(1)+"x"+end,3);invalidTree(h+filerec+num(1)+"x"+num(1024ULL*1024*1024+1)+end,4);invalidTree(h+filerec+num(1)+"x"+num(1)+std::string(1,'\2')+num(0)+end,5);invalidTree(h+end+"extra",6);invalidTree(h+dirrec+num(5)+"short",7);
 // R136 hostile but outer-authenticated archive references, and legacy decoding.
 const std::string h2="SPTREE02",rawKind(1,'\0'),refKind(1,'\3');
 auto file=[&](const std::string& name,std::uint64_t size,const std::string& data){return filerec+num(name.size())+name+num(size)+data;};
 auto literal=[&](const std::string& bytes){return rawKind+num(bytes.size())+bytes;};
 auto ref=[&](std::uint64_t i){return refKind+num(i);};
 invalidTree(h2+file("a",1,ref(0))+end,8); // forward reference
 invalidTree(h+file("a",1,literal("a"))+file("b",1,ref(0))+end,9); // v1 forbids v2 opcode
 invalidTree(h2+file("a",1,literal("a"))+file("b",2,ref(0))+end,10); // length mismatch
 invalidTree(h2+file("a",1,literal("a"))+file("b",1,ref(0))+file("c",1,ref(1))+end,11); // references cannot chain
 invalidTree(h2+file("a",1,literal("a"))+file("b",1,ref(~std::uint64_t(0)))+end,12); // overflow
 auto validFixture=[&](const std::string& header,const std::string& last,const std::string& label){auto p=d+"/"+label,encp=p+"-enc",outp=p+"-out";write(p,header+file("a",1,literal("x"))+file("b",1,last)+end);std::istringstream yes("SEAL FILE\n");c(runCloudBackup(CloudBackupAction::Seal,p,key,encp,yes,out)==0);c(call(false,encp,key,outp,"RESTORE TREE\n")==0&&read(outp+"/a")=="x"&&read(outp+"/b")=="x");};
 validFixture(h,std::string(1,'\2')+num(0),"legacy-v1");validFixture(h2,ref(0),"extended-v2");
 fs::create_directory(d+"/profiles");fs::create_directory(d+"/backups");chmod((d+"/profiles").c_str(),0700);chmod((d+"/backups").c_str(),0700);const auto profile=d+"/profiles/daily";auto enroll=[&](const std::string& p,const std::string& hours,const char* consent){std::istringstream in(consent);return createCloudLocalProfile(p,source,key,d+"/backups",hours,in,out);};c(enroll(profile,"24","NO\n")==2&&!fs::exists(profile));c(enroll(profile,"0","ENABLE LOCAL BACKUP\n")!=0);c(enroll(profile,"169","ENABLE LOCAL BACKUP\n")!=0);c(enroll(profile,"24","ENABLE LOCAL BACKUP\n")==0);c(enroll(profile,"24","ENABLE LOCAL BACKUP\n")!=0);c(runCloudLocalProfile(profile,out)==0);c(std::distance(fs::directory_iterator(d+"/backups"),fs::directory_iterator{})==1);c(runCloudLocalProfile(profile,out)==0);c(std::distance(fs::directory_iterator(d+"/backups"),fs::directory_iterator{})==1);int lk=open(profile.c_str(),O_RDONLY);c(lk>=0&&!flock(lk,LOCK_EX|LOCK_NB));c(runCloudLocalProfile(profile,out)!=0);close(lk);auto backup=fs::directory_iterator(d+"/backups")->path();auto original=read(backup.string());write(backup.string(),"tampered");c(runCloudLocalProfile(profile,out)!=0);write(backup.string(),original);c(runCloudLocalProfile(profile,out)==0);auto oldkey=read(key);write(key,std::string(32,'f'));c(runCloudLocalProfile(profile,out)!=0);write(key,oldkey);c(runCloudLocalProfile(profile,out)==0);fs::rename(source,source+"-old");fs::create_directory(source);c(runCloudLocalProfile(profile,out)!=0);fs::remove(source);fs::rename(source+"-old",source);c(runCloudLocalProfile(profile,out)==0);
 // A receipt must bind the filename to its exact object and canonical epoch.
 std::string receiptPath;
 for(const auto& e:fs::directory_iterator(d+"/profiles"))if(e.path().filename().string().rfind("daily.receipt-",0)==0)receiptPath=e.path().string();
 c(!receiptPath.empty());const auto receiptText=read(receiptPath);
 const auto alien=d+"/profiles/daily.receipt-00000000000000000000000000000000";
 fs::rename(receiptPath,alien);c(runCloudLocalProfile(profile,out)!=0);fs::rename(alien,receiptPath);
 c(runCloudLocalProfile(profile,out)==0);
 c(runCloudLocalProfile(profile,out,[]{return true;})!=0);
 auto noncanonical=receiptText;noncanonical.insert(noncanonical.find('\n')+1,"0");write(receiptPath,noncanonical);c(runCloudLocalProfile(profile,out)!=0);write(receiptPath,receiptText);c(runCloudLocalProfile(profile,out)==0);
 // Valid outer encryption of non-tree data is not a valid scheduled tree.
 // Compute ciphertext hash using OpenSSL directly; no external commands.
 auto hashFile=[&](const std::string& path){auto bytes=read(path);unsigned char digest[32];unsigned len=0;c(EVP_Digest(bytes.data(),bytes.size(),digest,&len,EVP_sha256(),nullptr)==1&&len==32);std::string h;const char* hex="0123456789abcdef";for(auto b:digest){h+=hex[b>>4];h+=hex[b&15];}return h;};
 auto substitute=[&](const std::string& raw){const auto temp=d+"/forged-plaintext",encrypted=d+"/forged-archive";write(temp,raw);std::istringstream yes("SEAL FILE\n");c(runCloudBackup(CloudBackupAction::Seal,temp,key,encrypted,yes,out)==0);fs::rename(encrypted,backup);const auto hash=hashFile(backup.string());auto text=receiptText;const auto hashStart=text.rfind('\n',text.size()-2)+1;text.replace(hashStart,64,hash);write(receiptPath,text);c(runCloudLocalProfile(profile,out)!=0);write(backup.string(),original);write(receiptPath,receiptText);c(runCloudLocalProfile(profile,out)==0);};
 substitute("not a tree");substitute(h+dirrec+num(4)+"../x"+end);substitute(h+dirrec+num(3)+"a/b"+end);substitute(h+dirrec+num(1)+"x"+dirrec+num(1)+"x"+end);
 // A second receipt with a distinct object but a duplicated timestamp fails.
 const std::string otherId="11111111111111111111111111111111";
 auto duplicate=receiptText;const auto objectStart=duplicate.find("sp-");duplicate.replace(objectStart+3,32,otherId);
 const auto duplicatePath=d+"/profiles/daily.receipt-"+otherId;write(duplicatePath,duplicate);chmod(duplicatePath.c_str(),0600);c(runCloudLocalProfile(profile,out)!=0);fs::remove(duplicatePath);c(runCloudLocalProfile(profile,out)==0);
 // R120: paused profiles must never create archives and malformed state fails closed.
 auto pause=[&](bool b,const char* token){std::istringstream in(token);return setCloudLocalPause(profile,b,in,out);};
 auto timer=[&](const std::string& p,const std::string& dst,const char* token){std::istringstream in(token);return exportCloudLocalTimer(p,dst,in,out);};
 auto restore=[&](const std::string& dst,const char* token){std::istringstream in(token);return restoreCloudLocalProfile(profile,dst,in,out);};
 c(pause(true,"NO\n")==2&&!fs::exists(profile+".paused"));c(pause(true,"PAUSE LOCAL BACKUP\n")==0);c(fs::exists(profile+".paused"));c(pause(true,"PAUSE LOCAL BACKUP\n")==0);
 out.str("");c(runCloudLocalProfile(profile,out)==0&&out.str().find("Paused:")!=std::string::npos);c(std::distance(fs::directory_iterator(d+"/backups"),fs::directory_iterator{})==1);
 c(pause(false,"NO\n")==2&&fs::exists(profile+".paused"));auto marker=read(profile+".paused");write(profile+".paused","bad");c(runCloudLocalProfile(profile,out)!=0);c(pause(false,"RESUME LOCAL BACKUP\n")!=0);write(profile+".paused",marker);c(pause(false,"RESUME LOCAL BACKUP\n")==0&&!fs::exists(profile+".paused"));c(pause(false,"RESUME LOCAL BACKUP\n")==0);
 fs::create_symlink(key,profile+".paused");c(runCloudLocalProfile(profile,out)!=0);c(pause(false,"RESUME LOCAL BACKUP\n")!=0);fs::remove(profile+".paused");c(read(key)==oldkey);
 lk=open(profile.c_str(),O_RDONLY);c(lk>=0&&!flock(lk,LOCK_EX|LOCK_NB));c(pause(true,"PAUSE LOCAL BACKUP\n")!=0);c(timer(profile,d+"/locked-timer","EXPORT LOCAL TIMER\n")!=0);close(lk);
 c(timer(profile,d+"/timer bundle","NO\n")==2&&!fs::exists(d+"/timer bundle"));c(timer(profile,d+"/timer bundle","EXPORT LOCAL TIMER\n")==0);c(timer(profile,d+"/timer bundle","EXPORT LOCAL TIMER\n")!=0);
 std::string service,timerText,unit;for(const auto& e:fs::directory_iterator(d+"/timer bundle")){if(e.path().extension()==".service"){service=read(e.path());unit=e.path().filename().string();}else if(e.path().extension()==".timer")timerText=read(e.path());}
 c(service.find("ExecStart=/usr/bin/syspulse-native-inspect --cloud-local-profile-run \""+profile+"\"")!=std::string::npos);c(service.find("NoNewPrivileges=yes")!=std::string::npos);c(timerText.find("Unit="+unit+"\n")!=std::string::npos&&timerText.find("Persistent=true")!=std::string::npos);c(timer(profile,d+"/bad%path","EXPORT LOCAL TIMER\n")!=0);c(timer(profile,d+"/bad$path","EXPORT LOCAL TIMER\n")!=0);
 c(enroll(d+"/profiles/unsafe%profile","24","ENABLE LOCAL BACKUP\n")==0);c(timer(d+"/profiles/unsafe%profile",d+"/unsafe-timer","EXPORT LOCAL TIMER\n")!=0);
 c(restore(d+"/independent-restore","NO\n")==2&&!fs::exists(d+"/independent-restore"));fs::rename(source,source+"-removed");c(restore(d+"/independent-restore","RESTORE LOCAL PROFILE\n")==0);c(read(d+"/independent-restore/a")==payload+payload&&read(d+"/independent-restore/raw")==noisy&&fs::is_directory(d+"/independent-restore/sub/empty-dir"));c(restore(d+"/independent-restore","RESTORE LOCAL PROFILE\n")!=0);c(runCloudLocalProfile(profile,out)!=0);fs::rename(source+"-removed",source);
 write(backup.string(),"tampered");c(restore(d+"/invalid-recovery","RESTORE LOCAL PROFILE\n")!=0&&!fs::exists(d+"/invalid-recovery"));write(backup.string(),original);c(runCloudLocalProfile(profile,out)==0);
 // R121: deterministic recovery at each publication boundary, with no extra snapshot.
 const auto recoverProfile=d+"/profiles/recover",recoverId=std::string(32,'a');
 c(enroll(recoverProfile,"1","ENABLE LOCAL BACKUP\n")==0);
 const auto profileHash=hashFile(recoverProfile),pending=recoverProfile+".pending";
 const auto target=d+"/backups/sp-"+recoverId+".spc";
 const auto started=std::to_string(std::time(nullptr)-1);
 const auto journal="SPPENDING1\n"+profileHash+"\n"+started+"\n"+recoverId+"\n";
 write(pending,journal);chmod(pending.c_str(),0600);
 c(runCloudLocalProfile(recoverProfile,out,{},std::string(64,'0'))!=0&&!fs::exists(target));
 c(runCloudLocalProfile(recoverProfile,out,[]{return true;},profileHash)!=0&&fs::exists(pending));
 write(pending,"malformed");c(runCloudLocalProfile(recoverProfile,out)!=0&&!fs::exists(target));write(pending,journal);
 fs::create_symlink(key,target);c(runCloudLocalProfile(recoverProfile,out)!=0&&fs::exists(pending));fs::remove(target);
 // Simulate interruption after archive publication but before receipt creation.
 fs::copy_file(backup,target);chmod(target.c_str(),0600);const auto bytes=read(target);
 fs::rename(source,source+"-gone");
 c(runCloudLocalProfile(recoverProfile,out,{},profileHash)==0&&!fs::exists(pending)&&read(target)==bytes);
 const auto receipt=recoverProfile+".receipt-"+recoverId;c(fs::exists(receipt));
 // Simulate interruption after durable receipt but before pending-marker removal.
 write(pending,journal);chmod(pending.c_str(),0600);c(runCloudLocalProfile(recoverProfile,out)==0&&!fs::exists(pending)&&read(target)==bytes);
 fs::rename(source+"-gone",source);
 c(runCloudLocalProfile(recoverProfile,out,{},profileHash)==0);
 const auto secondProfile=d+"/profiles/restart",secondId=std::string(32,'b');c(enroll(secondProfile,"1","ENABLE LOCAL BACKUP\n")==0);
 const auto secondMarker=secondProfile+".pending",secondTarget=d+"/backups/sp-"+secondId+".spc";
 write(secondMarker,"SPPENDING1\n"+hashFile(secondProfile)+"\n"+started+"\n"+secondId+"\n");chmod(secondMarker.c_str(),0600);
 c(runCloudLocalProfile(secondProfile,out)==0&&fs::exists(secondTarget)&&!fs::exists(secondMarker));
 c(runCloudLocalProfile(secondProfile,out)==0);
 c(service.find("\" "+hashFile(profile)+"\nUMask=")!=std::string::npos);
 std::cout<<checks<<" tree backup checks passed\n";
}
