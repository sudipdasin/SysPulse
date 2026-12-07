#include "syspulse/native/application_manager.hpp"
#include "syspulse/native/knowledge.hpp"
#include "syspulse/native/cloud_backup.hpp"
#include "syspulse/native/technology.hpp"
#if defined(__linux__)
#include "syspulse/native/technology_operations.hpp"
#include "syspulse/native/technology_qualification.hpp"
#endif
// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/inspection.hpp"
#include "syspulse/native/backup_policy.hpp"
#include "syspulse/native/offline_tree.hpp"
#include "syspulse/native/backup.hpp"
#include "syspulse/native/block_capture.hpp"
#include <iostream>
#include "syspulse/native/update_check.hpp"
#include "syspulse/native/desktop.hpp"
#include <string_view>
#include <charconv>
#if defined(__linux__)
#include <unistd.h>
#endif
#include "syspulse/native/smart_evidence.hpp"
#include "syspulse/native/smart_live.hpp"
#include "syspulse/native/intelligent_diagnosis.hpp"
#include "syspulse/native/diagnosis_report.hpp"
#include "syspulse/native/adaptive_ai.hpp"
#include "syspulse/native/archive_admission.hpp"
#include "syspulse/native/whole_system.hpp"
#include "syspulse/native/maintenance_cycle.hpp"
#include "syspulse/native/recovery_evidence.hpp"
#include "syspulse/native/initramfs_recovery.hpp"
#include "syspulse/native/autonomous_repair.hpp"
#include "syspulse/native/usb_recovery.hpp"
#include "syspulse/native/learning.hpp"
#include "syspulse/native/admin_session.hpp"
#include "syspulse/native/storage_recovery.hpp"
#include <thread>
#include <chrono>
int main(int argc,char** argv){
    using namespace syspulse::native;
#if defined(__linux__)
    if(argc==2&&std::string_view(argv[1])=="--technology-install-readiness"){if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||storageMaintenanceHold()){std::cout<<"BLOCKED: storage recovery hold or unavailable account evidence.\n";return 3;}std::cout<<"STORAGE_READY\n";return 0;}
    if(argc==2&&std::string_view(argv[1])=="--application-inventory"){std::cout<<applicationInventory();return 0;}
    if(argc==3&&std::string_view(argv[1])=="--application-review"){if(!validApplicationPackage(argv[2]))return 2;std::cout<<applicationReview(argv[2]);return 0;}
    if(argc==2&&std::string_view(argv[1])=="--application-dependencies"){std::cout<<applicationDependencyReview();return 0;}
    if(argc==2&&std::string_view(argv[1])=="--application-leftovers"){std::cout<<selfApplicationLeftovers();return 0;}
    if(argc==3&&std::string_view(argv[1])=="--self-removal-plan"){if(!getuid()||getuid()!=geteuid())return 2;auto token=currentSelfRemovalToken(argv[2]);if(!token){std::cerr<<"Single-target removal plan unavailable; no changes.\n";return 4;}std::cout<<*token<<'\n';return 0;}
    if(argc==4&&std::string_view(argv[1])=="--knowledge-search"){const auto result=knowledgeSearch(argv[3],argv[2]);if(result.empty())return 2;std::cout<<result;return std::cout?0:1;}
    if(argc==3&&std::string_view(argv[1])=="--technology-status"){if(technologyQualificationPrerequisites(argv[2]).empty())return 2;std::cout<<technologyQualificationHistory(argv[2])<<"\n";return std::cout?0:1;}
    if(argc==3&&std::string_view(argv[1])=="--technology-qualify"){const auto result=technologyQualification(argv[2]);std::cout<<result.report;return std::cout?result.status:1;}
    if(argc>=2&&std::string_view(argv[1])=="--technology-operation"){
        if(argc<3){std::cerr<<"Operations: filesystem-signature IMAGE | journal-summary | rescue-map FILE | partclone-info IMAGE | partclone-check IMAGE | restic-snapshots REPO PASSWORD_FILE | duplicate-preview DIRECTORY | duplicate-verify DIRECTORY | image-fingerprint FILE | verify-fingerprint FILE SHA256 | cleaner-inventory | cleanerml-review RULE | cleanerml-preview RULE | cleanerml-plan RULE | lynis-report FILE | udisks-inventory | restic-local WORKSPACE ACTION [ID] [APPLY] | cleanerml-quarantine RULE SELECTOR SHA256 APPLY | cleanerml-restore RULE SELECTOR SHA256 TRANSACTION APPLY | cleanerml-compact RULE SELECTOR SHA256 TRANSACTION APPLY | lynis-audit REVIEW | recovery-local WORKSPACE ACTION SHA256 APPLY\n";return 2;}
        const auto result=technologyOperation(std::vector<std::string>(argv+2,argv+argc));
        std::cout<<result.report;return std::cout?result.status:1;}
#endif
    if(argc==3&&std::string_view(argv[1])=="--technology-package"){
        const auto result=technologyPackagePlan(argv[2]);std::cout<<result.report;return std::cout?result.status:1;}
    if(argc==3&&std::string_view(argv[1])=="--technology"){if(!technologyGroup(argv[2]))return 2;
#if defined(__linux__)
        if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()){std::cerr<<"Technology centre requires an ordinary account.\n";return 4;}
#endif
        std::cout<<technologyReport(argv[2]);return std::cout?0:1;}
    if(argc==4&&std::string_view(argv[1])=="--backup-image")return runImageBackup(argv[2],argv[3],{},false,std::cin,std::cout);
    if(argc==5&&std::string_view(argv[1])=="--restore-image")return runImageBackup(argv[2],argv[3],argv[4],true,std::cin,std::cout);
    if(argc==5&&std::string_view(argv[1])=="--apply-offline-os-rollback")return runOfflineTreeRollback(argv[2],argv[3],argv[4],std::cin,std::cout);
    if(argc==6&&(std::string_view(argv[1])=="--inspect-offline-os-rollback"||std::string_view(argv[1])=="--undo-offline-os-rollback"||std::string_view(argv[1])=="--resume-offline-os-rollback"))return runOfflineTreeRollbackState(argv[2],argv[3],argv[4],argv[5],std::string_view(argv[1])=="--undo-offline-os-rollback"?OfflineRollbackAction::Undo:std::string_view(argv[1])=="--resume-offline-os-rollback"?OfflineRollbackAction::Resume:OfflineRollbackAction::Inspect,std::cin,std::cout);
    if(argc==7&&std::string_view(argv[1])=="--apply-private-image-transaction")return runPrivateImageTransaction(argv[2],argv[3],argv[4],argv[5],argv[6],std::cin,std::cout);
    if(argc==8&&std::string_view(argv[1])=="--recover-private-image-transaction")return runPrivateImageRecovery(argv[2],argv[3],argv[4],argv[5],argv[6],argv[7],std::cin,std::cout);
    if(argc==6&&std::string_view(argv[1])=="--block-restore-readiness")return runBlockRestoreReadiness(argv[2],argv[3],argv[4],argv[5],std::cout);
    if(argc==4&&std::string_view(argv[1])=="--capture-offline-block")return runBlockCapture(argv[2],argv[3],std::cin,std::cout);
    if(argc==3&&std::string_view(argv[1])=="--backup-offline-os-tree")return runOfflineTreeArchive(argv[2],{},{},std::cin,std::cout);
    if(argc==5&&std::string_view(argv[1])=="--restore-offline-os-tree")return runOfflineTreeArchive(argv[2],argv[3],argv[4],std::cin,std::cout);
    if(argc==4&&std::string_view(argv[1])=="--backup-tree")return runDirectoryBackup(argv[2],argv[3],false,std::cin,std::cout);
    if(argc==4&&std::string_view(argv[1])=="--restore-tree")return runDirectoryBackup(argv[2],argv[3],true,std::cin,std::cout);
    if(argc==4&&std::string_view(argv[1])=="--restore-app-preference"){const std::string_view type=argv[3];if(type!="appearance"&&type!="scale")return 2;return runAppPreferenceRestore(argv[2],type=="scale",std::cin,std::cout);}
    if(argc==2&&std::string_view(argv[1])=="--package-recovery-health")return runPackageRecoveryHealth(std::cout);
    if(argc==2&&std::string_view(argv[1])=="--critical-recovery-status")return runCriticalRecoveryStatus(std::cout);
    if(argc==3&&std::string_view(argv[1])=="--critical-recovery-review")return runCriticalRecoveryReview(argv[2],std::cin,std::cout);
    if(argc==2&&std::string_view(argv[1])=="--system-backup-readiness")return runSystemBackupReadiness(std::cout);
    if(argc==2&&std::string_view(argv[1])=="--system-snapshot")return runSystemSnapshot(std::cin,std::cout);
    if(argc==2&&std::string_view(argv[1])=="--app-backup"){std::cout<<"Back up native preferences and recovery records? Type BACKUP APP: "<<std::flush;for(char c:std::string_view("BACKUP APP\n"))if(std::cin.get()!=c)return 2;std::string receipt;const bool ok=backupApplicationState(receipt);std::cout<<(ok?"Verified app backup: "+receipt:"Application state backup failed.")<<'\n';return ok?0:4;}
    using namespace syspulse::native;
    if(argc==6&&(std::string_view(argv[1])=="--cloud-delta-create"||std::string_view(argv[1])=="--cloud-delta-restore"))return runCloudDelta(std::string_view(argv[1])=="--cloud-delta-create",argv[2],argv[3],argv[4],argv[5],std::cin,std::cout);
    if(argc==5&&std::string_view(argv[1])=="--dropbox-recovery-export")return exportDropboxRecoveryTicket(argv[2],argv[3],argv[4],std::cin,std::cout);
    if(argc==6&&std::string_view(argv[1])=="--dropbox-recovery-restore")return recoverDropboxTicket(argv[2],argv[3],argv[4],argv[5],std::cin,std::cout);
    if(argc==5&&std::string_view(argv[1])=="--dropbox-scheduled-restore")return restoreDropboxSchedule(argv[2],argv[3],argv[4],std::cin,std::cout);
    if(argc==3&&std::string_view(argv[1])=="--dropbox-scheduled-status")return inspectDropboxSchedule(argv[2],std::cout);
    if((argc==3||argc==4)&&std::string_view(argv[1])=="--dropbox-scheduled-verify")return verifyDropboxSchedule(argv[2],std::cin,std::cout,{},argc==4?argv[3]:"");
    if(argc==4&&std::string_view(argv[1])=="--dropbox-scheduled-timer")return exportDropboxScheduleTimer(argv[2],argv[3],std::cin,std::cout);
    if(argc==4&&std::string_view(argv[1])=="--dropbox-scheduled-enroll")return enrollDropboxSchedule(argv[2],argv[3],std::cin,std::cout);
    if(argc==3&&std::string_view(argv[1])=="--dropbox-scheduled-revoke")return revokeDropboxSchedule(argv[2],std::cin,std::cout);
    if(argc==5&&std::string_view(argv[1])=="--dropbox-scheduled-run")return runDropboxSchedule(argv[2],std::cout,{},argv[3],argv[4]);
    if(argc==3&&std::string_view(argv[1])=="--dropbox-reauthorize")return reauthorizeDropboxOAuth(argv[2],std::cin,std::cout);
    if(argc==3&&std::string_view(argv[1])=="--dropbox-disconnect")return disconnectDropboxOAuth(argv[2],std::cin,std::cout);
    if(argc==3&&std::string_view(argv[1])=="--cloud-adapter")return manageCloudAdapter(argv[2],std::cin,std::cout);
    if(argc==3&&std::string_view(argv[1])=="--cloud-managed-connect")return enrollManagedCloud(argv[2],std::cin,std::cout);
    if(argc==3&&std::string_view(argv[1])=="--dropbox-connect")return enrollDropboxOAuth(argv[2],std::cin,std::cout);
    if(argc==6&&std::string_view(argv[1])=="--dropbox-delta-upload")return runDropboxDeltaTransfer(true,argv[2],argv[3],argv[4],argv[5],{},std::cin,std::cout);
    if(argc==7&&std::string_view(argv[1])=="--dropbox-delta-fetch")return runDropboxDeltaTransfer(false,argv[2],argv[3],argv[4],argv[5],argv[6],std::cin,std::cout);
    if(argc==5&&std::string_view(argv[1])=="--dropbox-upload")return runDropboxOAuthTransfer(true,argv[2],argv[3],argv[4],{},std::cin,std::cout);
    if(argc==6&&std::string_view(argv[1])=="--dropbox-fetch")return runDropboxOAuthTransfer(false,argv[2],argv[3],argv[4],argv[5],std::cin,std::cout);
    if(argc==5&&std::string_view(argv[1])=="--cloud-scheduled-enroll")return enrollCloudSchedule(argv[2],argv[3],argv[4],std::cin,std::cout);
    if(argc==3&&std::string_view(argv[1])=="--cloud-scheduled-verify")return verifyCloudSchedule(argv[2],std::cin,std::cout);
    if(argc==3&&std::string_view(argv[1])=="--cloud-scheduled-revoke")return revokeCloudSchedule(argv[2],std::cin,std::cout);
    if((argc==3||argc==5)&&std::string_view(argv[1])=="--cloud-scheduled-run")return runCloudSchedule(argv[2],std::cout,{},argc==5?argv[3]:"",argc==5?argv[4]:"");
    if(argc==4&&std::string_view(argv[1])=="--cloud-scheduled-timer")return exportCloudScheduleTimer(argv[2],argv[3],std::cin,std::cout);
    if(argc==4&&std::string_view(argv[1])=="--cloud-account-check")return runCloudAccountCheck(argv[2],argv[3],std::cin,std::cout);
    if(argc==7&&std::string_view(argv[1])=="--cloud-local-profile-create")return createCloudLocalProfile(argv[2],argv[3],argv[4],argv[5],argv[6],std::cin,std::cout);
    if(argc==3&&(std::string_view(argv[1])=="--cloud-local-profile-pause"||std::string_view(argv[1])=="--cloud-local-profile-resume"))return setCloudLocalPause(argv[2],std::string_view(argv[1])=="--cloud-local-profile-pause",std::cin,std::cout);
    if(argc==4&&std::string_view(argv[1])=="--cloud-local-profile-timer")return exportCloudLocalTimer(argv[2],argv[3],std::cin,std::cout);
    if(argc==4&&std::string_view(argv[1])=="--cloud-local-profile-restore")return restoreCloudLocalProfile(argv[2],argv[3],std::cin,std::cout);
    if((argc==3||argc==4)&&std::string_view(argv[1])=="--cloud-local-profile-run")return runCloudLocalProfile(argv[2],std::cout,{},argc==4?argv[3]:"");
    if(argc==5&&(std::string_view(argv[1])=="--cloud-seal-tree"||std::string_view(argv[1])=="--cloud-restore-tree"))return runCloudTree(std::string_view(argv[1])=="--cloud-seal-tree",argv[2],argv[3],argv[4],std::cin,std::cout);
    if(argc==6&&std::string_view(argv[1])=="--cloud-upload")return runCloudTransfer(true,argv[2],argv[3],argv[4],argv[5],{},std::cin,std::cout);
    if(argc==7&&std::string_view(argv[1])=="--cloud-fetch")return runCloudTransfer(false,argv[2],argv[3],argv[4],argv[5],argv[6],std::cin,std::cout);
    if(argc==2&&std::string_view(argv[1])=="--cloud-backup-readiness"){std::cout<<cloudBackupReadiness()<<'\n';return 0;}
    if(argc==3&&std::string_view(argv[1])=="--cloud-key-create")return runCloudBackup(CloudBackupAction::CreateKey,{},argv[2],{},std::cin,std::cout);
    if(argc==5&&std::string_view(argv[1])=="--cloud-seal")return runCloudBackup(CloudBackupAction::Seal,argv[2],argv[3],argv[4],std::cin,std::cout);
    if(argc==5&&std::string_view(argv[1])=="--cloud-restore")return runCloudBackup(CloudBackupAction::Restore,argv[2],argv[3],argv[4],std::cin,std::cout);
    if(argc==4&&std::string_view(argv[1])=="--cloud-verify")return runCloudBackup(CloudBackupAction::Verify,argv[2],argv[3],{},std::cin,std::cout);
    if(argc==6&&std::string_view(argv[1])=="--verify-legacy-bootstrap")return verifyLegacyBootstrap(argv[2],argv[3],argv[4],argv[5]);
    if(argc==5&&std::string_view(argv[1])=="--verify-installed-recovery")return verifyInstalledRecoveryArtifact(argv[2],argv[3],argv[4]);
    if(argc==5&&std::string_view(argv[1])=="--verify-native-package")return verifyNativePackageArtifact(argv[2],argv[3],argv[4]);
#if defined(__linux__)
    if(argc==2&&std::string_view(argv[1])=="--usb-power-inventory"){std::cout<<usbPowerInventory();return std::cout?0:1;}
    if(argc==3&&std::string_view(argv[1])=="--repair-usb-power")return runUsbPowerRecovery(argv[2],std::cin,std::cout);
    if(argc==3&&std::string_view(argv[1])=="--repair-dns")return runDnsRecovery(argv[2],std::cin,std::cout);
    if(argc==2&&std::string_view(argv[1])=="--autonomous-repair")return runAutonomousRepair(std::cin,std::cout);
    if(argc==2&&std::string_view(argv[1])=="--autonomous-repair-plan"){std::cout<<autonomousRepairPlanReport();return std::cout?0:1;}
    if(argc==2&&std::string_view(argv[1])=="--autonomous-repair-all")return runAutonomousRepairSequence(std::cin,std::cout);
    if(argc==2&&std::string_view(argv[1])=="--autonomous-repair-packages")return runAutonomousPackageRepair(std::cin,std::cout);
    if(argc==9&&std::string_view(argv[1])=="--build-grub-rescue")return buildGrubRescueBundle(argv[2],argv[3],argv[4],argv[5],argv[6],argv[7],argv[8],std::cin,std::cout);
    if(argc==4&&std::string_view(argv[1])=="--rebuild-driver-indexes")return rebuildDriverIndexes(argv[2],argv[3],std::cin,std::cout);
    if(argc==4&&std::string_view(argv[1])=="--rebuild-initramfs")return rebuildInitramfs(argv[2],argv[3],std::cin,std::cout);
    if(argc==7&&std::string_view(argv[1])=="--stage-boot-repair")return stageBootArtifact(argv[2],argv[3],argv[4],argv[5],argv[6],std::cin,std::cout);
    if(argc==2&&std::string_view(argv[1])=="--recovery-evidence"){std::cout<<recoveryEvidenceReport();return std::cout?0:1;}
    if(argc==2&&std::string_view(argv[1])=="--whole-system-triage"){std::cout<<wholeSystemCoverage();return std::cout?0:1;}
    if(argc==3&&std::string_view(argv[1])=="--maintenance-cycle")return runMaintenanceCycle(argv[2],std::cin,std::cout);
    if(argc==3&&std::string_view(argv[1])=="--guided-auto-repair")return runGuardedDesktopRepair(argv[2],std::cin,std::cout);
    if(argc==2&&std::string_view(argv[1])=="--qualify-admin-session"){
        if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()){std::cerr<<"Use an ordinary desktop account.\n";return 2;}
        std::cout<<"Desktop qualification: one native PolicyKit prompt, two read-only APT simulations, then explicit session lock. No package writes. Type TEST to start: "<<std::flush;
        char consent[8]{};if(!std::cin.getline(consent,sizeof consent)||std::string_view(consent)!="TEST"){std::cout<<"Cancelled; no authorization requested.\n";return 1;}
        AdminSession session;if(session.ready()||session.connected())return 2;
        for(auto op:{Operation::PreviewClean,Operation::PreviewUpgrade}){
            auto result=session.execute({op,{}});std::cout<<"Read-only simulation exit "<<result.code<<"; broker "<<(session.connected()?"connected":"not connected")<<".\n"<<std::flush;
            if(result.code!=0||result.truncated||!session.connected()){std::cout<<"Desktop authorization or simulation not verified: "<<result.output<<"\n";return 1;}
        }
        if(!session.lock()||session.connected()||session.ready())return 1;
        AdminSession fresh;if(fresh.ready()||fresh.connected())return 1;
        std::cout<<"Transport, reuse and explicit lock verified. Independently confirm the actual PolicyKit dialog count and cancellation on the target desktop; no update or privileged mutation tested.\n";return 0;
    }
    if(argc==2&&std::string_view(argv[1])=="--storage-preflight"){std::cout<<storageRecoveryPreflight();return std::cout?0:1;}
    if(argc==2&&std::string_view(argv[1])=="--storage-watch"){auto before=collectStorageRecovery();std::cout<<storageRecoveryReport(before,true)<<std::flush;std::this_thread::sleep_for(std::chrono::seconds(5));auto after=collectStorageRecovery();std::cout<<storageRecoveryDelta(before,after)<<storageRecoveryReport(after,true);return storageMutationHold(after)?1:0;}
    if(argc==2&&std::string_view(argv[1])=="--storage-clear-hold")return clearStorageHold(std::cin,std::cout);
    if(argc==4&&std::string_view(argv[1])=="--storage-recover")return recoverImageCopy(argv[2],argv[3],std::cin,std::cout);
    if(argc==3&&std::string_view(argv[1])=="--ai-review-archive"){auto result=adaptive::reviewArchive(argv[2]);if(!result){std::cerr<<"Qualification archive rejected. No state changed.\n";return 1;}std::cout<<*result;return std::cout?0:1;}
    if(argc==2&&std::string_view(argv[1])=="--ai-adaptive-status"){std::cout<<adaptiveAiStatus();return std::cout?0:1;}
    if(argc==2&&std::string_view(argv[1])=="--ai-qualify"){
        if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return 2;
        std::cout<<"Synthetic qualification only; up to one request per reviewed provider per cycle. No machine data. Type SEND ONLINE: "<<std::flush;
        char consent[16]{};if(!std::cin.getline(consent,sizeof consent)||std::string_view(consent)!="SEND ONLINE")return 1;
        std::cout<<adaptiveAiQualification();return std::cout?0:1;
    }
    if(argc==2&&std::string_view(argv[1])=="--ai-provider-status"){
        std::cout<<"Cloudflare advisory and synthesis: "<<(cloudGatewayConfigured()?"configured (pinned endpoint)":"not configured in this build")<<"\nNo network requests made; configuration is not availability.\n";
        return std::cout?0:1;
    }
    if(argc==2&&std::string_view(argv[1])=="--local-model-status"){
        std::cout<<localModelReadiness()<<"\nNo online requests or model loading performed.\n";return std::cout?0:1;
    }
    if(argc==2&&std::string_view(argv[1])=="--local-system-advice"){
        if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()){std::cerr<<"Use an ordinary desktop account.\n";return 2;}
        std::cout<<offlineHybridDiagnosis(intelligentDiagnosis());return std::cout?0:1;
    }
    if(argc==2&&(std::string_view(argv[1])=="--ai-pointer-advice"||std::string_view(argv[1])=="--ai-system-advice")){
        if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()){std::cerr<<"Use an ordinary desktop account.\n";return 2;}
        std::cout<<"Online AI and public web research: only synthetic benchmarks and fixed diagnostic categories/votes are sent to reviewed free online advisory services; no raw logs or device identifiers. Services may see your IP, retain requests or use them for training. The pointer alias also collects whole-system indicators. Advice only. Type SEND ONLINE to authorize: "<<std::flush;
        char consent[16]{};if(!std::cin.getline(consent,sizeof consent)||std::string_view(consent)!="SEND ONLINE"){std::cout<<"Cancelled; no AI request sent.\n";return 1;}
        std::cout<<assistedDiagnosis(intelligentDiagnosis());return std::cout?0:1;
    }
    if(argc==2&&std::string_view(argv[1])=="--research-pointer"){
        if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return 2;
        std::cout<<"Public GET only: gitlab.xfce.org (xfce4-settings drag), gitlab.freedesktop.org (libinput button), up to five issues and five recent notes per source. No local data or credentials. Hosts see network metadata. Type SEARCH to authorize: "<<std::flush;
        char consent[12]{};if(!std::cin.getline(consent,sizeof consent)||std::string_view(consent)!="SEARCH"){std::cout<<"Cancelled; no research request sent.\n";return 1;}
        std::cout<<publicIssueResearch();return std::cout?0:1;
    }
    if(argc==2&&std::string_view(argv[1])=="--diagnosis-wizard"){
        if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()){std::cerr<<"Refused: use your ordinary desktop account.\n";return 2;}
        DiagnosisWizardServices services{[](bool pointer){return intelligentDiagnosis(pointer,true);},[]{auto r=reviewPointerRepair();return r.reversal?std::optional<PointerRepair>{}:r.plan;},[](const std::string& text){const auto saved=savePrivateRepairReceipt(text);std::cout<<saved.message<<'\n';return saved.published&&saved.durable;},executePointerRepair,rememberPointerOutcome};
        return runDiagnosisWizard(std::cin,std::cout,services);
    }
    if(argc==2&&std::string_view(argv[1])=="--review-theme-setting"){auto review=reviewThemeRepair();std::cout<<review.message<<"\n";if(review.plan)std::cout<<"XFCE GTK theme "<<review.plan->before<<" -> "<<review.plan->after<<"\n";return 0;}
    if(argc==2&&(std::string_view(argv[1])=="--keep-pointer-setting"||std::string_view(argv[1])=="--keep-theme-setting")){
        const bool pointer=std::string_view(argv[1])=="--keep-pointer-setting";
        const auto pr=pointer?reviewPointerRepair():DesktopRepairReview<PointerRepair>{};
        const auto tr=pointer?DesktopRepairReview<ThemeRepair>{}:reviewThemeRepair();
        if(pointer?(!pr.reversal||!pr.plan):(!tr.reversal||!tr.plan)){std::cout<<"No reviewable recovery record. No change.\n";return 1;}
        std::cout<<(pointer?pointerRepairReview(*pr.plan):"GTK recovery "+tr.plan->before+" -> "+tr.plan->after)<<"\nKeep the current value instead of reversing it? Retires active recovery record, keeps private receipts; no setting write or symptom claim. Type KEEP: "<<std::flush;
        char consent[8]{};if(!std::cin.getline(consent,sizeof consent)||std::string_view(consent)!="KEEP"){std::cout<<"Cancelled.\n";return 1;}
        const bool ok=pointer?keepPointerRepair(*pr.plan):keepThemeRepair(*tr.plan);std::cout<<(ok?"Current value retained.\n":"Keep decision not verified; review again.\n");return ok?0:1;
    }
    if(argc==4&&std::string_view(argv[1])=="--apply-theme-setting"){
        ThemeRepair plan{argv[2],argv[3]};if(!validThemeRepair(plan)){std::cerr<<"Invalid reviewed GTK theme transaction.\n";return 2;}
        std::cout<<"XFCE GTK theme "<<plan.before<<" -> "<<plan.after<<". Review before authorizing. Type APPLY: "<<std::flush;
        char consent[8]{};if(!std::cin.getline(consent,sizeof consent)||std::string_view(consent)!="APPLY"){std::cout<<"Cancelled; no changes.\n";return 1;}
        auto result=executeThemeRepair(plan);std::cout<<result.report;return result.state==PointerRepairState::Verified?0:1;
    }
    if(argc==2&&std::string_view(argv[1])=="--review-pointer-setting"){auto review=reviewPointerRepair();std::cout<<review.message<<"\n"<<(review.plan?pointerRepairReview(*review.plan):"No change proposed.")<<'\n';return 0;}
    if(argc==5&&std::string_view(argv[1])=="--apply-pointer-setting"){
        auto slot=pointerInteger(argv[2]),before=pointerInteger(argv[3]),after=pointerInteger(argv[4]);
        if(!slot||!before||!after||!validPointerRepair({static_cast<unsigned>(*slot),*before,*after})){std::cerr<<"Invalid reviewed pointer setting transaction.\n";return 2;}
        const PointerRepair p{static_cast<unsigned>(*slot),*before,*after};std::cout<<pointerRepairReview(p)<<"\nType APPLY to authorize this one change: "<<std::flush;
        char consent[8]{};if(!std::cin.getline(consent,sizeof consent)||std::string_view(consent)!="APPLY"){std::cout<<"Cancelled; no changes.\n";return 1;}
        const auto result=executePointerRepair(p);std::cout<<result.report;return result.state==PointerRepairState::Verified?0:1;
    }
    if(argc==2&&(std::string_view(argv[1])=="--deep-diagnosis"||std::string_view(argv[1])=="--pointer-diagnosis")){const bool pointer=std::string_view(argv[1])=="--pointer-diagnosis";const auto evidence=intelligentDiagnosis(pointer);if(!pointer&&getuid()!=0&&getuid()==geteuid()&&getgid()==getegid())std::cout<<refinedDiagnosisOverview(evidence)<<"FULL LOCAL REPORT\n";std::cout<<evidence;return std::cout?0:1;}
    if(argc==2&&std::string_view(argv[1])=="--health-report"){std::cout<<healthReport(collectHealth(),collectPressure(),inspect(256));return std::cout?0:1;}
    if(argc==3&&std::string_view(argv[1])=="--smart-live"){if(!smartDiskName(argv[2])){std::cerr<<"Expected a whole-disk kernel name, e.g. sda or nvme0n1\n";return 2;}std::cout<<smartLiveReport(argv[2]);return std::cout?0:1;}
    if(argc==3&&std::string_view(argv[1])=="--smart-json"){
        std::string_view code(argv[2]);unsigned rc{};auto parsed=std::from_chars(code.data(),code.data()+code.size(),rc);
        if(code.empty()||parsed.ec!=std::errc{}||parsed.ptr!=code.data()+code.size()||rc>255){std::cerr<<"Expected smartctl exit code (0-255)\n";return 2;}
        std::string input(131073,'\0');std::cin.read(input.data(),static_cast<std::streamsize>(input.size()));input.resize(static_cast<std::size_t>(std::cin.gcount()));
        if(std::cin.bad()){std::cerr<<"SMART input read failed\n";return 2;}
        std::cout<<smartEvidenceJson(input,rc,input.size()>131072)<<'\n';return std::cout?0:1;
    }
#endif
    if(argc!=1){std::cerr<<"Usage: syspulse-native-inspect [--technology inventory|performance|storage|security|cleanup|packages | --technology-package TOOL_ID | --technology-qualify TOOL_ID | --technology-status TOOL_ID | --cloud-adapter status|update|rollback|enable|disable | --cloud-managed-connect PROVIDER | --dropbox-delta-upload PROFILE BASE DELTA KEY | --dropbox-delta-fetch PROFILE BASE NEW_DELTA KEY SHA256 | --cloud-delta-create BASE TARGET KEY NEW_DELTA | --cloud-delta-restore BASE DELTA KEY NEW_DIR | --dropbox-recovery-export LOCAL_PROFILE SHA256 NEW_TICKET | --dropbox-recovery-restore OAUTH_PROFILE TICKET KEY NEW_DIR | --dropbox-scheduled-enroll LOCAL_PROFILE OAUTH_PROFILE | --dropbox-scheduled-run LOCAL_PROFILE PROFILE_SHA256 GRANT_SHA256 | --dropbox-scheduled-revoke LOCAL_PROFILE | --dropbox-scheduled-restore LOCAL_PROFILE SHA256 NEW_DIR | --dropbox-scheduled-status LOCAL_PROFILE | --dropbox-scheduled-verify LOCAL_PROFILE [SHA256] | --dropbox-scheduled-timer LOCAL_PROFILE NEW_DIR | --dropbox-connect APP_KEY | --dropbox-reauthorize PROFILE | --dropbox-disconnect PROFILE | --dropbox-upload PROFILE ARCHIVE KEY | --dropbox-fetch PROFILE NEW_ARCHIVE KEY SHA256 | --cloud-backup-readiness | --cloud-scheduled-enroll PROFILE CONFIG REMOTE_FOLDER | --cloud-scheduled-revoke PROFILE | --cloud-scheduled-verify PROFILE | --cloud-scheduled-run PROFILE [PROFILE_SHA256 GRANT_SHA256] | --cloud-scheduled-timer PROFILE DEST | --cloud-account-check CONFIG REMOTE_FOLDER | --cloud-local-profile-create PROFILE SOURCE KEY WORKSPACE HOURS | --cloud-local-profile-run PROFILE [PINNED_SHA256] | --cloud-local-profile-pause PROFILE | --cloud-local-profile-resume PROFILE | --cloud-local-profile-timer PROFILE NEW_DIR | --cloud-local-profile-restore PROFILE NEW_DIR | --cloud-seal-tree SOURCE KEY NEW_ARCHIVE | --cloud-restore-tree ARCHIVE KEY NEW_DIRECTORY | --cloud-upload ARCHIVE KEY CONFIG REMOTE_FOLDER | --cloud-fetch NEW_ARCHIVE KEY CONFIG REMOTE_OBJECT SHA256 | --cloud-key-create NEW_KEY | --cloud-seal SOURCE KEY NEW_ARCHIVE | --cloud-restore ARCHIVE KEY NEW_FILE | --cloud-verify ARCHIVE KEY | --apply-private-image-transaction WORKSPACE SOURCE TARGET PREIMAGE SHA256 | --recover-private-image-transaction WORKSPACE TARGET PREIMAGE SOURCE_SHA PREIMAGE_SHA OBSERVED_SHA | --block-restore-readiness IMAGE DEVICE NEW_PREIMAGE SHA256 | --capture-offline-block DEVICE NEW_IMAGE | --apply-offline-os-rollback WORKSPACE BACKUP SHA256 | --inspect-offline-os-rollback WORKSPACE TRANSACTION BEFORE_SHA AFTER_SHA | --undo-offline-os-rollback WORKSPACE TRANSACTION BEFORE_SHA AFTER_SHA | --resume-offline-os-rollback WORKSPACE TRANSACTION BEFORE_SHA AFTER_SHA | --backup-offline-os-tree WORKSPACE | --restore-offline-os-tree WORKSPACE ARCHIVE SHA256 | --backup-image SOURCE NEW_FILE | --restore-image SOURCE NEW_FILE SHA256 | --backup-tree SOURCE WORKSPACE | --restore-tree SNAPSHOT WORKSPACE | --app-backup | --system-backup-readiness | --package-recovery-health | --critical-recovery-status | --critical-recovery-review TOKEN | --system-snapshot | --autonomous-repair-plan | --autonomous-repair | --autonomous-repair-packages | --repair-dns HOST | --usb-power-inventory | --repair-usb-power PORT | --autonomous-repair-all | --whole-system-triage | --maintenance-cycle SYMPTOM | --guided-auto-repair pointer|theme|keyboard-slow|keyboard-bounce|keyboard-sticky|graphics-compositor | --qualify-admin-session | --storage-preflight | --storage-watch | --storage-clear-hold | --build-grub-rescue RELEASE WORKSPACE BOOT_UUID ROOT_UUID root-boot|separate-boot KERNEL_SHA INITRAMFS_SHA | --rebuild-driver-indexes RELEASE WORKSPACE | --rebuild-initramfs RELEASE WORKSPACE | --stage-boot-repair SOURCE STAGING_DIR kernel|initramfs RELEASE SHA256 | --storage-recover SOURCE DEST | --research-pointer | --diagnosis-wizard | --deep-diagnosis | --pointer-diagnosis | --local-model-status | --local-system-advice | --ai-pointer-advice | --ai-system-advice | --keep-pointer-setting | --keep-theme-setting | --review-theme-setting | --apply-theme-setting OLD NEW | --review-pointer-setting | --apply-pointer-setting SLOT OLD NEW | --health-report | --smart-live DISK | --smart-json EXIT_CODE (JSON on stdin) | --verify-legacy-bootstrap SNAPSHOT DEB VERSION SHA256 | --verify-installed-recovery DEB VERSION SHA256 | --verify-native-package DEB VERSION SHA256]\n";return 2;}
    const auto r=inspect();
    std::cout<<"SysPulse Native — read-only inspection\n";
    if(r.system.memory)std::cout<<"Physical memory available: "<<r.system.memory->availableKiB<<" / "<<r.system.memory->totalKiB<<" KiB\n";
    else std::cout<<"Physical memory: unavailable\n";
    const auto show=[](const char* title,bool known,std::size_t n){std::cout<<title<<": ";if(known)std::cout<<n;else std::cout<<"unavailable";std::cout<<'\n';};
    show("CPU cores",r.cpuAvailable,r.cores.size());show("Disk counter rows (not aggregated)",r.diskAvailable,r.disks.size());show("Network interfaces",r.networkAvailable,r.networks.size());show("Readable process rows",r.processAvailable,r.processes.size());
    if(r.processTruncated)std::cout<<"Process inventory incomplete (capped or unreadable rows)\n";
    const char* state="unknown";switch(memoryPressure(r.system.memory)){case MemoryPressure::Normal:state="normal";break;case MemoryPressure::Elevated:state="elevated";break;case MemoryPressure::High:state="high";break;case MemoryPressure::Unknown:break;}
    std::cout<<"Memory availability heuristic: "<<state<<" (not a repair recommendation)\n";
    return 0;
}
