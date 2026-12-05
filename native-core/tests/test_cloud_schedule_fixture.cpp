// SPDX-License-Identifier: GPL-3.0-or-later
// Only this separately compiled test executable substitutes the provider transport.
// No provider account, real network, system binary, or credential is involved.
#include "syspulse/native/cloud_backup.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <map>
#include <vector>
#include <algorithm>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
#include <openssl/evp.h>
using namespace syspulse::native;
namespace fs=std::filesystem;
namespace {
unsigned checks=0,calls=0,uploads=0,reads=0;
std::map<std::string,std::string> objects;
std::string type="drive",quota="{\"free\":1000000000}",configPath;
bool failRead=false,failAfterCopy=false,mutateConfig=false,corruptRead=false;
void check(bool b){++checks;if(!b){std::cerr<<"Failed fixture assertion "<<checks<<'\n';std::exit(1);}}
std::string readFile(const std::string& path){std::ifstream f(path,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
void writeFile(const std::string& path,const std::string& value){std::ofstream f(path,std::ios::binary);f<<value;f.close();chmod(path.c_str(),0600);}
std::string sha(const std::string& s){unsigned char d[32];unsigned n=0;if(EVP_Digest(s.data(),s.size(),d,&n,EVP_sha256(),nullptr)!=1||n!=32)std::abort();std::string h;for(auto c:d){h+="0123456789abcdef"[c>>4];h+="0123456789abcdef"[c&15];}return h;}
}
namespace syspulse::native {
bool fixtureCloudTransport(const std::vector<std::string>& args,const std::function<bool(const unsigned char*,std::size_t)>& recv,const std::function<bool()>& stop){
 ++calls;if(args.empty()||(stop&&stop()))return false;
 const auto config=std::find(args.begin(),args.end(),"--config");
 check(config!=args.end()&&config+1!=args.end()&&*(config+1)==configPath);
 const auto pw=std::find(args.begin(),args.end(),"--password-command");
 check(pw!=args.end()&&pw+1!=args.end()&&*(pw+1)=="/usr/bin/secret-tool lookup application syspulse-cloud profile test");
 auto send=[&](const std::string& s){return recv(reinterpret_cast<const unsigned char*>(s.data()),s.size());};
 if(args[0]=="listremotes")return send("test: "+type+"\n");
 if(args[0]=="about")return send(quota);
 if(args[0]=="copyto"){
  ++uploads;check(args.size()>3&&args[2].rfind("test:backup/sp-",0)==0&&std::find(args.begin(),args.end(),"--immutable")!=args.end());
  auto bytes=readFile(args[1]);check(!bytes.empty()&&bytes.substr(0,8)=="SPCLD001"&&bytes.find("synthetic secret fixture")==std::string::npos);
  auto it=objects.find(args[2]);if(it!=objects.end()&&it->second!=bytes)return false;
  objects[args[2]]=bytes;if(mutateConfig)writeFile(configPath,readFile(configPath)+"refresh\n");return !failAfterCopy;
 }
 if(args[0]=="cat"){
  ++reads;if(failRead||!objects.count(args[1]))return false;
  auto bytes=objects.at(args[1]);if(corruptRead&&!bytes.empty())bytes.back()^=1;return send(bytes);
 }
 return false;
}
}
int main(){
 if(!getuid())return 1;
 char tmp[]="/tmp/sp-cloud-fixture-XXXXXX";if(!mkdtemp(tmp))return 1;
 const std::string d=tmp;struct Clean{std::string p;~Clean(){std::error_code e;fs::remove_all(p,e);}} clean{d};
 for(auto name:{"source","keys","profiles","archives","account"}){fs::create_directory(d+"/"+name);chmod((d+"/"+name).c_str(),0700);}
 auto key=d+"/keys/key",profile=d+"/profiles/daily",source=d+"/source",archive=d+"/archives";
 configPath=d+"/account/rclone.conf";const std::string cipher="RCLONE_ENCRYPT_V0:\n"+std::string(100,'x')+"\n";writeFile(configPath,cipher);
 writeFile(source+"/file","synthetic secret fixture");std::ostringstream out;std::istringstream create("CREATE KEY\n");check(runCloudBackup(CloudBackupAction::CreateKey,"",key,"",create,out)==0);
 std::istringstream local("ENABLE LOCAL BACKUP\n");check(createCloudLocalProfile(profile,source,key,archive,"24",local,out)==0);
 auto enroll=[&](const char* consent,const std::string& remote="test:backup"){std::istringstream in(consent);return enrollCloudSchedule(profile,configPath,remote,in,out);};
 auto revoke=[&](const char* consent){std::istringstream in(consent);return revokeCloudSchedule(profile,in,out);};
 auto pause=[&](bool b){std::istringstream in(b?"PAUSE LOCAL BACKUP\n":"RESUME LOCAL BACKUP\n");return setCloudLocalPause(profile,b,in,out);};
 auto timer=[&](const std::string& dst,const char* consent){std::istringstream in(consent);return exportCloudScheduleTimer(profile,dst,in,out);};
 auto cloudReceipts=[&](){unsigned n=0;for(auto& x:fs::directory_iterator(d+"/profiles"))if(x.path().filename().string().rfind("daily.cloud-receipt-",0)==0)++n;return n;};
 auto grant=profile+".cloud";
 check(runCloudSchedule(profile,out)==4&&calls==0&&fs::is_empty(archive));
 check(enroll("NO\n")==2&&calls==0&&!fs::exists(grant));
 check(enroll("ENABLE CLOUD SCHEDULE\n","test:../bad")==4&&calls==0);
 writeFile(configPath,"plaintext token\n");check(enroll("ENABLE CLOUD SCHEDULE\n")==4&&calls==0);writeFile(configPath,cipher);
 chmod(configPath.c_str(),0644);check(enroll("ENABLE CLOUD SCHEDULE\n")==4&&calls==0);chmod(configPath.c_str(),0600);
 type="webdav";check(enroll("ENABLE CLOUD SCHEDULE\n")==4&&!fs::exists(grant));type="drive";
 quota="{}";check(enroll("ENABLE CLOUD SCHEDULE\n")==4&&!fs::exists(grant));quota="{\"free\":1000000000}";
 check(enroll("ENABLE CLOUD SCHEDULE\n")==0&&fs::exists(grant)&&objects.empty());
 check(enroll("ENABLE CLOUD SCHEDULE\n")==4);
 auto pinned=sha(readFile(profile)),grantHash=sha(readFile(grant));auto before=calls;
 check(runCloudSchedule(profile,out,{},std::string(64,'0'),grantHash)==4&&calls==before);
 check(runCloudSchedule(profile,out,{},pinned,std::string(64,'0'))==4&&calls==before);
 check(timer(d+"/timer","NO\n")==2&&!fs::exists(d+"/timer"));check(timer(d+"/timer","EXPORT CLOUD TIMER\n")==0);
 bool saw=false;for(auto& x:fs::directory_iterator(d+"/timer"))if(x.path().extension()==".service"){saw=true;check(readFile(x.path().string()).find("--cloud-scheduled-run \""+profile+"\" "+pinned+" "+grantHash)!=std::string::npos);}check(saw);
 check(pause(true)==0);check(runCloudSchedule(profile,out)==0&&calls==before&&objects.empty());check(pause(false)==0);
 writeFile(configPath,cipher+"changed\n");check(runCloudSchedule(profile,out)==4&&calls==before&&fs::is_empty(archive));writeFile(configPath,cipher);
 quota="{\"free\":0}";check(runCloudSchedule(profile,out)==4&&uploads==0&&cloudReceipts()==0);quota="{\"free\":1000000000}";
 failAfterCopy=true;check(runCloudSchedule(profile,out)==4&&uploads==1&&objects.size()==1&&cloudReceipts()==0);failAfterCopy=false;
 auto originalObject=objects.begin()->first,originalBytes=objects.begin()->second;
 failRead=true;check(runCloudSchedule(profile,out)==4&&uploads==2&&objects.size()==1&&cloudReceipts()==0);failRead=false;
 corruptRead=true;check(runCloudSchedule(profile,out)==4&&uploads==2&&objects.size()==1&&cloudReceipts()==0);corruptRead=false;
 quota="{\"free\":0}";check(runCloudSchedule(profile,out)==0&&uploads==2&&objects.size()==1&&cloudReceipts()==1&&objects.at(originalObject)==originalBytes);quota="{\"free\":1000000000}";
 before=calls;check(runCloudSchedule(profile,out)==0&&calls==before);
 auto verify=[&](const char* consent){std::istringstream v(consent);return verifyCloudSchedule(profile,v,out);};
 check(verify("NO\n")==2&&calls==before);auto oldUploads=uploads;
 check(verify("VERIFY CLOUD BACKUP\n")==0&&uploads==oldUploads);
 corruptRead=true;check(verify("VERIFY CLOUD BACKUP\n")==4&&uploads==oldUploads);corruptRead=false;
 objects.erase(originalObject);check(verify("VERIFY CLOUD BACKUP\n")==4&&uploads==oldUploads);objects[originalObject]=originalBytes;
 failRead=true;check(verify("VERIFY CLOUD BACKUP\n")==4&&uploads==oldUploads);failRead=false;
 check(verify("VERIFY CLOUD BACKUP\n")==0&&cloudReceipts()==1);before=calls;
 check(revoke("NO\n")==2&&fs::exists(grant));check(revoke("DISABLE CLOUD SCHEDULE\n")==0&&!fs::exists(grant)&&objects.size()==1);
 check(runCloudSchedule(profile,out)==4&&calls==before);
 // A changed configuration needs a separate consent and old timer pin must fail.
 writeFile(configPath,cipher+"new config\n");check(enroll("ENABLE CLOUD SCHEDULE\n")==0);before=calls;check(runCloudSchedule(profile,out,{},pinned,grantHash)==4&&calls==before);
 objects.erase(originalObject);mutateConfig=true;check(runCloudSchedule(profile,out)==4&&cloudReceipts()==1&&objects.size()==1);mutateConfig=false;before=calls;check(runCloudSchedule(profile,out)==4&&calls==before);
 check(revoke("DISABLE CLOUD SCHEDULE\n")==0);check(enroll("ENABLE CLOUD SCHEDULE\n")==0);check(runCloudSchedule(profile,out)==0&&objects.size()==1&&cloudReceipts()==2);
 // Independent fixture fetch and full tree restore.
 const auto fetched=d+"/archives/fetched.spc";std::istringstream fetch("FETCH ENCRYPTED\n");check(runCloudTransfer(false,fetched,key,configPath,originalObject,sha(originalBytes),fetch,out)==0&&readFile(fetched)==originalBytes);
 std::istringstream restore("RESTORE TREE\n");check(runCloudTree(false,fetched,key,d+"/restored",restore,out)==0&&readFile(d+"/restored/file")=="synthetic secret fixture");
 // Exercise the actual manual transfer path with both newly admitted backend types.
 for(auto provider:{"onedrive","box"}){type=provider;std::istringstream account("CHECK ACCOUNT\n");check(runCloudAccountCheck(configPath,"test:backup",account,out)==0);std::istringstream upload("UPLOAD ENCRYPTED\n");std::ostringstream uploadReport;check(runCloudTransfer(true,fetched,key,configPath,"test:backup",{},upload,uploadReport)==0);const auto msg=uploadReport.str();const std::string prefix="Cloud object: ";const auto start=msg.find(prefix);check(start!=std::string::npos);const auto object=msg.substr(start+prefix.size(),msg.find('\n',start)-start-prefix.size());check(objects.count(object)==1&&objects.at(object)==originalBytes);const auto target=d+"/archives/"+provider+".spc";std::istringstream download("FETCH ENCRYPTED\n");check(runCloudTransfer(false,target,key,configPath,object,sha(originalBytes),download,out)==0&&readFile(target)==originalBytes);}
 // The actual managed onboarding probe must use synthetic bytes and independently fetch/restore.
 for(auto provider:{"drive","pcloud","onedrive","box"}){type=provider;auto old=objects.size();auto w=d+"/probe-"+provider;check(runManagedCloudProbe(configPath,"test:backup",w,out)==0);check(objects.size()==old+1&&readFile(w+"/restored")=="SysPulse synthetic provider qualification v1\n");check(readFile(w+"/archive")==readFile(w+"/fetched"));check(runManagedCloudProbe(configPath,"test:backup",w,out)!=0);}
 auto beforeFail=objects.size();quota="{\"free\":0}";check(runManagedCloudProbe(configPath,"test:backup",d+"/probe-quota",out)!=0&&objects.size()==beforeFail);quota="{\"free\":1000000000}";
 corruptRead=true;check(runManagedCloudProbe(configPath,"test:backup",d+"/probe-corrupt",out)!=0&&!fs::exists(d+"/probe-corrupt/restored"));corruptRead=false;
 std::cout<<checks<<" synthetic cloud transport and scheduling assertions passed; no live provider involved\n";
}
