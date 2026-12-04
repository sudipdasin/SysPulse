// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/admin_session.hpp"
#include "syspulse/native/backup_policy.hpp"
#include "syspulse/native/autonomous_repair.hpp"
#include "syspulse/native/usb_recovery.hpp"
#include "syspulse/native/storage_recovery.hpp"
#include "syspulse/native/storage_scan.hpp"
#include "syspulse/native/child_capture.hpp"
#include <array>
#include <cerrno>
#include <cstdlib>
#include <charconv>
#include <poll.h>
#include <string_view>
#include <sstream>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
using namespace syspulse::native;
namespace {
Result run(const AdminRequest& request,unsigned peerUid){
    if(storageSensitive(request.operation)&&(storageMutationHold(collectStorageRecovery())||storagePersistentHoldFor(peerUid)))return {125,false,"Storage recovery hold: critical or incomplete mounted filesystem evidence. Review recovery first."};
    if(request.operation==Operation::ApplyAutonomousPackageRepair&&!autonomousStorageSafe())return {125,false,"Root-side storage or kernel evidence unavailable; no package changes."};
    SystemSnapshotGuard snapshot;
    const bool helperOwnsSnapshot=request.operation==Operation::ApplyAutonomousPackageRepair||request.operation==Operation::ApplyUpgrade||request.operation==Operation::ApplyRepair||request.operation==Operation::InstallNativeUpdate;
    if(request.operation==Operation::CreateSystemSnapshot||(requiresSystemSnapshot(request.operation)&&!helperOwnsSnapshot)){
        if(!snapshot.create(request.operation==Operation::CreateSystemSnapshot?"manual":request.operation==Operation::ConfigurePackages?"configure-packages":"trim"))return {125,false,"Mandatory system restore point unavailable or not verified. Configure Timeshift on distinct backing disks (separate partitions alone are insufficient); no critical change performed."};
        if(request.operation==Operation::CreateSystemSnapshot)return {0,false,snapshot.receipt};
        if(storageSensitive(request.operation)&&(storageMutationHold(collectStorageRecovery())||storagePersistentHoldFor(peerUid)))return {125,false,snapshot.receipt+" Storage evidence changed; no mutation."};
    }
    if(request.operation==Operation::VerifyPackageRecovery){
        if(!request.argument.empty())return {125,false,"Unexpected package health argument."};
        std::ostringstream report;const int rc=runPackageRecoveryHealth(report);return {rc,false,report.str()};
    }
    if(request.operation==Operation::RecoverUsbPower)return recoverUsbPower(request.argument);
    if(request.operation==Operation::RecoverDnsCache)return recoverDnsCache(request.argument);
    if(request.operation==Operation::RecoverStockSystemService)return recoverStockSystemService(request.argument);
    // Internal typed action; never a CLI path argument or an unrestricted root scan.
    if(request.operation==Operation::ProtectedRootScan){
        if(!request.argument.empty()||getuid()!=0||geteuid()!=0)return {125,false,"Protected scan refused."};
        std::atomic_bool cancel{false};auto scan=scanStorage("/",{25000,1,std::chrono::milliseconds(3000)},cancel);
        return {scan.available?0:4,false,protectedStorageReport(scan)};
    }
    auto c=commandFor(request.operation,request.argument);if(!c||!c->admin||c->exe!="/usr/bin/pkexec"||c->args.empty()||!adminTrustedExecutable(c->args.front()))return {125,false,"Trusted action unavailable."};
    const std::vector<std::string> args(c->args.begin()+1,c->args.end());
    const bool guarded=requiresSystemSnapshot(request.operation)&&!helperOwnsSnapshot;
    if(guarded&&!snapshot.beginMutation())return {125,false,"Cannot persist critical mutation intent; no changes."};
    const auto child=spawnCaptured(c->args.front(),args,false);if(!child)return {125,false,"Cannot start action."};
    Result result{125,false,snapshot.receipt.empty()?std::string{}:snapshot.receipt+"\n"};std::array<char,4096> buf{};for(;;){auto n=read(child->fd,buf.data(),buf.size());if(n<0&&errno==EINTR)continue;if(n<=0){if(n<0)result.truncated=true;break;}auto take=std::min<std::size_t>(65536-result.output.size(),static_cast<std::size_t>(n));result.output.append(buf.data(),take);if(take<static_cast<std::size_t>(n))result.truncated=true;}close(child->fd);int status{};pid_t waited;do{waited=waitpid(child->pid,&status,0);}while(waited<0&&errno==EINTR);if(waited==child->pid&&WIFEXITED(status))result.code=WEXITSTATUS(status);if(guarded&&!snapshot.finishMutation(result.code==0&&!result.truncated)){if(result.output.size()<65000)result.output+="\nCritical recovery hold retained; administrator inspection required.";if(result.code==0)result.code=125;}return result;
}
}
int main(int argc,char**){
    if(argc!=1||getuid()!=0||geteuid()!=0)return 2;
    // No TTY or public socket; require inherited connected Unix stream on stdin/stdout.
    sockaddr_storage peer{};socklen_t len=sizeof(peer);struct stat a{},b{};int type=0;socklen_t typeLen=sizeof(type);
    if(getsockopt(0,SOL_SOCKET,SO_TYPE,&type,&typeLen)||type!=SOCK_STREAM||getpeername(0,reinterpret_cast<sockaddr*>(&peer),&len)||peer.ss_family!=AF_UNIX||fstat(0,&a)||fstat(1,&b)||!S_ISSOCK(a.st_mode)||!S_ISSOCK(b.st_mode)||a.st_ino!=b.st_ino||a.st_dev!=b.st_dev)return 2;
    struct ucred credentials{};socklen_t credentialSize=sizeof(credentials);if(getsockopt(0,SOL_SOCKET,SO_PEERCRED,&credentials,&credentialSize)||credentialSize!=sizeof(credentials))return 2;
    // pkexec sets the invoking UID in its sanitized environment. Bind it to
    // the socket creator, not to a claimed request argument. Direct root
    // execution remains available for root-owned diagnostic harnesses only.
    const char* invoking=std::getenv("PKEXEC_UID");
    if(invoking){std::string_view value(invoking);unsigned uid=0;auto parsed=std::from_chars(value.data(),value.data()+value.size(),uid);if(value.empty()||parsed.ec!=std::errc{}||parsed.ptr!=value.data()+value.size()||uid!=credentials.uid)return 2;}
    else if(credentials.uid!=0)return 2;
    if(clearenv()||setenv("PATH","/usr/bin:/usr/sbin:/bin:/sbin",1)||setenv("HOME","/root",1)||setenv("LC_ALL","C",1)||setenv("DEBIAN_FRONTEND","noninteractive",1)||chdir("/"))return 2;
    umask(0077);
    if(!adminSend(1,"SYSPULSE_NATIVE_ADMIN_V1\n"))return 1;
    std::string frame;while(adminReadLine(0,frame,256,300000)){auto request=parseAdminRequest(frame);if(!request)return 2;pollfd channel{0,POLLIN|POLLRDHUP,0};if(poll(&channel,1,0)<0||(channel.revents&(POLLRDHUP|POLLHUP|POLLERR|POLLNVAL)))return 0;if(!adminSendResult(1,run(*request,credentials.uid)))return 1;}return 0;
}
