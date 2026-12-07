// SPDX-License-Identifier: GPL-3.0-or-later
// Test driver only, not packaged.
#include "syspulse/native/cloud_backup.hpp"
#include <iostream>
#include <string_view>
int main(int argc,char** argv){using namespace syspulse::native;if(argc<2)return 2;std::string_view a=argv[1];
    if(argc==5&&a=="recovery-export")return exportDropboxRecoveryTicket(argv[2],argv[3],argv[4],std::cin,std::cout);
    if(argc==6&&a=="recovery-restore")return recoverDropboxTicket(argv[2],argv[3],argv[4],argv[5],std::cin,std::cout);
    if(argc==5&&a=="scheduled-restore")return restoreDropboxSchedule(argv[2],argv[3],argv[4],std::cin,std::cout);
    if(argc==3&&a=="scheduled-status")return inspectDropboxSchedule(argv[2],std::cout);
    if((argc==3||argc==4)&&a=="scheduled-verify")return verifyDropboxSchedule(argv[2],std::cin,std::cout,{},argc==4?argv[3]:"");
    if(argc==4&&a=="scheduled-timer")return exportDropboxScheduleTimer(argv[2],argv[3],std::cin,std::cout);
    if(argc==4&&a=="scheduled-enroll")return enrollDropboxSchedule(argv[2],argv[3],std::cin,std::cout);
    if(argc==3&&a=="scheduled-revoke")return revokeDropboxSchedule(argv[2],std::cin,std::cout);
    if(argc==5&&a=="scheduled-run")return runDropboxSchedule(argv[2],std::cout,{},argv[3],argv[4]);
if(a=="local-create"&&argc==7)return createCloudLocalProfile(argv[2],argv[3],argv[4],argv[5],argv[6],std::cin,std::cout);
if(a=="local-pause"&&argc==3)return setCloudLocalPause(argv[2],true,std::cin,std::cout);
if(a=="local-resume"&&argc==3)return setCloudLocalPause(argv[2],false,std::cin,std::cout);
if(a=="reauthorize"&&argc==3)return reauthorizeDropboxOAuth(argv[2],std::cin,std::cout);
if(a=="disconnect"&&argc==3)return disconnectDropboxOAuth(argv[2],std::cin,std::cout);
if(a=="connect"&&argc==3)return enrollDropboxOAuth(argv[2],std::cin,std::cout);
if(a=="delta-upload"&&argc==6)return runDropboxDeltaTransfer(true,argv[2],argv[3],argv[4],argv[5],{},std::cin,std::cout);
if(a=="delta-fetch"&&argc==7)return runDropboxDeltaTransfer(false,argv[2],argv[3],argv[4],argv[5],argv[6],std::cin,std::cout);
if((a=="delta-create"||a=="delta-restore")&&argc==6)return runCloudDelta(a=="delta-create",argv[2],argv[3],argv[4],argv[5],std::cin,std::cout);
if(a=="upload"&&argc==5)return runDropboxOAuthTransfer(true,argv[2],argv[3],argv[4],{},std::cin,std::cout);
if(a=="fetch"&&argc==6)return runDropboxOAuthTransfer(false,argv[2],argv[3],argv[4],argv[5],std::cin,std::cout);
if(a=="key"&&argc==3)return runCloudBackup(CloudBackupAction::CreateKey,{},argv[2],{},std::cin,std::cout);
if((a=="seal"||a=="restore")&&argc==5)return runCloudTree(a=="seal",argv[2],argv[3],argv[4],std::cin,std::cout);
return 2;}
