// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/technology_qualification.hpp"
#include "syspulse/native/technology_live.hpp"
#include "syspulse/native/admin_session.hpp"
#include "syspulse/native/technology_evidence.hpp"
#include "technology_fixture_capture.hpp"
#include "evidence_file.hpp"
#include "private_preferences.hpp"
#include "syspulse/native/appearance.hpp"
#include <openssl/evp.h>
#include <pwd.h>
#include <ctime>
#include <cstdint>
#include <filesystem>
#include <algorithm>
#include <openssl/rand.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <array>
#include <memory>
#include <set>
namespace syspulse::native {
namespace {
namespace fs=std::filesystem;
struct Workspace {
 std::string path;
 Workspace(){char tmp[]="/tmp/syspulse-tool-fixture-XXXXXX";if(auto* p=mkdtemp(tmp))path=p;}
 ~Workspace(){if(!path.empty()){std::error_code ec;fs::remove_all(path,ec);}}
 Workspace(const Workspace&)=delete;Workspace& operator=(const Workspace&)=delete;
};
bool writeFixture(const std::string& p,std::string_view data){evidence_file::Fd f(open(p.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(f.n<0)return false;while(!data.empty()){auto n=write(f.n,data.data(),data.size());if(n<0&&errno==EINTR)continue;if(n<=0)return false;data.remove_prefix(static_cast<std::size_t>(n));}return fsync(f.n)==0;}
bool equalFile(const std::string& p,std::string_view expected){auto b=evidence_file::readStable(p,1024*1024);return b&&*b==expected;}
// Exact expected relative file names and payloads, after staged tree admission.
bool equalTree(const std::string& root,const std::vector<std::pair<std::string,std::string_view>>& expected,
               const std::set<std::string>& emptyDirs={}){
 if(!stagedRecoveryTreeAdmitted(root))return false;
 std::set<std::string> dirs=emptyDirs,seenDirs,seenFiles;
 for(const auto& dir:emptyDirs){auto parent=fs::path(dir).parent_path();while(!parent.empty()){dirs.insert(parent.generic_string());parent=parent.parent_path();}}
 for(const auto& item:expected){auto parent=fs::path(item.first).parent_path();while(!parent.empty()){dirs.insert(parent.generic_string());parent=parent.parent_path();}}
 std::error_code ec;
 for(fs::recursive_directory_iterator i(root,ec),end;!ec&&i!=end;i.increment(ec)){
  const auto relative=i->path().lexically_relative(root).generic_string();
  const auto status=i->symlink_status(ec);if(ec)return false;
  if(fs::is_directory(status)){if(!dirs.count(relative)||!seenDirs.insert(relative).second)return false;continue;}
  if(!fs::is_regular_file(status))return false;
  const auto match=std::find_if(expected.begin(),expected.end(),[&](const auto& e){return e.first==relative;});
  if(match==expected.end()||!seenFiles.insert(relative).second||!equalFile(i->path().string(),match->second))return false;
 }
 return !ec&&seenDirs==dirs&&seenFiles.size()==expected.size()&&stagedRecoveryTreeAdmitted(root);
}

}
std::vector<std::string> technologyQualificationPrerequisites(std::string_view id){
 if(id=="restic")return {"/usr/bin/restic"};
 if(id=="ddrescue")return {"/usr/bin/ddrescue"};
 if(id=="partclone")return {"/usr/sbin/mke2fs","/usr/sbin/partclone.ext4","/usr/sbin/partclone.chkimg","/usr/sbin/debugfs","/usr/sbin/e2fsck"};
 if(id=="rsync")return {"/usr/bin/rsync"};
 if(id=="e2fsprogs")return {"/usr/sbin/mke2fs","/usr/sbin/debugfs","/usr/sbin/e2fsck"};
 if(id=="rclone")return {"/usr/bin/rclone"};
 return {};
}
static TechnologyOperationResult runQualification(std::string_view id){
 if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return {4,"Ordinary account required.\n"};
 const auto tools=technologyQualificationPrerequisites(id);
 if(tools.empty())return {2,"Unknown disposable fixture route.\n"};
 for(const auto& t:tools)if(!adminTrustedExecutable(t))return {3,"NOT QUALIFIED: missing or untrusted executable: "+t+"\n"};
 Workspace work;if(work.path.empty())return {3,"NOT QUALIFIED: private fixture creation failed.\n"};
 const auto& w=work.path;const auto src=w+"/source",file=src+"/payload.txt";
 if(!stagedWorkspaceCapacityAdmitted(w,64ull*1024*1024))return {3,"NOT QUALIFIED: verified disposable workspace headroom unavailable. No fixture started.\n"};
 auto fail=[](const char* step){return TechnologyOperationResult{3,std::string("NOT QUALIFIED: ")+step+" failed or exceeded bounds. No production readiness inferred.\n"};};
 const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(195);
 // Reserve the full per-command wall limit before spawning. Keep fixture
 // time below external CTest/CLI watchdogs even as checks are added.
 auto run=[&](std::vector<std::string> a)->std::optional<std::string>{if(std::chrono::steady_clock::now()+std::chrono::seconds(25)>deadline)return {};return captureTechnologyFixture(std::move(a),w);};
 std::error_code ec;if(!fs::create_directory(src,ec)||chmod(src.c_str(),0700))return fail("fixture directory");
 constexpr std::string_view first="SysPulse independent fixture alpha\n",second="SysPulse independent fixture bravo\n";
 if(!writeFixture(file,first)||!stagedWorkspaceMemberAdmitted(w,"source",true)||!stagedRecoveryTreeAdmitted(src))return fail("fixture file and staged source admission");
 if(id=="rsync"||id=="rclone"){
  const auto dst=w+"/copy",restore=w+"/restore",nested=src+"/nested dir";
  if(!fs::create_directory(dst,ec)||chmod(dst.c_str(),0700)||!fs::create_directory(restore,ec)||chmod(restore.c_str(),0700)||!fs::create_directory(nested,ec)||chmod(nested.c_str(),0700)||!fs::create_directory(nested+"/empty dir",ec)||chmod((nested+"/empty dir").c_str(),0700)||!fs::create_directory(src+"/empty root",ec)||chmod((src+"/empty root").c_str(),0700)||!writeFixture(nested+"/empty file","")||!writeFixture(nested+"/keep.txt",first)||!writeFixture(dst+"/preserve.txt",first))return fail("copy fixture tree setup");
  // Prove that checksum mode detects same-size content changes even when
  // timestamps are indistinguishable. Copy is deliberately not mirror/delete.
  static_assert(first.size()==second.size());
  const auto retired=src+"/retired.txt",added=src+"/new file.txt";
  constexpr std::string_view binary("A\0B\xff\n",5);
  if(!writeFixture(retired,first)||!writeFixture(nested+"/binary.dat",binary))return fail("copy fixture extra payload setup");
  const auto sourceExpected=[&](std::string_view payload,bool changed){
   std::vector<std::pair<std::string,std::string_view>> e={{"payload.txt",payload},{"nested dir/empty file",""},{"nested dir/keep.txt",first},{"nested dir/binary.dat",binary}};
   e.emplace_back(changed?"new file.txt":"retired.txt",first);return e;
  };
  const auto copyExpected=[&](std::string_view payload,bool changed){auto e=sourceExpected(payload,changed);e.emplace_back("preserve.txt",first);if(changed)e.emplace_back("retired.txt",first);return e;};
  const std::set<std::string> emptyDirs={"nested dir/empty dir","empty root"};
  const auto config=w+"/empty.conf";
  if(id=="rclone"&&!writeFixture(config,""))return fail("rclone config setup");
  const auto copyTree=[&](const std::string& from,const std::string& to,bool changed){
   if(id=="rsync")return changed?run({tools[0],"-a","--checksum","--",from+"/",to+"/"}):run({tools[0],"-a","--",from+"/",to+"/"});
   return run({tools[0],"--config",config,"--checkers","1","--transfers","1","--checksum","copy","--create-empty-src-dirs",from,to});
  };
  // Whole-second timestamps avoid irrelevant filesystem precision differences.
  const struct timespec fixed[2]={{1700000000,0},{1700000000,0}};
  if(utimensat(AT_FDCWD,file.c_str(),fixed,AT_SYMLINK_NOFOLLOW)||!copyTree(src,dst,false)||!equalTree(src,sourceExpected(first,false),emptyDirs)||!equalTree(dst,copyExpected(first,false),emptyDirs))return fail("exact tree copy and independent readback");
  struct stat original{},modified{},copied{};
  if(lstat(file.c_str(),&original)||lstat((dst+"/payload.txt").c_str(),&copied)||original.st_size!=copied.st_size||original.st_mtim.tv_sec!=copied.st_mtim.tv_sec||original.st_mtim.tv_nsec!=copied.st_mtim.tv_nsec)return fail("same-size and timestamp fixture precondition");
  if(unlink(file.c_str())||!writeFixture(file,second)||utimensat(AT_FDCWD,file.c_str(),fixed,AT_SYMLINK_NOFOLLOW)||lstat(file.c_str(),&modified)||modified.st_size!=original.st_size||modified.st_mtim.tv_sec!=original.st_mtim.tv_sec||modified.st_mtim.tv_nsec!=original.st_mtim.tv_nsec||unlink(retired.c_str())||!writeFixture(added,first))return fail("same-size same-time change setup");
  if(!copyTree(src,dst,true)||!equalTree(src,sourceExpected(second,true),emptyDirs)||!equalTree(dst,copyExpected(second,true),emptyDirs)||!copyTree(dst,restore,false)||!equalTree(restore,copyExpected(second,true),emptyDirs)||!equalTree(dst,copyExpected(second,true),emptyDirs)||!equalTree(src,sourceExpected(second,true),emptyDirs)||(id=="rclone"&&!equalFile(config,"")))return fail("checksum change, non-deleting copy and independent binary tree restore");
 }else if(id=="e2fsprogs"){
  const auto disk=w+"/disk.ext4";
  if(!writeFixture(disk,"")||truncate(disk.c_str(),32*1024*1024)||!run({tools[0],"-q","-t","ext4","-F","-d",src,disk}))return fail("create private regular-file EXT4 image");
  auto before=technologyEvidence({"image-fingerprint",disk});if(before.status||!run({tools[2],"-fn",disk}))return fail("offline read-only filesystem check");
  auto after=technologyEvidence({"image-fingerprint",disk});auto readback=run({tools[1],"-R","cat /payload.txt",disk});
  auto finalImage=technologyEvidence({"image-fingerprint",disk});
  if(after.status||finalImage.status||before.report!=after.report||before.report!=finalImage.report||!readback||*readback!=first||!equalFile(file,first))return fail("unchanged image and independent payload verification");
 }else if(id=="ddrescue"){
  const auto image=w+"/image",map=w+"/map",input=src+"/rescue-source";
  std::string payload(65536,'a');for(std::size_t i=32768;i<payload.size();++i)payload[i]=static_cast<char>(i%251);
  if(!writeFixture(input,payload)||!run({tools[0],"-n","-s","32768",input,image,map})||!equalFile(image,std::string_view(payload).substr(0,32768)))return fail("ddrescue bounded partial copy");
  if(!run({tools[0],"-n",input,image,map})||!equalFile(image,payload)||!equalFile(input,payload))return fail("map-based resume, unchanged source and readback");
  auto b=evidence_file::readStable(map,1024*1024);auto m=b?parseRescueMap(*b):std::nullopt;if(!m||m->rescued!=payload.size()||m->represented!=payload.size())return fail("final map readback");
 }else if(id=="partclone"){
  const auto disk=w+"/disk.ext4",image=w+"/clone.img",restored=w+"/restored.ext4",log=w+"/partclone.log";
  if(!writeFixture(disk,"")||truncate(disk.c_str(),32*1024*1024)||!run({tools[0],"-q","-t","ext4","-F","-d",src,disk}))return fail("create regular-file EXT4 fixture");
  const auto original=technologyEvidence({"image-fingerprint",disk});
  if(original.status||!run({tools[1],"-c","-s",disk,"-o",image,"-L",log}))return fail("Partclone capture");
  const auto captured=technologyEvidence({"image-fingerprint",image});
  if(captured.status||!run({tools[2],"-s",image,"-L",log}))return fail("Partclone image check");
  const auto checked=technologyEvidence({"image-fingerprint",image});if(checked.status||captured.report!=checked.report)return fail("Partclone unchanged image check");
  if(!run({tools[1],"-r","--restore_raw_file","-s",image,"-o",restored,"-L",log}))return fail("Partclone regular-file restore");
  const auto before=technologyEvidence({"image-fingerprint",restored});
  if(before.status||!run({tools[4],"-fn",restored}))return fail("Partclone restored filesystem check");
  const auto after=technologyEvidence({"image-fingerprint",restored});if(after.status||before.report!=after.report)return fail("unchanged restored filesystem");
  auto readback=run({tools[3],"-R","cat /payload.txt",restored});
  const auto finalSource=technologyEvidence({"image-fingerprint",disk}),finalClone=technologyEvidence({"image-fingerprint",image}),finalRestore=technologyEvidence({"image-fingerprint",restored});
  if(!readback||*readback!=first||finalSource.status||finalClone.status||finalRestore.status||original.report!=finalSource.report||captured.report!=finalClone.report||before.report!=finalRestore.report||!equalFile(file,first))return fail("independent restored payload and unchanged source/clone readback");
 }else{
  const auto repo=w+"/repo",key=w+"/fixture-password",r1=w+"/restore-one",r2=w+"/restore-two";
  std::array<unsigned char,32> random{};if(RAND_bytes(random.data(),random.size())!=1)return fail("fixture secret generation");std::string password;for(auto b:random){password+="0123456789abcdef"[b>>4];password+="0123456789abcdef"[b&15];}password+='\n';if(!writeFixture(key,password))return fail("fixture secret file");
  auto restic=[&](std::vector<std::string> a){std::vector<std::string> cmd{tools[0],"--no-cache","--repo",repo,"--password-file",key};cmd.insert(cmd.end(),a.begin(),a.end());return run(std::move(cmd));};
  if(!stagedRecoveryTreeAdmitted(src)||!fs::create_directory(repo,ec)||chmod(repo.c_str(),0700)||!restic({"init"})||!stagedResticRepositoryAdmitted(repo)||!restic({"backup","--one-file-system",src})||!stagedResticRepositoryAdmitted(repo))return fail("Restic init and snapshot one");
  if(unlink(file.c_str())||!writeFixture(file,second)||!restic({"backup","--one-file-system",src})||!stagedResticRepositoryAdmitted(repo))return fail("Restic changed snapshot");
  auto listing=restic({"snapshots","--json"});auto ids=listing?resticSnapshotIds(*listing):std::nullopt;if(!ids||ids->size()!=2||!restic({"check","--read-data"}))return fail("two snapshots and repository read-data integrity");
  for(const auto& id:*ids){auto stats=restic({"stats","--mode","restore-size","--json",id});if(!stats||!resticRestoreSizeAdmitted(*stats))return fail("snapshot restore size admission");}
  if(!fs::create_directory(r1,ec)||chmod(r1.c_str(),0700)||!fs::create_directory(r2,ec)||chmod(r2.c_str(),0700)||!restic({"restore",(*ids)[0],"--target",r1,"--verify"})||!restic({"restore",(*ids)[1],"--target",r2,"--verify"}))return fail("two independent restores");
  if(!stagedResticRepositoryAdmitted(repo)||!stagedRecoveryTreeAdmitted(r1)||!stagedRecoveryTreeAdmitted(r2))return fail("restored tree admission");
  const auto a=r1+file,b=r2+file;if(!((equalFile(a,first)&&equalFile(b,second))||(equalFile(a,second)&&equalFile(b,first))))return fail("historical payload comparison");
 }
 return {0,"PASS: "+std::string(id)+" disposable local fixture and independent readback. No production repository or device used. This result alone does not authorize live data mutation.\n"};
}
namespace {
constexpr std::size_t receiptSize=45;
using Digest=std::array<unsigned char,32>;
// Hash the exact trusted executable bytes before and after a test. Advisory
// history only: shared libraries, configuration and environment can still change.
std::optional<Digest> fixtureIdentity(std::string_view id){
 const auto tools=technologyQualificationPrerequisites(id);if(tools.empty())return {};
 std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(),EVP_MD_CTX_free);
 if(!ctx||EVP_DigestInit_ex(ctx.get(),EVP_sha256(),nullptr)!=1)return {};
 const auto update=[&](std::string_view value){return EVP_DigestUpdate(ctx.get(),value.data(),value.size())==1&&EVP_DigestUpdate(ctx.get(),"\0",1)==1;};
 if(!update("SysPulse-R191-fixture-v10")||!update(id))return {};
 const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(8);
 std::array<char,65536> buf{};
 for(const auto& path:tools){
  if(!adminTrustedExecutable(path)||!update(path))return {};
  evidence_file::Fd fd(open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NONBLOCK));struct stat before{},after{},current{};
  if(fd.n<0||fstat(fd.n,&before)||!S_ISREG(before.st_mode)||before.st_uid!=0||(before.st_mode&0022)||before.st_size<=0||before.st_size>128LL*1024*1024||!update(std::to_string(before.st_size)))return {};
  std::uint64_t bytes=0;
  for(;;){if(std::chrono::steady_clock::now()>deadline)return {};auto n=read(fd.n,buf.data(),buf.size());if(n<0&&errno==EINTR)continue;if(n<0)return {};if(!n)break;bytes+=static_cast<std::uint64_t>(n);if(bytes>static_cast<std::uint64_t>(before.st_size)||EVP_DigestUpdate(ctx.get(),buf.data(),static_cast<std::size_t>(n))!=1)return {};}
  if(bytes!=static_cast<std::uint64_t>(before.st_size)||fstat(fd.n,&after)||stat(path.c_str(),&current)||!evidence_file::same(before,after)||!evidence_file::same(before,current)||!adminTrustedExecutable(path))return {};
 }
 Digest result{};unsigned int count=0;if(EVP_DigestFinal_ex(ctx.get(),result.data(),&count)!=1||count!=result.size())return {};return result;
}
evidence_file::Fd receiptHome(){
 if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return evidence_file::Fd();
 struct passwd account{},*found=nullptr;std::array<char,16384> buf{};
 if(getpwuid_r(getuid(),&account,buf.data(),buf.size(),&found)||!found||!account.pw_dir)return evidence_file::Fd();
 auto fd=evidence_file::openPath(account.pw_dir,true);struct stat st{};
 if(fd.n<0||fstat(fd.n,&st)||st.st_uid!=getuid()||(st.st_mode&0022))return evidence_file::Fd();
 return fd;
}
std::string receiptName(std::string_view id){return ".syspulse-tech-"+std::string(id);}
bool validReceipt(std::string_view bytes){return bytes.size()==receiptSize&&bytes.substr(0,4)=="SPT1"&&(bytes[4]=='P'||bytes[4]=='F');}
std::uint64_t receiptEpoch(std::string_view bytes){std::uint64_t epoch=0;for(std::size_t i=5;i<13;++i)epoch=(epoch<<8)|static_cast<unsigned char>(bytes[i]);return epoch;}
bool saveReceipt(std::string_view id,bool pass,const std::optional<Digest>& digest){
 auto home=receiptHome();if(home.n<0)return false;
 evidence_file::Fd lock(lockPreferenceWrites(home.n));if(lock.n<0)return false;
 const auto name=receiptName(id);struct stat st{};std::optional<private_preferences::Record> old;
 if(!fstatat(home.n,name.c_str(),&st,AT_SYMLINK_NOFOLLOW)){old=private_preferences::readRecord(home.n,name.c_str(),receiptSize,receiptSize);if(!old||!validReceipt(old->bytes))return false;}else if(errno!=ENOENT)return false;
 const auto now=std::time(nullptr);if(now<=0)return false;
 std::string data="SPT1";data+=pass?'P':'F';const auto epoch=static_cast<std::uint64_t>(now);
 for(int shift=56;shift>=0;shift-=8)data+=static_cast<char>((epoch>>shift)&255);
 const auto hash=digest.value_or(Digest{});data.append(reinterpret_cast<const char*>(hash.data()),hash.size());
 return private_preferences::publish(home.n,name.c_str(),data,old?&old->info:nullptr);
}
}
std::string technologyQualificationHistory(std::string_view id){
 if(technologyQualificationPrerequisites(id).empty())return "No disposable fixture route.";
 auto home=receiptHome();if(home.n<0)return "Private receipt storage unavailable; no saved qualification established.";
 const auto name=receiptName(id);auto record=private_preferences::readRecord(home.n,name.c_str(),receiptSize,receiptSize);
 if(!record||!validReceipt(record->bytes))return "No valid private receipt; not qualified from history.";
 const auto now=std::time(nullptr);const auto epoch=receiptEpoch(record->bytes);
 if(now<=0||!epoch||epoch>static_cast<std::uint64_t>(now))return "Invalid receipt time; rerun fixture.";
 if(record->bytes[4]=='F')return "Last recorded fixture did not pass; rerun after resolving blockers.";
 const auto digest=fixtureIdentity(id);
 if(!digest||record->bytes.compare(13,32,reinterpret_cast<const char*>(digest->data()),32)!=0)return "Executable identity changed or unavailable; rerun fixture.";
 if(static_cast<std::uint64_t>(now)-epoch>7*24*60*60)return "Receipt older than seven days; rerun fixture.";
 return "Historical fixture PASS; current executable bytes match; recorded UTC epoch "+std::to_string(epoch)+". Advisory only; rerun before real operations.";
}
TechnologyOperationResult technologyQualification(std::string_view id){
 if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||technologyQualificationPrerequisites(id).empty())return runQualification(id);
 const auto before=fixtureIdentity(id);
 // Missing tools retain their precise refusal. Never start without a
 // successful pre-execution byte identity, even if availability changes.
 if(!before){
  std::string reason="executable identity unavailable before execution";
  for(const auto& tool:technologyQualificationPrerequisites(id))if(!adminTrustedExecutable(tool)){reason="missing or untrusted executable: "+tool;break;}
  auto result=TechnologyOperationResult{3,"NOT QUALIFIED: "+reason+"; no fixture started.\n"};
  if(saveReceipt(id,false,std::nullopt))result.report+="Private advisory failure receipt recorded.\n";
  return result;
 }
 auto result=runQualification(id);
 const auto after=fixtureIdentity(id);
 if(result.status==0&&(!before||!after||*before!=*after))result={3,"NOT QUALIFIED: executable identity changed or could not be established; no readiness inferred.\n"};
 if(saveReceipt(id,result.status==0,after))result.report+="Private advisory qualification receipt recorded.\n";
 else result.report+="Private receipt unavailable; no saved qualification established.\n";
 if(id=="rclone")result.report+="Distribution executable and local backend only; managed signed adapter and cloud accounts not qualified.\n";
 return result;
}

}
