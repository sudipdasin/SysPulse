// SPDX-License-Identifier: GPL-3.0-or-later
// Isolated managed rclone enrollment. No unencrypted configuration is written.
bool validManagedProvider(std::string_view p){return p=="drive"||p=="onedrive"||p=="box"||p=="pcloud";}
std::string managedCloudConfig(const std::string& remote){
#if defined(__linux__)
    if(!validCloudRemote(remote))return {};
    const auto id=remote.substr(0,remote.find(':'));const char* home=std::getenv("HOME");
    if(!home||id.size()!=32||!std::all_of(id.begin(),id.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');}))return {};
    const auto path=std::string(home)+"/.syspulse-managed-cloud/"+id+"/rclone.conf";
    if(!configPrivate(path))return {};
    auto marker=parent(std::string(home)+"/.syspulse-managed-cloud/"+id+"/qualified");struct stat st{};
    if(!marker)return {};
    auto f=input(*marker,st,256);if(f.n<0||(st.st_mode&0777)!=0600)return {};
    const auto text=boundedText(f.n,st.st_size);if(!stable(f.n,*marker,st))return {};
    for(auto type:{"drive","onedrive","box","pcloud"})if(text=="SPMANAGED1\n"+std::string(type)+"\n"+id+"\n")return path;
    return {};
#else
    (void)remote;return {};
#endif
}
std::string managedCloudSeed(const std::string& password){
#if defined(__linux__)
    // rclone v1.60 encrypted config: SHA256 of bracketed ASCII password, 24-byte nonce, NaCl secretbox, base64.
    if(password.size()!=64||!validHash(password))return {};
    struct Lib{void* h=dlopen("libsodium.so.23",RTLD_NOW|RTLD_LOCAL);~Lib(){if(h)dlclose(h);}} lib;
    if(!lib.h)return {};
    using Init=int(*)();using Seal=int(*)(unsigned char*,const unsigned char*,unsigned long long,const unsigned char*,const unsigned char*);
    auto init=reinterpret_cast<Init>(dlsym(lib.h,"sodium_init"));auto seal=reinterpret_cast<Seal>(dlsym(lib.h,"crypto_secretbox_easy"));
    if(!init||!seal||init()<0)return {};
    Key key;unsigned count=0;std::string pre="["+password+"][rclone-config]";
    const bool hashed=EVP_Digest(pre.data(),pre.size(),key.bytes.data(),&count,EVP_sha256(),nullptr)==1&&count==32;
    OPENSSL_cleanse(pre.data(),pre.size());if(!hashed)return {};
    // A harmless comment is a valid empty INI configuration.
    constexpr unsigned char plain[]="# SysPulse managed account\n";
    std::array<unsigned char,24+16+sizeof(plain)-1> box{};
    if(RAND_bytes(box.data(),24)!=1||seal(box.data()+24,plain,sizeof(plain)-1,box.data(),key.bytes.data()))return {};
    std::array<unsigned char,4*((box.size()+2)/3)+1> encoded{};
    const auto n=EVP_EncodeBlock(encoded.data(),box.data(),static_cast<int>(box.size()));
    if(n<=0)return {};
    return "RCLONE_ENCRYPT_V0:\n"+std::string(reinterpret_cast<char*>(encoded.data()),static_cast<std::size_t>(n))+"\n";
#else
    (void)password;return {};
#endif
}
// Internal probe operates only inside a new private directory. Enrollment consent includes this upload.
int runManagedCloudProbe(const std::string& config,const std::string& remote,const std::string& workspace,std::ostream& out,const std::function<bool()>& stop){
#if defined(__linux__)
    if(!ordinary()||!configPrivate(config)||!validCloudRemote(remote)||(stop&&stop()))return 4;
    auto wp=parent(workspace);if(!wp||!privateDir(wp->dir.n)||!absent(*wp)||mkdirat(wp->dir.n,wp->leaf.c_str(),0700))return 4;
    auto d=parent(workspace+"/source");const std::string payload="SysPulse synthetic provider qualification v1\n";
    if(!d||!newText(*d,payload))return 4;
    const auto source=workspace+"/source",key=workspace+"/key",archive=workspace+"/archive",fetched=workspace+"/fetched",restored=workspace+"/restored";
    std::ostringstream hidden;std::istringstream k("CREATE KEY\n"),seal("SEAL FILE\n"),up("UPLOAD ENCRYPTED\n"),down("FETCH ENCRYPTED\n"),restore("RESTORE FILE\n");
    if(runCloudBackup(CloudBackupAction::CreateKey,"",key,"",k,hidden,stop)||runCloudBackup(CloudBackupAction::Seal,source,key,archive,seal,hidden,stop))return 4;
    auto ap=parent(archive);struct stat as{};if(!ap)return 4;auto af=input(*ap,as,cap+44);if(af.n<0)return 4;
    const auto digest=digestFile(af.n,static_cast<std::uint64_t>(as.st_size),stop);std::array<unsigned char,16> id{};
    if(!validHash(digest)||RAND_bytes(id.data(),id.size())!=1||!stable(af.n,*ap,as))return 4;
    const auto object="sp-"+hex(id.data(),id.size())+".spc";
    if(runCloudTransferPinned(true,archive,key,config,remote,{},up,hidden,stop,{},digest,{},object)||runCloudTransfer(false,fetched,key,config,remote+"/"+object,digest,down,hidden,stop)||runCloudBackup(CloudBackupAction::Restore,fetched,key,restored,restore,hidden,stop))return 4;
    auto rp=parent(restored);struct stat rs{};if(!rp)return 4;auto rf=input(*rp,rs,1024);
    if(rf.n<0||boundedText(rf.n,rs.st_size)!=payload||!stable(rf.n,*rp,rs)||(stop&&stop()))return 4;
    out<<"Encrypted synthetic upload, independent download and exact file restoration passed. Test object retained.\n";return 0;
#else
    (void)config;(void)remote;(void)workspace;(void)out;(void)stop;return 4;
#endif
}
int enrollManagedCloud(const std::string& provider,std::istream& in,std::ostream& out,const std::function<bool()>& stop){
#if defined(__linux__) && defined(SYSPULSE_DIRECT_OAUTH) && !defined(SYSPULSE_OAUTH_VIRTUAL_TEST)
    if(!ordinary()||!validManagedProvider(provider)||!trusted("/usr/bin/rclone")||!trusted("/usr/bin/secret-tool")||!trusted("/usr/bin/xdg-open")){out<<"Managed enrollment requires an ordinary desktop session and the packaged cloud dependencies.\n";return 4;}
    const char* home=std::getenv("HOME");if(!home)return 4;const auto root=std::string(home)+"/.syspulse-managed-cloud";
    auto rp=parent(root);struct stat hs{};if(!rp||fstat(rp->dir.n,&hs)||hs.st_uid!=getuid()||(hs.st_mode&0022))return 4;
    out<<"Connect "<<provider<<" using its browser consent screen. SysPulse creates a separate encrypted account configuration and random keyring password. Provider permissions appear in your browser. No existing account configuration is changed. One tiny synthetic encrypted test object will be uploaded and retained; no personal files are selected. Type CONNECT PROVIDER\n"<<std::flush;
    std::string yes;if(!std::getline(in,yes)||yes!="CONNECT PROVIDER"||(stop&&stop()))return 2;
    if(mkdirat(rp->dir.n,rp->leaf.c_str(),0700)&&errno!=EEXIST)return 4;
    Fd dir(openat(rp->dir.n,rp->leaf.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(dir.n<0||!privateDir(dir.n))return 4;
    auto id=randomHex(16);SecretText password{randomHex(32)};if(!profileId(id)||password.s.size()!=64)return 4;
    auto seed=managedCloudSeed(password.s);if(seed.empty()||mkdirat(dir.n,id.c_str(),0700))return 4;
    const auto config=root+"/"+id+"/rclone.conf",remote=id+":SysPulse-Backup";
    Fd account(openat(dir.n,id.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(account.n<0||!privateDir(account.n))return 4;
    Parent cp{Fd(dup(account.n)),"rclone.conf"};
    if(!newText(cp,seed)||!configPrivate(config)||fsync(dir.n))return 4;
    if(!secretOAuth(true,id,password,false,true)){out<<"Secret Service refused storage. No provider connection attempted. Encrypted staging retained.\n";return 4;}
    SecretText check;if(!secretOAuth(false,id,check,false,true)||check.s!=password.s){out<<"Keyring readback failed. No provider connection attempted.\n";return 4;}
    if(stop&&stop())return 2;
    std::vector<std::string> args{"config","create",id,provider,"config_is_local","true"};
    if(provider=="drive")args.insert(args.end(),{"scope","drive.file"});
    const std::vector<std::string> opts{"--config",config,"--ask-password=false","--password-command","/usr/bin/secret-tool lookup application syspulse-cloud profile "+id,"--retries","1","--low-level-retries","1","--contimeout","15s","--timeout","60s"};
    args.insert(args.end(),opts.begin(),opts.end());
    out<<"Complete provider sign-in in the browser. Only encrypted account configuration is retained.\n"<<std::flush;
    auto discard=[](const unsigned char*,std::size_t){return true;};
    if(!rclone(std::move(args),discard,stop,true)||!configPrivate(config)){out<<"Provider enrollment refused or interrupted. No backup uploaded. Private staging retained for local review.\n";return 4;}
    std::istringstream approval("CHECK ACCOUNT\n");std::ostringstream privateResult;
    if(runCloudAccountCheck(config,remote,approval,privateResult,stop)!=0){out<<"Provider connected but account/quota preflight did not pass; do not use this account for backup yet. Private staging retained.\n";return 4;}
    if(runManagedCloudProbe(config,remote,root+"/"+id+"/qualification",out,stop)!=0){out<<"Synthetic qualification failed. No managed account activated. Private recovery evidence retained.\n";return 4;}
    Parent marker{Fd(dup(account.n)),"qualified"};if(!newText(marker,"SPMANAGED1\n"+provider+"\n"+id+"\n"))return 4;
    out<<"Managed account enrolled and qualified. Use config: auto\nRemote: "<<remote<<"\n";return 0;
#else
    (void)provider;(void)in;(void)stop;out<<"Managed provider enrollment unavailable in this build.\n";return 4;
#endif
}
