// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/backup_policy.hpp"
#include "syspulse/native/admin_request.hpp"
#include "syspulse/native/child_capture.hpp"
#include <array>
#include <cerrno>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <cstdlib>
#include <unistd.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <signal.h>
using namespace syspulse::native;
namespace fs=std::filesystem;
int main(){unsigned n=0;auto check=[&](bool v,const char* label){++n;if(!v){std::cerr<<"FAIL "<<label<<'\n';std::exit(1);}};
 const std::string uuid="12345678-1234-1234-1234-123456789abc",nonce(32,'a'),tag="SysPulse-prechange-"+nonce,id="2026-12-03_12-00-01",row="  0 > "+id+" O "+tag+"\n";
 const auto config="{\"backup_device_uuid\":\""+uuid+"\",\"btrfs_mode\":\"false\",\"do_first_run\":\"false\",\"exclude\":[\"/home/user/**\"],\"exclude-apps\":[]}\n";
 check(approvedSnapshotConfig(config)==uuid,"supported config");check(!approvedSnapshotConfig(config+"x"),"trailing garbage");auto excluded=config;excluded.replace(excluded.find("/home/user/**"),13,"/usr/**");check(!approvedSnapshotConfig(excluded),"critical exclusions refused");auto btrfs=config;btrfs.replace(btrfs.find("false"),5,"true");check(!approvedSnapshotConfig(btrfs),"same-filesystem BTRFS mode not admitted");
 check(listedSnapshot(row,tag)==id,"exact listing");check(!listedSnapshot(row+row,tag),"duplicate listing");check(!listedSnapshot("0 > nope O "+tag,tag),"bad name");check(!listedSnapshot("0 > "+id+" D "+tag,tag),"wrong tag");check(!listedSnapshot(row,"different"),"wrong nonce");check(!listedSnapshot("0 > "+id+" O "+tag+" extra",tag),"extra description");
 for(unsigned fail=0;fail<8;++fail){unsigned calls=0;auto r=createReviewedSnapshot(uuid,nonce,[&](const std::vector<std::string>& a){++calls;check(a.size()>=3&&a[1]=="--snapshot-device"&&a[2]==uuid,"device pinned");if(calls==1)return Result{fail==1?1:0,fail==2,fail==3?row:fail==7?id:"old"};if(calls==2){check(a==std::vector<std::string>{"--create","--snapshot-device",uuid,"--comments",tag,"--tags","O","--scripted"},"fixed creation command");return Result{fail==4?1:0,false,fail==5?"no saved status":"Snapshot saved successfully"};}return Result{0,false,fail==6?"no match":row};});check((fail==0&&r==id)||(fail!=0&&!r),"fail closed orchestration");}
 unsigned calls=0;check(!createReviewedSnapshot("--invalid",nonce,[&](const auto&){++calls;return Result{};})&&calls==0,"invalid device no call");
 // Independently verify health evidence, including zero-exit error output.
 for(unsigned fault=0;fault<12;++fault){unsigned runs=0,checks=0;
  auto runner=[&](const std::vector<std::string>& args){++runs;if(runs==1){check(args==std::vector<std::string>{"--audit"},"fixed audit args");return Result{fault==2?1:0,fault==3,fault==4?"unconfigured package":""};}check(args==std::vector<std::string>{"-s","-o","Debug::NoLocking=true","check"},"fixed read-only apt args");return Result{fault==5?1:0,fault==6,fault==7?"":fault==8?"Reading package lists...\nE: broken\n":fault==9?"Reading package lists...\nW: warning\n":"Reading package lists...\nBuilding dependency tree...\n"};};
  bool ok=verifyPackageRecovery(runner,[&](){++checks;return !(fault==1&&checks==1)&&!(fault==10&&checks==2)&&!(fault==11&&checks==3);});
  check(ok==(fault==0),"independent package evidence fails closed");
 }
 // Actual distro binaries against a private synthetic package database. Never install.
 if(fs::exists("/usr/bin/dpkg")&&fs::exists("/usr/bin/apt-get")){
  char tmpDb[]="/tmp/sp-package-evidence-XXXXXX";check(mkdtemp(tmpDb)!=nullptr,"private package fixture");fs::path db(tmpDb);
  struct CleanupDb{fs::path p;~CleanupDb(){std::error_code ec;fs::remove_all(p,ec);}} cleanupDb{db};
  for(auto d:{"info","updates","lists/partial","cache/archives/partial"})fs::create_directories(db/d);
  const std::string package="Package: syspulse-fixture\nPriority: optional\nSection: misc\nInstalled-Size: 1\nMaintainer: Fixture <fixture@example.invalid>\nArchitecture: amd64\nVersion: 1.0\nDescription: disposable qualification fixture\n";
  auto writeStatus=[&](std::string_view state,bool broken){std::ofstream out(db/"status");out<<package<<"Status: install ok "<<state<<'\n';if(broken)out<<"Depends: syspulse-intentionally-missing (= 99.0)\n";out<<'\n';};
  auto capture=[&](const std::string& exe,const std::vector<std::string>& args){Result r{125,false,{}};auto child=spawnCaptured(exe,args,false);if(!child)return r;std::array<char,4096> buf{};for(;;){auto count=read(child->fd,buf.data(),buf.size());if(count<0&&errno==EINTR)continue;if(count<=0){if(count<0)r.truncated=true;break;}if(static_cast<size_t>(count)>65536-r.output.size()){r.truncated=true;break;}r.output.append(buf.data(),static_cast<size_t>(count));}close(child->fd);if(r.truncated)kill(child->pid,SIGKILL);int status=0;pid_t waited;do{waited=waitpid(child->pid,&status,0);}while(waited<0&&errno==EINTR);if(waited==child->pid&&WIFEXITED(status))r.code=WEXITSTATUS(status);return r;};
  writeStatus("unpacked",false);
  const auto badAudit=capture("/usr/bin/dpkg",{"--admindir="+db.string(),"--audit"});check(badAudit.code==0&&!badAudit.truncated&&!badAudit.output.empty(),"real dpkg audit reports damage despite exit zero");
  check(!verifyPackageRecovery([&](const auto&){return badAudit;},[]{return true;}),"real dpkg damaged-state output refused");
  writeStatus("installed",true);
  const auto badDeps=capture("/usr/bin/apt-get",{"-s","-o","Debug::NoLocking=true","-o","Dir::State::status="+(db/"status").string(),"-o","Dir::State::lists="+(db/"lists").string(),"-o","Dir::Cache="+(db/"cache").string(),"check"});
  check(badDeps.code==100&&!badDeps.truncated&&badDeps.output.find("syspulse-intentionally-missing")!=std::string::npos,"real apt detects missing dependency in fixture");
  check(!verifyPackageRecovery([&](const auto& a){return a==std::vector<std::string>{"--audit"}?Result{0,false,{}}:badDeps;},[]{return true;}),"real broken dependency result refused");
 }
 check(requiresSystemSnapshot(Operation::InstallNativeUpdate)&&requiresSystemSnapshot(Operation::ConfigurePackages)&&requiresSystemSnapshot(Operation::ApplyAutonomousPackageRepair)&&requiresSystemSnapshot(Operation::TrimRoot)&&!requiresSystemSnapshot(Operation::CheckPackages),"critical policy");
 check(parseAdminRequest("system-snapshot-create").has_value()&&!parseAdminRequest("system-snapshot-create /dev/sda"),"typed route");
 Job j;auto direct=commandFor(Operation::OfflineRepair,"/org/freedesktop/UDisks2/block_devices/sda1");check(direct&&!j.start(*direct),"no in-place filesystem repair without device backup");
 {
 char receiptDir[]="/tmp/sp-snapshot-receipt-XXXXXX";check(mkdtemp(receiptDir)!=nullptr,"receipt fixture");
 int fd=open(receiptDir,O_RDONLY|O_DIRECTORY|O_CLOEXEC);check(fd>=0,"receipt directory open");
 check(!persistSnapshotReceiptAt(fd,uuid,id,nonce,"bad\nlabel"),"invalid purpose");
 check(!persistSnapshotReceiptAt(fd,"wrong",id,nonce,"manual"),"invalid UUID");
 check(!persistSnapshotReceiptAt(fd,uuid,"invalid",nonce,"manual"),"invalid snapshot ID");
 check(!persistSnapshotReceiptAt(fd,uuid,id,"wrong","manual"),"invalid nonce");
 check(fchmod(fd,0755)==0&&!persistSnapshotReceiptAt(fd,uuid,id,nonce,"manual"),"nonprivate ledger refused");
 check(fchmod(fd,0700)==0&&persistSnapshotReceiptAt(fd,uuid,id,nonce,"configure-packages"),"actual durable ledger publish");
 auto record=fs::path(receiptDir)/("snapshot-"+nonce);std::ifstream f(record);std::string bytes((std::istreambuf_iterator<char>(f)),{});
 check(bytes.find("status=prechange-only\n")!=bytes.npos&&bytes.find("restore-qualified=no\n")!=bytes.npos&&bytes.find(id)!=bytes.npos&&bytes.find(uuid)!=bytes.npos,"record explicitly not restore proof");
 check(!persistSnapshotReceiptAt(fd,uuid,id,nonce,"manual"),"no overwrite of receipt");
 std::ifstream again(record);check(std::string((std::istreambuf_iterator<char>(again)),{})==bytes,"original record unchanged");
 struct stat st{};check(!lstat(record.c_str(),&st)&&(st.st_mode&0777)==0600,"receipt private");
 check(criticalHoldAt(fd).state==CriticalHoldState::Clear,"no active hold");
 check(!beginCriticalHoldAt(fd,std::string(32,'b')),"missing snapshot refused");
 check(beginCriticalHoldAt(fd,nonce),"durable active marker");
 auto hold=criticalHoldAt(fd);check(hold.state==CriticalHoldState::Pending&&hold.token==nonce&&hold.snapshotReceipt==bytes,"exact snapshot linked");
 for(unsigned fault=0;fault<9;++fault){unsigned calls=0,media=0,packages=0;
  auto candidate=hold;if(fault==1)candidate.token=std::string(32,'b');if(fault==2)candidate.snapshotReceipt.replace(candidate.snapshotReceipt.find("configure-packages"),18,"unknown");
  auto verify=verifyCriticalRecovery(candidate,[&](const std::vector<std::string>& a){++calls;check(a==std::vector<std::string>{"--list","--snapshot-device",uuid},"snapshot list fixed target");return Result{fault==4?1:0,fault==5,fault==6?row+row:row};},[&](std::string_view u){++media;return u==uuid&&fault!=3&&!(fault==7&&media==2);},[&](){++packages;return fault!=8;});
  check(verify==(fault==0),"recorded snapshot and independent evidence required");if(fault!=0&&fault!=8)check(packages==0,"no package probe after snapshot refusal");if(fault==0)check(calls==1&&media==2&&packages==1,"all positive evidence checked");
 }
 auto trim=hold;trim.snapshotReceipt.replace(trim.snapshotReceipt.find("configure-packages"),18,"trim");check(verifyCriticalRecovery(trim,[&](const auto&){return Result{0,false,row};},[&](std::string_view u){return u==uuid;},[]{return false;}),"trim snapshot evidence only; no false package requirement");
 check(!beginCriticalHoldAt(fd,nonce),"concurrent/repeated intent refused");
 check(!closeCriticalHoldAt(fd,std::string(32,'b'),false),"wrong token refused");
 check(closeCriticalHoldAt(fd,nonce,false),"command completion archived");
 check(criticalHoldAt(fd).state==CriticalHoldState::Clear&&fs::is_regular_file(fs::path(receiptDir)/("command-exited-zero-"+nonce)),"archive and clear");
 check(!beginCriticalHoldAt(fd,nonce),"completed snapshot cannot be replayed");
 const std::string second(32,'b');check(persistSnapshotReceiptAt(fd,uuid,id,second,"repair"),"second receipt");
 int channel[2];check(pipe(channel)==0,"child channel");auto pid=fork();check(pid>=0,"fork");
 if(pid==0){close(channel[0]);if(!beginCriticalHoldAt(fd,second)||write(channel[1],"Y",1)!=1)_exit(9);for(;;)pause();}
 close(channel[1]);char ready=0;check(read(channel[0],&ready,1)==1&&ready=='Y',"child persisted marker");close(channel[0]);check(kill(pid,SIGKILL)==0,"actual child killed");int status=0;check(waitpid(pid,&status,0)==pid&&WIFSIGNALED(status)&&WTERMSIG(status)==SIGKILL,"termination verified");
 check(criticalHoldAt(fd).state==CriticalHoldState::Pending&&criticalHoldAt(fd).token==second,"hold survives abrupt exit");
 check(!beginCriticalHoldAt(fd,nonce),"subsequent mutation denied");
 check(closeCriticalHoldAt(fd,second,true)&&criticalHoldAt(fd).state==CriticalHoldState::Clear,"explicit operator review archived");
 check(fs::is_regular_file(fs::path(receiptDir)/("operator-reviewed-"+second))&&!beginCriticalHoldAt(fd,second),"review not command success; no replay");
 const auto active=fs::path(receiptDir)/"active-critical-mutation";
 std::ofstream(active)<<"partial";chmod(active.c_str(),0600);check(criticalHoldAt(fd).state==CriticalHoldState::Unsafe&&!beginCriticalHoldAt(fd,nonce)&&!closeCriticalHoldAt(fd,nonce,true),"partial marker fails closed");fs::remove(active);
 fs::create_symlink(record,active);check(criticalHoldAt(fd).state==CriticalHoldState::Unsafe,"symlink fails closed");fs::remove(active);
 const std::string third(32,'c');check(persistSnapshotReceiptAt(fd,uuid,id,third,"manual")&&!beginCriticalHoldAt(fd,third),"manual snapshot cannot authorize mutation");
 check(fchmod(fd,0755)==0&&criticalHoldAt(fd).state==CriticalHoldState::Unsafe,"unsafe ledger mode");check(fchmod(fd,0700)==0,"restore fixture mode");
 close(fd);fs::remove_all(receiptDir);
 }
 if(getuid()==0){if(!fs::exists("/usr/bin/timeshift")){SystemSnapshotGuard guard;check(!guard.create(),"missing provider fail closed");}else std::cout<<"Live root snapshot deliberately not attempted.\n";std::cout<<n<<" policy checks (root: tree checks require ordinary user)\n";return 0;}
 char tmp[]="/tmp/sp-backup-policy-XXXXXX";check(mkdtemp(tmp)!=nullptr,"fixture root");fs::path root(tmp);struct Cleanup{fs::path p;~Cleanup(){std::error_code e;fs::remove_all(p,e);}} cleanup{root};
 const auto src=root/"source",dest=root/"backup",rest=root/"restore";for(auto p:{src,dest,rest})check(mkdir(p.c_str(),0700)==0,"fixture directory");fs::create_directory(src/"nested");fs::create_directory(src/"empty dir");std::ofstream(src/"nested/file")<<"before\n";std::ofstream(src/"empty");chmod((src/"nested/file").c_str(),0640);auto time=fs::last_write_time(src/"nested/file");
 auto run=[&](fs::path a,fs::path b,bool restore,std::string approval){std::istringstream in(approval);std::ostringstream out;auto rc=runDirectoryBackup(a.string(),b.string(),restore,in,out);return rc;};
 check(run(src,dest,false,"no\n")==2&&fs::is_empty(dest),"cancel leaves destination empty");check(run(src,src,false,"BACKUP TREE\n")==2,"overlap rejected");fs::create_symlink(src/"nested/file",src/"link");check(run(src,dest,false,"BACKUP TREE\n")!=0&&fs::is_empty(dest),"symlink refused");fs::remove(src/"link");fs::create_hard_link(src/"nested/file",src/"hard");check(run(src,dest,false,"BACKUP TREE\n")!=0&&fs::is_empty(dest),"hardlink refused");fs::remove(src/"hard");
 check(run(src,dest,false,"BACKUP TREE\n")==0,"actual recursive backup");auto snap=fs::directory_iterator(dest)->path();check(fs::is_regular_file(snap/"manifest"),"manifest saved");std::ofstream(src/"nested/file")<<"changed\n";fs::remove(src/"empty");check(run(snap,rest,true,"RESTORE COPY\n")==0,"actual verified restore");auto restored=fs::directory_iterator(rest)->path()/"payload";std::ifstream f(restored/"nested/file");std::string line;std::getline(f,line);check(line=="before","actual original bytes restored");struct stat st{};check(!stat((restored/"nested/file").c_str(),&st)&&(st.st_mode&0777)==0640,"mode restored");check(fs::last_write_time(restored/"nested/file")==time,"timestamp restored");check(fs::exists(restored/"empty")&&fs::is_directory(restored/"empty dir"),"empty file and directory restored");std::ifstream current(src/"nested/file");std::getline(current,line);check(line=="changed"&&!fs::exists(src/"empty"),"live source not overwritten");
 auto pending=dest/(".pending-"+nonce);fs::rename(snap,pending);check(run(pending,rest,true,"RESTORE COPY\n")!=0,"unpublished pending backup refused");fs::rename(pending,snap);std::ofstream(snap/"payload/nested/file")<<"tampered\n";auto before=std::distance(fs::directory_iterator(rest),fs::directory_iterator{});check(run(snap,rest,true,"RESTORE COPY\n")!=0&&std::distance(fs::directory_iterator(rest),fs::directory_iterator{})==before,"tampered backup rejected before publication");
 std::string receipt;check(!SystemSnapshotGuard{}.create(),"ordinary user cannot create privileged restore point directly");std::cout<<n<<" backup policy and real tree recovery checks passed\n";return 0;}
