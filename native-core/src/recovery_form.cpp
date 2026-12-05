// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/recovery_form.hpp"
#include "syspulse/native/backup.hpp"
#include "syspulse/native/cloud_backup.hpp"
#include "syspulse/native/block_capture.hpp"
#include "syspulse/native/initramfs_recovery.hpp"
#include "syspulse/native/recovery_evidence.hpp"
#include "syspulse/native/storage_recovery.hpp"
#include <algorithm>
#include <ostream>
namespace syspulse::native {
namespace {
bool visible(const std::string& s){return std::all_of(s.begin(),s.end(),[](unsigned char c){return c>=32&&c<=126;});}
bool path(const std::string& s){return s.size()>1&&s.size()<=512&&s.front()=='/'&&visible(s);}
bool imageLeaf(const std::string& s){return s.size()>4&&s.size()<=180&&visible(s)&&s.find('/')==std::string::npos&&s.substr(s.size()-4)==".img";}
bool imageWorkspace(const std::string& s){const auto slash=s.find_last_of('/');return path(s)&&slash!=std::string::npos&&s.substr(slash+1).rfind("SysPulse-image-recovery-",0)==0;}
bool hash(const std::string& s){return s.size()==64&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
}
void RecoveryForm::reset(RecoveryRoute next){route=next;values={};selected=0;}
std::size_t RecoveryForm::count()const{switch(route){case RecoveryRoute::CloudKey:return 1;case RecoveryRoute::CloudVerify:case RecoveryRoute::CloudAccountCheck:return 2;case RecoveryRoute::CloudSeal:case RecoveryRoute::CloudRestore:case RecoveryRoute::CloudSealTree:case RecoveryRoute::CloudRestoreTree:return 3;case RecoveryRoute::CloudUpload:return 4;case RecoveryRoute::CloudFetch:return 5;case RecoveryRoute::Initramfs:case RecoveryRoute::DriverIndexes:case RecoveryRoute::OfflineImage:case RecoveryRoute::BackupImage:return 2;case RecoveryRoute::RestoreImage:return 3;case RecoveryRoute::ApplyImageTransaction:return 5;case RecoveryRoute::RecoverImageTransaction:return 6;case RecoveryRoute::GrubRescue:return 7;case RecoveryRoute::BootArtifact:return 5;}return 0;}
const char* RecoveryForm::label(std::size_t i)const{
    if(i>=count())return "";
    if(route==RecoveryRoute::CloudAccountCheck){const char* labels[]{"Encrypted rclone config path","Remote:backup-folder"};return labels[i];}
    if(route==RecoveryRoute::CloudSealTree||route==RecoveryRoute::CloudRestoreTree){const char* labels[]{route==RecoveryRoute::CloudSealTree?"Selected source directory":"Encrypted directory archive", "Private recovery key path",route==RecoveryRoute::CloudSealTree?"NEW encrypted archive":"NEW recovery directory"};return labels[i];}
    if(route==RecoveryRoute::CloudKey)return "NEW recovery key path";
    if(route==RecoveryRoute::CloudSeal||route==RecoveryRoute::CloudRestore||route==RecoveryRoute::CloudVerify){const char* labels[]{route==RecoveryRoute::CloudSeal?"Selected source file":"Encrypted archive", "Private recovery key path", "NEW destination file"};return labels[i];}
    if(route==RecoveryRoute::CloudUpload||route==RecoveryRoute::CloudFetch){const char* labels[]{route==RecoveryRoute::CloudUpload?"Existing encrypted archive":"NEW encrypted archive", "Private recovery key path", "Encrypted rclone config path", route==RecoveryRoute::CloudUpload?"Remote:backup-folder":"Remote:exact-object", "Pinned encrypted SHA256"};return labels[i];}
    if(route==RecoveryRoute::ApplyImageTransaction){constexpr const char* labels[]{"Private image workspace","Verified source .img name","Existing target .img name","NEW pre-image .img name","Source SHA256"};return labels[i];}
    if(route==RecoveryRoute::RecoverImageTransaction){constexpr const char* labels[]{"Private image workspace","Held target .img name","Retained pre-image .img name","Original source SHA256","Pre-image SHA256","Observed target SHA256"};return labels[i];}
    if(route==RecoveryRoute::BackupImage||route==RecoveryRoute::RestoreImage){constexpr const char* labels[]{"Offline image source","NEW image file path","Independently retained SHA256"};return labels[i];}
    if(route==RecoveryRoute::OfflineImage)return i==0?"Offline image (absolute path)":"Independent destination directory";
    if(route==RecoveryRoute::BootArtifact){constexpr const char* labels[]{"Verified source file","Recovery workspace","Kind: kernel or initramfs","Installed kernel release","Authenticated SHA256"};return labels[i];}
    constexpr const char* labels[]{"Installed kernel release","Private recovery workspace","Boot filesystem UUID","Root filesystem UUID","Layout: root-boot or separate-boot","Authenticated kernel SHA256","Authenticated initramfs SHA256"};return labels[i];
}
bool RecoveryForm::append(const std::string& text){if(selected>=count()||text.empty()||!visible(text)||values[selected].size()>512||text.size()>512-values[selected].size())return false;values[selected]+=text;return true;}
void RecoveryForm::erase(){if(selected<count()&&!values[selected].empty())values[selected].pop_back();}
bool RecoveryForm::valid()const{
    const auto n=count();if(!n)return false;
    for(std::size_t i=0;i<values.size();++i){if(i<n){if(values[i].empty()||values[i].size()>512||!visible(values[i]))return false;}else if(!values[i].empty())return false;}
    const auto& v=values;
    switch(route){case RecoveryRoute::CloudAccountCheck:return path(v[0])&&validCloudRemote(v[1]);case RecoveryRoute::CloudKey:return path(v[0]);case RecoveryRoute::CloudVerify:return path(v[0])&&path(v[1])&&v[0]!=v[1];case RecoveryRoute::CloudSeal:case RecoveryRoute::CloudRestore:case RecoveryRoute::CloudSealTree:case RecoveryRoute::CloudRestoreTree:return path(v[0])&&path(v[1])&&path(v[2])&&v[0]!=v[1]&&v[0]!=v[2]&&v[1]!=v[2];case RecoveryRoute::CloudUpload:case RecoveryRoute::CloudFetch:return path(v[0])&&path(v[1])&&path(v[2])&&v[0]!=v[1]&&v[0]!=v[2]&&v[1]!=v[2]&&validCloudRemote(v[3])&&(route==RecoveryRoute::CloudUpload||hash(v[4]));case RecoveryRoute::ApplyImageTransaction:return imageWorkspace(v[0])&&imageLeaf(v[1])&&imageLeaf(v[2])&&imageLeaf(v[3])&&v[1]!=v[2]&&v[1]!=v[3]&&v[2]!=v[3]&&hash(v[4]);case RecoveryRoute::RecoverImageTransaction:return imageWorkspace(v[0])&&imageLeaf(v[1])&&imageLeaf(v[2])&&v[1]!=v[2]&&hash(v[3])&&hash(v[4])&&hash(v[5]);case RecoveryRoute::Initramfs:case RecoveryRoute::DriverIndexes:return validKernelRelease(v[0])&&path(v[1]);case RecoveryRoute::RestoreImage:return path(v[0])&&path(v[1])&&v[0]!=v[1]&&hash(v[2]);case RecoveryRoute::BackupImage:case RecoveryRoute::OfflineImage:return path(v[0])&&path(v[1])&&v[0]!=v[1];case RecoveryRoute::GrubRescue:return path(v[1])&&hash(v[5])&&hash(v[6])&&grubRescueConfig(v[0],v[2],v[3],v[4]).has_value();case RecoveryRoute::BootArtifact:return path(v[0])&&path(v[1])&&(v[2]=="kernel"||v[2]=="initramfs")&&validKernelRelease(v[3])&&hash(v[4]);}return false;
}
int runRecoveryForm(const RecoveryForm& form,std::istream& in,std::ostream& out,const std::function<bool()>& cancelled){
    if((cancelled&&cancelled())||!form.valid()){out<<"REFUSED: invalid recovery form. No operation attempted.\n";return 2;}
    const auto& v=form.values;
    switch(form.route){case RecoveryRoute::CloudAccountCheck:return runCloudAccountCheck(v[0],v[1],in,out,cancelled);case RecoveryRoute::CloudSealTree:case RecoveryRoute::CloudRestoreTree:return runCloudTree(form.route==RecoveryRoute::CloudSealTree,v[0],v[1],v[2],in,out,cancelled);case RecoveryRoute::CloudKey:return runCloudBackup(CloudBackupAction::CreateKey,{},v[0],{},in,out,cancelled);case RecoveryRoute::CloudSeal:case RecoveryRoute::CloudRestore:case RecoveryRoute::CloudVerify:return runCloudBackup(form.route==RecoveryRoute::CloudSeal?CloudBackupAction::Seal:form.route==RecoveryRoute::CloudRestore?CloudBackupAction::Restore:CloudBackupAction::Verify,v[0],v[1],v[2],in,out,cancelled);case RecoveryRoute::CloudUpload:case RecoveryRoute::CloudFetch:return runCloudTransfer(form.route==RecoveryRoute::CloudUpload,v[0],v[1],v[2],v[3],v[4],in,out,cancelled);case RecoveryRoute::ApplyImageTransaction:return runPrivateImageTransaction(v[0],v[1],v[2],v[3],v[4],in,out,cancelled);case RecoveryRoute::RecoverImageTransaction:return runPrivateImageRecovery(v[0],v[1],v[2],v[3],v[4],v[5],in,out,cancelled);case RecoveryRoute::Initramfs:return rebuildInitramfs(v[0],v[1],in,out);case RecoveryRoute::DriverIndexes:return rebuildDriverIndexes(v[0],v[1],in,out);case RecoveryRoute::GrubRescue:return buildGrubRescueBundle(v[0],v[1],v[2],v[3],v[4],v[5],v[6],in,out);case RecoveryRoute::BackupImage:return runImageBackup(v[0],v[1],{},false,in,out,cancelled);case RecoveryRoute::RestoreImage:return runImageBackup(v[0],v[1],v[2],true,in,out,cancelled);case RecoveryRoute::OfflineImage:return recoverImageCopy(v[0],v[1],in,out);case RecoveryRoute::BootArtifact:return stageBootArtifact(v[0],v[1],v[2],v[3],v[4],in,out);}return 2;
}
}
