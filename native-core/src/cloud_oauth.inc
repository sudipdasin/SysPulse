// SPDX-License-Identifier: GPL-3.0-or-later
// Included by cloud_backup.cpp, sharing its descriptor-safe archive primitives.
#if defined(__linux__) && defined(SYSPULSE_DIRECT_OAUTH)
namespace {
constexpr std::size_t oauthMax=65536;
constexpr std::uint64_t dropboxCap=treeCipherCap+44;
constexpr std::uint64_t dropboxSingleLimit=150000000,dropboxChunk=8ULL*1024*1024;
constexpr const char* redirectUri="http://127.0.0.1:53683/callback";
constexpr const char* oauthScopes="account_info.read files.content.read files.content.write";
std::string randomHex(std::size_t n){std::vector<unsigned char> b(n);return RAND_bytes(b.data(),static_cast<int>(n))==1?hex(b.data(),b.size()):std::string{};}
std::string challenge(const std::string& verifier){Hash h{};unsigned n=0;unsigned char b[48]{};if(EVP_Digest(verifier.data(),verifier.size(),h.data(),&n,EVP_sha256(),nullptr)!=1||n!=32)return {};int count=EVP_EncodeBlock(b,h.data(),32);std::string v(reinterpret_cast<char*>(b),count);while(!v.empty()&&v.back()=='=')v.pop_back();for(auto& c:v){if(c=='+')c='-';else if(c=='/')c='_';}return v;}
bool atom(std::string_view v,std::size_t max=256){return !v.empty()&&v.size()<=max&&std::all_of(v.begin(),v.end(),[](unsigned char c){return c>=33&&c<=126&&c!='"'&&c!='\\';});}
bool clientKey(std::string_view v){return !v.empty()&&v.size()<=80&&std::all_of(v.begin(),v.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-';});}
bool profileId(std::string_view v){return v.size()==32&&std::all_of(v.begin(),v.end(),[](char c){return (c>='a'&&c<='f')||(c>='0'&&c<='9');});}
struct SecretText{std::string s;~SecretText(){if(!s.empty())OPENSSL_cleanse(s.data(),s.size());}};
std::string encode(std::string_view s){std::string r;const char* d="0123456789ABCDEF";for(unsigned char c:s){if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~')r+=static_cast<char>(c);else{r+='%';r+=d[c>>4];r+=d[c&15];}}return r;}
int unhex(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;}
bool decode(std::string_view v,std::string& out){out.clear();for(std::size_t i=0;i<v.size();++i){char c=v[i];if(c=='%'){if(i+2>=v.size())return false;int a=unhex(v[++i]),b=unhex(v[++i]);if(a<0||b<0)return false;c=static_cast<char>(a*16+b);}else if(c=='+')c=' ';if(static_cast<unsigned char>(c)<32||c==127)return false;out+=c;}return true;}
bool query(std::string_view s,std::map<std::string,std::string>& p){while(!s.empty()){auto amp=s.find('&');auto item=s.substr(0,amp);auto eq=item.find('=');std::string k,v;if(eq==item.npos||!decode(item.substr(0,eq),k)||!decode(item.substr(eq+1),v)||!p.emplace(k,v).second)return false;if(amp==s.npos)break;s.remove_prefix(amp+1);}return true;}
std::string jsonText(std::initializer_list<std::pair<const char*,std::string>> vals){Json j(json_object_new_object(),json_object_put);for(auto& v:vals)json_object_object_add(j.get(),v.first,json_object_new_string_len(v.second.data(),static_cast<int>(v.second.size())));return json_object_to_json_string_ext(j.get(),JSON_C_TO_STRING_PLAIN|JSON_C_TO_STRING_NOSLASHESCAPE);}
std::string endpoint(const char* host,const char* path){
#ifdef SYSPULSE_OAUTH_VIRTUAL_TEST
    (void)host;return std::string("http://127.0.0.1:53684")+path;
#else
    return std::string("https://")+host+path;
#endif
}
struct Response{long status=0;std::string body;std::uint64_t bytes=0;int fd=-1;std::uint64_t limit=oauthMax;bool okay=false;~Response(){if(!body.empty())OPENSSL_cleanse(body.data(),body.size());}};
size_t recvOAuth(char* p,size_t a,size_t b,void* raw){auto& r=*static_cast<Response*>(raw);if(a&&b>SIZE_MAX/a)return 0;auto n=a*b;if(n>r.limit-r.bytes)return 0;if(r.fd>=0){if(!writeAll(r.fd,reinterpret_cast<unsigned char*>(p),n))return 0;}else r.body.append(p,n);r.bytes+=n;return n;}
struct SendOAuth{int fd;std::uint64_t remaining;};
size_t sendOAuth(char* p,size_t a,size_t b,void* raw){auto& r=*static_cast<SendOAuth*>(raw);if(a&&b>SIZE_MAX/a)return CURL_READFUNC_ABORT;auto n=static_cast<std::size_t>(std::min<std::uint64_t>(a*b,r.remaining));if(!n)return 0;if(!readAll(r.fd,reinterpret_cast<unsigned char*>(p),n))return CURL_READFUNC_ABORT;r.remaining-=n;return n;}
int progressOAuth(void* raw,curl_off_t,curl_off_t,curl_off_t,curl_off_t){const auto& stop=*static_cast<const std::function<bool()>*>(raw);return stop&&stop()?1:0;}
bool requestOAuth(const std::string& url,const std::string& data,const std::string& token,const std::string& type,const std::string& arg,Response& response,const std::function<bool()>& stop,int upload=-1,std::uint64_t uploadSize=0,std::uint64_t offset=0){
    if((stop&&stop())||(!token.empty()&&!atom(token,8192)))return false;
    if(response.fd>=0&&(ftruncate(response.fd,0)||lseek(response.fd,0,SEEK_SET)<0))return false;
    response.bytes=0;response.body.clear();response.status=0;response.okay=false;
    std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> c(curl_easy_init(),curl_easy_cleanup);if(!c)return false;
    curl_slist* list=nullptr;auto add=[&](const std::string& s){auto* n=curl_slist_append(list,s.c_str());if(!n)return false;list=n;return true;};
    bool headers=add(type.empty()?"Content-Type:":"Content-Type: "+type)&&add("Expect:");if(!token.empty())headers=headers&&add("Authorization: Bearer "+token);if(!arg.empty())headers=headers&&add("Dropbox-API-Arg: "+arg);
    std::unique_ptr<curl_slist,decltype(&curl_slist_free_all)> h(list,curl_slist_free_all);if(!headers)return false;
    auto set=[&](CURLoption k,auto v){return curl_easy_setopt(c.get(),k,v)==CURLE_OK;};
#ifdef SYSPULSE_OAUTH_VIRTUAL_TEST
    const char* protocols="http";
#else
    const char* protocols="https";
#endif
    if(!set(CURLOPT_URL,url.c_str())||!set(CURLOPT_PROTOCOLS_STR,protocols)||!set(CURLOPT_FOLLOWLOCATION,0L)||!set(CURLOPT_PROXY,"")||!set(CURLOPT_SSL_VERIFYPEER,1L)||!set(CURLOPT_SSL_VERIFYHOST,2L)||!set(CURLOPT_SSLVERSION,static_cast<long>(CURL_SSLVERSION_TLSv1_2))||!set(CURLOPT_NOSIGNAL,1L)||!set(CURLOPT_CONNECTTIMEOUT,10L)||!set(CURLOPT_TIMEOUT,response.fd>=0?1800L:180L)||!set(CURLOPT_HTTPHEADER,list)||!set(CURLOPT_WRITEFUNCTION,recvOAuth)||!set(CURLOPT_WRITEDATA,&response)||!set(CURLOPT_NOPROGRESS,0L)||!set(CURLOPT_XFERINFOFUNCTION,progressOAuth)||!set(CURLOPT_XFERINFODATA,&stop))return false;
    const bool download=type.empty()&&data.empty()&&upload<0&&!arg.empty();
    if(!set(download?CURLOPT_HTTPGET:CURLOPT_POST,1L))return false;
    SendOAuth sender{upload,uploadSize};if(upload>=0){if(offset>dropboxCap||uploadSize>dropboxCap-offset||lseek(upload,static_cast<off_t>(offset),SEEK_SET)<0||!set(CURLOPT_READFUNCTION,sendOAuth)||!set(CURLOPT_READDATA,&sender)||!set(CURLOPT_POSTFIELDSIZE_LARGE,static_cast<curl_off_t>(uploadSize)))return false;}else if(!download&&(!set(CURLOPT_POSTFIELDS,data.data())||!set(CURLOPT_POSTFIELDSIZE_LARGE,static_cast<curl_off_t>(data.size()))))return false;
    if(curl_easy_perform(c.get())!=CURLE_OK||curl_easy_getinfo(c.get(),CURLINFO_RESPONSE_CODE,&response.status)!=CURLE_OK||(upload>=0&&sender.remaining))return false;
    response.okay=true;return true;
}
// Only test binaries contain the fake credential-service endpoints. Production uses OS Secret Service.
bool secretOAuth(bool store,const std::string& id,SecretText& value,bool clear=false,bool managed=false){if(!profileId(id))return false;
#ifdef SYSPULSE_OAUTH_VIRTUAL_TEST
    if(managed)return false;
    Response r; if(!requestOAuth(endpoint("",((clear?"/fixture/clear/":"/fixture/keyring/")+id).c_str()),store?value.s:std::string{}, {},"application/json",{},r,{}))return false;
    if(r.status!=200)return false;
    if(!store&&!clear)value.s=r.body;
    return true;
#else
    if(!trusted("/usr/bin/secret-tool"))return false;
    Fd in(static_cast<int>(syscall(SYS_memfd_create,"syspulse-secret-in",1U))),out(static_cast<int>(syscall(SYS_memfd_create,"syspulse-secret-out",1U)));if(in.n<3||out.n<3)return false;
    if(store&&(!writeAll(in.n,reinterpret_cast<const unsigned char*>(value.s.data()),value.s.size())||lseek(in.n,0,SEEK_SET)<0))return false;
    std::vector<std::string> a{"/usr/bin/secret-tool"};if(clear){a.push_back("clear");}else if(store){a.push_back("store");a.push_back(managed?"--label=SysPulse managed cloud account":"--label=SysPulse Dropbox backup");}else a.push_back("lookup");a.insert(a.end(),{"application",managed?"syspulse-cloud":"syspulse-dropbox-oauth","profile",id});
    std::vector<char*> argv;for(auto& s:a)argv.push_back(s.data());argv.push_back(nullptr);
    std::vector<std::string> e{"PATH=/usr/bin:/bin","LC_ALL=C"};for(auto n:{"HOME","XDG_RUNTIME_DIR","DBUS_SESSION_BUS_ADDRESS"})if(auto v=std::getenv(n))e.emplace_back(std::string(n)+"="+v);std::vector<char*> env;for(auto& s:e)env.push_back(s.data());env.push_back(nullptr);
    posix_spawn_file_actions_t fa;if(posix_spawn_file_actions_init(&fa))return false;int rc=posix_spawn_file_actions_adddup2(&fa,in.n,0);if(!rc)rc=posix_spawn_file_actions_adddup2(&fa,out.n,1);if(!rc)rc=posix_spawn_file_actions_addopen(&fa,2,"/dev/null",O_WRONLY,0);if(!rc)rc=posix_spawn_file_actions_addclosefrom_np(&fa,3);pid_t pid=-1;if(!rc)rc=posix_spawn(&pid,a[0].c_str(),&fa,nullptr,argv.data(),env.data());posix_spawn_file_actions_destroy(&fa);if(rc)return false;
    int status=0;auto until=std::chrono::steady_clock::now()+std::chrono::seconds(30);while(true){auto w=waitpid(pid,&status,WNOHANG);if(w==pid)break;if((w<0&&errno!=EINTR)||std::chrono::steady_clock::now()>=until){kill(pid,SIGKILL);while(waitpid(pid,&status,0)<0&&errno==EINTR){}return false;}std::this_thread::sleep_for(std::chrono::milliseconds(30));}
    if(!WIFEXITED(status)||WEXITSTATUS(status)!=0)return false;
    if(!store&&!clear){struct stat s{};if(fstat(out.n,&s)||s.st_size<1||s.st_size>16384||lseek(out.n,0,SEEK_SET)<0)return false;value.s.resize(s.st_size);if(!readAll(out.n,reinterpret_cast<unsigned char*>(value.s.data()),value.s.size()))return false;while(!value.s.empty()&&value.s.back()=='\n')value.s.pop_back();}
    return true;
#endif
}
Fd lockOAuth(const std::string& id){if(!profileId(id))return Fd{};auto* rt=std::getenv("XDG_RUNTIME_DIR");if(!rt)return Fd{};auto p=parent(std::string(rt)+"/syspulse-oauth-"+id+".lock");if(!p||!privateDir(p->dir.n))return Fd{};Fd fd(openat(p->dir.n,p->leaf.c_str(),O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600));struct stat st{};if(fd.n<0||fstat(fd.n,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_nlink!=1||(st.st_mode&0777)!=0600||flock(fd.n,LOCK_EX|LOCK_NB))return Fd{};return fd;}
struct OAuthAccount{std::ostream* report=nullptr;std::string id,client,account;SecretText refresh,access;std::chrono::steady_clock::time_point expires{};};
bool saveOAuth(OAuthAccount& a){SecretText record{jsonText({{"schema","SPDROPBOX1"},{"id",a.id},{"client",a.client},{"account",a.account},{"refresh",a.refresh.s}})};if(!secretOAuth(true,a.id,record))return false;SecretText readback;if(!secretOAuth(false,a.id,readback))return false;auto j=parseJson(readback.s);if(!j||field(j.get(),"schema")!="SPDROPBOX1"||field(j.get(),"id")!=a.id||field(j.get(),"client")!=a.client||field(j.get(),"account")!=a.account)return false;SecretText stored{field(j.get(),"refresh")};return stored.s.size()==a.refresh.s.size()&&CRYPTO_memcmp(stored.s.data(),a.refresh.s.data(),stored.s.size())==0;}
bool loadOAuth(OAuthAccount& a){SecretText record;if(!secretOAuth(false,a.id,record))return false;auto j=parseJson(record.s);if(!j||field(j.get(),"schema")!="SPDROPBOX1"||field(j.get(),"id")!=a.id)return false;a.client=field(j.get(),"client");a.account=field(j.get(),"account");a.refresh.s=field(j.get(),"refresh");return clientKey(a.client)&&atom(a.account)&&atom(a.refresh.s,8192);}
bool accountIdentity(const std::string& token,std::string& account,const std::function<bool()>& stop){Response r;if(!requestOAuth(endpoint("api.dropboxapi.com","/2/users/get_current_account"),"null",token,"application/json",{},r,stop)||r.status!=200)return false;auto j=parseJson(r.body);account=field(j.get(),"account_id");return atom(account)&&account.rfind("dbid:",0)==0;}
bool oauthScopeResponse(json_object* j,std::ostream* report){
    json_object* value=nullptr;
    if(!json_object_object_get_ex(j,"scope",&value)){if(report)*report<<"OAUTH_STAGE SCOPES_NOT_RETURNED\n";return true;}
    if(!json_object_is_type(value,json_type_string))return false;
    std::istringstream in(field(j,"scope"));std::set<std::string> scopes;std::string item;while(in>>item)scopes.insert(item);
    const bool ok=scopes.count("account_info.read")&&scopes.count("files.content.read")&&scopes.count("files.content.write");
    if(report)*report<<(ok?"OAUTH_STAGE SCOPES_OK\n":"OAUTH_STAGE REAUTHORIZE_REQUIRED\n");
    return ok;
}
bool exchangeOAuth(OAuthAccount& a,const std::string& form,bool initial,const std::function<bool()>& stop){Response r;bool ok=requestOAuth(endpoint("api.dropboxapi.com","/oauth2/token"),form,{},"application/x-www-form-urlencoded",{},r,stop);if(a.report)*a.report<<"OAUTH_STAGE TOKEN_HTTP "<<r.status<<"\n";if(!ok||r.status!=200)return false;auto j=parseJson(r.body);if(!j||!oauthScopeResponse(j.get(),a.report))return false;SecretText token{field(j.get(),"access_token")},refresh{field(j.get(),"refresh_token")};json_object* e=nullptr;if(!atom(token.s,8192)||field(j.get(),"token_type")!="bearer"||!json_object_object_get_ex(j.get(),"expires_in",&e)||!json_object_is_type(e,json_type_int))return false;auto expires=json_object_get_int64(e);if(expires<1||expires>86400||(initial&&refresh.s.empty())||(!refresh.s.empty()&&!atom(refresh.s,8192)))return false;std::string account;if(!accountIdentity(token.s,account,stop)||(!a.account.empty()&&account!=a.account)){if(a.report)*a.report<<"OAUTH_STAGE IDENTITY_REFUSED\n";return false;}if(a.report)*a.report<<"OAUTH_STAGE IDENTITY_OK\n";if(initial)a.account=account;
    if(!refresh.s.empty()&&(initial||refresh.s!=a.refresh.s)){a.refresh.s.swap(refresh.s);if(!saveOAuth(a)){if(a.report)*a.report<<"OAUTH_STAGE KEYRING_SAVE_REFUSED\n";return false;}}
    a.access.s.swap(token.s);a.expires=std::chrono::steady_clock::now()+std::chrono::seconds(expires);return true;
}
bool refreshOAuth(OAuthAccount& a,const std::function<bool()>& stop){SecretText form{"grant_type=refresh_token&client_id="+encode(a.client)+"&refresh_token="+encode(a.refresh.s)};return exchangeOAuth(a,form.s,false,stop);}
// A missing scope is not repaired by refreshing the same grant. Preserve the
// structured 401 response for classification; never expose provider body text.
bool missingOAuthScope(Response& r){
    if(r.status!=401||r.bytes>oauthMax)return false;
    SecretText body;
    if(r.fd>=0){body.s.resize(r.bytes);if(lseek(r.fd,0,SEEK_SET)<0||!readAll(r.fd,reinterpret_cast<unsigned char*>(body.s.data()),body.s.size()))return false;}
    else body.s=r.body;
    auto j=parseJson(body.s);if(!j)return false;
    auto summary=field(j.get(),"error_summary");json_object* error=nullptr;
    return summary=="missing_scope"||summary.rfind("missing_scope/",0)==0||(json_object_object_get_ex(j.get(),"error",&error)&&field(error,".tag")=="missing_scope");
}
bool apiOAuth(OAuthAccount& a,const std::string& host,const std::string& path,const std::string& body,const std::string& type,const std::string& arg,Response& r,const std::function<bool()>& stop,int upload=-1,std::uint64_t n=0,std::uint64_t offset=0){
    if(a.access.s.empty()||std::chrono::steady_clock::now()>=a.expires){if(!refreshOAuth(a,stop))return false;}
    if(!requestOAuth(endpoint(host.c_str(),path.c_str()),body,a.access.s,type,arg,r,stop,upload,n,offset))return false;
    if(r.status!=401)return true;
    if(missingOAuthScope(r)){if(a.report)*a.report<<"OAUTH_STAGE REAUTHORIZE_REQUIRED\n";return true;}
    // Do not automatically replay a mutation on 401: retry later via deterministic readback.
    if(upload>=0)return false;
    return refreshOAuth(a,stop)&&requestOAuth(endpoint(host.c_str(),path.c_str()),body,a.access.s,type,arg,r,stop);
}
// Bind loopback BEFORE opening authorization page. No code or token in browser status or logs.
bool callbackOAuth(const std::string& client,const std::string& state,const std::string& verifier,std::string& code,std::ostream& out,const std::function<bool()>& stop,bool reauthorize=false){
    Fd server(socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0));if(server.n<0)return false;int one=1;setsockopt(server.n,SOL_SOCKET,SO_REUSEADDR,&one,sizeof(one));sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_port=htons(53683);addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);if(bind(server.n,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))||listen(server.n,4))return false;
    auto url=endpoint("www.dropbox.com","/oauth2/authorize")+"?response_type=code&client_id="+encode(client)+"&redirect_uri="+encode(redirectUri)+"&token_access_type=offline&code_challenge_method=S256&code_challenge="+encode(challenge(verifier))+"&state="+encode(state)+"&scope="+encode(oauthScopes)+(reauthorize?"&force_reapprove=true":"");
#ifdef SYSPULSE_OAUTH_VIRTUAL_TEST
    out<<"VIRTUAL_AUTH_URL "<<url<<'\n'<<std::flush;
#else
    if(!trusted("/usr/bin/xdg-open"))return false;
    std::array<char*,3> args{const_cast<char*>("/usr/bin/xdg-open"),url.data(),nullptr};pid_t child=-1;posix_spawn_file_actions_t fa;if(posix_spawn_file_actions_init(&fa))return false;int rc=posix_spawn_file_actions_addopen(&fa,0,"/dev/null",O_RDONLY,0);if(!rc)rc=posix_spawn_file_actions_addopen(&fa,1,"/dev/null",O_WRONLY,0);if(!rc)rc=posix_spawn_file_actions_addopen(&fa,2,"/dev/null",O_WRONLY,0);if(!rc)rc=posix_spawn_file_actions_addclosefrom_np(&fa,3);if(!rc)rc=posix_spawn(&child,args[0],&fa,nullptr,args.data(),environ);posix_spawn_file_actions_destroy(&fa);if(rc)return false;out<<"Complete provider sign-in in your browser.\n"<<std::flush;
#endif
    auto deadline=std::chrono::steady_clock::now()+std::chrono::minutes(3);for(int attempt=0;attempt<16;){if((stop&&stop())||std::chrono::steady_clock::now()>=deadline)return false;pollfd p{server.n,POLLIN,0};if(poll(&p,1,200)<=0)continue;Fd conn(accept4(server.n,nullptr,nullptr,SOCK_CLOEXEC|SOCK_NONBLOCK));if(conn.n<0)continue;++attempt;std::string req;auto until=std::chrono::steady_clock::now()+std::chrono::seconds(2);while(req.size()<8192&&req.find("\r\n\r\n")==req.npos&&std::chrono::steady_clock::now()<until){pollfd q{conn.n,POLLIN,0};if(poll(&q,1,100)<=0)continue;char b[1024];auto n=recv(conn.n,b,sizeof(b),0);if(n<=0)break;req.append(b,n);}std::map<std::string,std::string> kv;auto lineEnd=req.find("\r\n");auto end=req.find(" HTTP/1.");bool ok=req.size()<=8192&&req.rfind("GET /callback?",0)==0&&end!=req.npos&&end>14&&lineEnd==end+9&&(req[end+8]=='0'||req[end+8]=='1')&&req.find("\r\n\r\n")!=req.npos&&query(std::string_view(req).substr(14,end-14),kv)&&kv.count("state")&&kv["state"]==state;bool accepted=ok&&kv.count("code")&&!kv.count("error")&&atom(kv["code"],4096);const char* reply=accepted?"HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nCache-Control: no-store\r\nConnection: close\r\n\r\nAuthorization response received. Return to SysPulse.":"HTTP/1.1 400 Bad Request\r\nCache-Control: no-store\r\nConnection: close\r\n\r\nInvalid or declined authorization.";send(conn.n,reply,strlen(reply),MSG_NOSIGNAL);if(accepted){code=kv["code"];return true;}if(ok&&kv.count("error"))return false;
#ifndef SYSPULSE_OAUTH_VIRTUAL_TEST
    if(child>0&&waitpid(child,nullptr,WNOHANG)==child)child=-1;
#endif
    }return false;
}
bool authenticatedTree(int file,int dir,const Key& key,std::uint64_t bytes,const std::function<bool()>& stop){Fd bundle(openat(dir,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));Hash hash{};if(bundle.n<0||!crypt(file,bundle.n,key,bytes,false,hash,stop))return false;TreeState state{bundle.n,0,0,0,{},stop,{},{}};return unpackTree(state,-1)&&!(stop&&stop());}
std::string objectPath(const std::string& hash){return "/sp-"+hash+".spc";}
const char* downloadErrorClass(Response& r){
    if(r.status==200)return "NONE";
    if(r.status==429)return "RATE_LIMIT";
    if(r.status>=500)return "PROVIDER_ERROR";
    if(r.bytes>oauthMax||r.fd<0)return "UNCLASSIFIED";
    SecretText msg;msg.s.resize(r.bytes);if(lseek(r.fd,0,SEEK_SET)<0||!readAll(r.fd,reinterpret_cast<unsigned char*>(msg.s.data()),msg.s.size()))return "UNCLASSIFIED";
    for(auto& c:msg.s)if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');
    const auto has=[&](const char* text){return msg.s.find(text)!=std::string::npos;};
    if(r.status==409&&has("path/not_found"))return "NOT_FOUND";
    if(has("missing_scope")||has("required_scope")||has("required scope")||has("not permitted"))return "SCOPE_OR_PERMISSION";
    if(has("content-type")||has("content type"))return "CONTENT_TYPE";
    if(has("dropbox-api-arg")||has("url parameter"))return "API_ARGUMENT";
    if(has("request body")||has("content-length"))return "REQUEST_BODY";
    if(has("invalid_path")||has("invalid path")||has("did not match pattern"))return "PATH_FORMAT";
    if(r.status==401)return "AUTHORIZATION";
    return "UNCLASSIFIED";
}
bool missingObject(Response& r){if(r.status!=409||r.fd<0||r.bytes>oauthMax)return false;std::string s(r.bytes,'\0');if(lseek(r.fd,0,SEEK_SET)<0||!readAll(r.fd,reinterpret_cast<unsigned char*>(s.data()),s.size()))return false;auto j=parseJson(s);if(!j||field(j.get(),"error_summary").rfind("path/not_found/",0)!=0)return false;json_object *error=nullptr,*path=nullptr;if(!json_object_object_get_ex(j.get(),"error",&error))return true;return field(error,".tag")=="path"&&json_object_object_get_ex(error,"path",&path)&&field(path,".tag")=="not_found";}
bool quotaOAuth(OAuthAccount& a,std::uint64_t n,const std::function<bool()>& stop){Response r;if(!apiOAuth(a,"api.dropboxapi.com","/2/users/get_space_usage","null","application/json",{},r,stop)||r.status!=200)return false;auto j=parseJson(r.body);json_object *used=nullptr,*allocation=nullptr,*total=nullptr;if(!j||!json_object_object_get_ex(j.get(),"used",&used)||!json_object_is_type(used,json_type_int)||!json_object_object_get_ex(j.get(),"allocation",&allocation)||field(allocation,".tag")!="individual"||!json_object_object_get_ex(allocation,"allocated",&total)||!json_object_is_type(total,json_type_int))return false;auto u=json_object_get_int64(used),t=json_object_get_int64(total);return u>=0&&t>=u&&static_cast<std::uint64_t>(t-u)>=n;}
// Sequential upload sessions. Incomplete sessions are never published; retry starts a new
// session only after deterministic remote readback. No offset or commit is blindly replayed.
bool sendDropboxObject(OAuthAccount& a,int fd,std::uint64_t n,const std::string& hash,Response& final,std::ostream& out,const std::function<bool()>& stop){
    const std::string commit="{\"path\":\""+objectPath(hash)+"\",\"mode\":\"add\",\"autorename\":false,\"strict_conflict\":true}";
    if(n<=dropboxSingleLimit)return apiOAuth(a,"content.dropboxapi.com","/2/files/upload",{},"application/octet-stream",commit,final,stop,fd,n);
    if(n>dropboxCap)return false;
    const auto until=std::chrono::steady_clock::now()+std::chrono::minutes(35);
    const std::function<bool()> bounded=[&]{return (stop&&stop())||std::chrono::steady_clock::now()>=until;};
    Response start; if(!apiOAuth(a,"content.dropboxapi.com","/2/files/upload_session/start",{},"application/octet-stream","{\"close\":false}",start,bounded,fd,dropboxChunk,0)||start.status!=200){out<<"OAUTH_STAGE SESSION_START_REFUSED\n";return false;}
    auto j=parseJson(start.body);SecretText session{field(j.get(),"session_id")};if(!atom(session.s,1024))return false;
    std::uint64_t offset=dropboxChunk;
    auto cursor=[&]{return "{\"session_id\":\""+session.s+"\",\"offset\":"+std::to_string(offset)+"}";};
    while(n-offset>dropboxChunk){if(bounded())return false;Response append;
        const auto arg="{\"cursor\":"+cursor()+",\"close\":false}";
        if(!apiOAuth(a,"content.dropboxapi.com","/2/files/upload_session/append_v2",{},"application/octet-stream",arg,append,bounded,fd,dropboxChunk,offset)||append.status!=200){out<<"OAUTH_STAGE SESSION_APPEND_REFUSED\n";return false;}
        offset+=dropboxChunk;
    }
    const auto arg="{\"cursor\":"+cursor()+",\"commit\":"+commit+"}";
    const bool sent=apiOAuth(a,"content.dropboxapi.com","/2/files/upload_session/finish",{},"application/octet-stream",arg,final,bounded,fd,n-offset,offset);
    if(!sent)out<<"OAUTH_STAGE SESSION_FINISH_UNCONFIRMED\n";
    else out<<"OAUTH_STAGE SESSION_FINISH_HTTP "<<final.status<<"\n";
    return sent;
}
bool getObject(OAuthAccount& a,const std::string& hash,Response& r,const std::function<bool()>& stop){return apiOAuth(a,"content.dropboxapi.com","/2/files/download",{},{},jsonText({{"path",objectPath(hash)}}),r,stop);}
}
int enrollDropboxOAuth(const std::string& client,std::istream& in,std::ostream& out,const std::function<bool()>& stop){
    if(!ordinary()||!clientKey(client))return 4;
    out<<"Connect a Dropbox account using a registered App Folder public client; approve only the selected backup scopes. Type CONNECT DROPBOX\n"<<std::flush;std::string answer;if(!std::getline(in,answer)||answer!="CONNECT DROPBOX"||(stop&&stop()))return 2;
#ifndef SYSPULSE_OAUTH_VIRTUAL_TEST
    if(!trusted("/usr/bin/secret-tool")){out<<"Secret Service helper unavailable.\n";return 4;}
#endif
    OAuthAccount a;a.id=randomHex(16);a.client=client;auto lock=lockOAuth(a.id);SecretText verifier{randomHex(32)},code;auto state=randomHex(32);if(lock.n<0||state.empty()||verifier.s.empty()||!callbackOAuth(client,state,verifier.s,code.s,out,stop)){out<<"Enrollment cancelled or failed.\n";return 4;}
    SecretText form{"grant_type=authorization_code&client_id="+encode(client)+"&redirect_uri="+encode(redirectUri)+"&code_verifier="+encode(verifier.s)+"&code="+encode(code.s)};a.report=&out;if(!exchangeOAuth(a,form.s,true,stop)){out<<"Enrollment failed: provider or credential store refused.\n";return 4;}
    out<<"Dropbox account connected. Profile ID: "<<a.id<<"\nNo backup uploaded.\n";return 0;
}
int reauthorizeDropboxOAuth(const std::string& id,std::istream& in,std::ostream& out,const std::function<bool()>& stop){
    if(!ordinary()||!profileId(id))return 4;
    out<<"Renew permissions for the SAME Dropbox account and application. Existing schedule grants remain valid. Type REAUTHORIZE DROPBOX\n"<<std::flush;
    std::string answer;if(!std::getline(in,answer)||answer!="REAUTHORIZE DROPBOX"||(stop&&stop()))return 2;
    auto lock=lockOAuth(id);OAuthAccount a;a.id=id;a.report=&out;
    if(lock.n<0||!loadOAuth(a))return 4;
    SecretText verifier{randomHex(32)},code;auto state=randomHex(32);
    if(state.empty()||verifier.s.empty()||!callbackOAuth(a.client,state,verifier.s,code.s,out,stop,true))return 4;
    SecretText form{"grant_type=authorization_code&client_id="+encode(a.client)+"&redirect_uri="+encode(redirectUri)+"&code_verifier="+encode(verifier.s)+"&code="+encode(code.s)};
    if(!exchangeOAuth(a,form.s,true,stop)){out<<"Reauthorization refused; no replacement credential accepted.\n";return 4;}
    out<<"Same-account Dropbox profile reauthorized. Profile ID: "<<id<<"\nNo backup uploaded.\n";return 0;
}
int disconnectDropboxOAuth(const std::string& id,std::istream& in,std::ostream& out,const std::function<bool()>& stop){
    if(!ordinary()||!profileId(id))return 4;
    out<<"Revoke this provider authorization and remove its local credential. Existing backups and recovery keys remain. Type DISCONNECT DROPBOX\n"<<std::flush;
    std::string answer;if(!std::getline(in,answer)||answer!="DISCONNECT DROPBOX"||(stop&&stop()))return 2;
    auto lock=lockOAuth(id);OAuthAccount a;a.id=id;a.report=&out;
    if(lock.n<0||!loadOAuth(a)||!refreshOAuth(a,stop)){out<<"Disconnect not completed; revoke in Dropbox Connected apps if authorization is already invalid.\n";return 4;}
    Response r;if(!requestOAuth(endpoint("api.dropboxapi.com","/2/auth/token/revoke"),{},a.access.s,{}, {},r,stop)||r.status!=200){out<<"Provider revocation not confirmed; credential retained.\n";return 4;}
    SecretText unused;if(!secretOAuth(false,id,unused,true)){out<<"Provider revocation confirmed; local credential removal failed. Remove the matching Secret Service item locally.\n";return 4;}
    out<<"Provider authorization revoked and local credential cleared. Existing backup objects retained.\n";return 0;
}
static int transferDropboxPinned(bool upload,const std::string& id,const std::string& file,const std::string& key,const std::string& expected,std::istream& in,std::ostream& out,const std::function<bool()>& stop,const std::string& accountPin,const std::string& keyPin,const std::string& basePath={}){
    auto refuse=[&]{out<<"Dropbox operation refused or not verified. No recovery success claimed.\n";return 4;};if(!ordinary()||!profileId(id)||(!upload&&!validHash(expected))||(stop&&stop()))return refuse();
    auto kp=parent(key),fp=parent(file);if(!kp||!fp||!privateDir(kp->dir.n)||!privateDir(fp->dir.n))return refuse();struct stat ks{},ss{};Key secret;auto kf=input(*kp,ks,32);if(kf.n<0||(ks.st_mode&0777)!=0600||ks.st_size!=32||!readAll(kf.n,secret.bytes.data(),32)||!stable(kf.n,*kp,ks)||(!keyPin.empty()&&digestFile(kf.n,32)!=keyPin))return refuse();
    const bool delta=!basePath.empty();std::unique_ptr<Parent> bp;struct stat bs{};Fd bf,plainBase;std::string baseHash;
    if(delta){bp=parent(basePath);if(!bp||!privateDir(bp->dir.n))return refuse();bf=input(*bp,bs,dropboxCap);if(bf.n<0||(bs.st_mode&0777)!=0600||bs.st_size<44)return refuse();baseHash=digestFile(bf.n,static_cast<std::uint64_t>(bs.st_size),stop);plainBase=Fd(openat(fp->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));Hash h{};if(!validHash(baseHash)||plainBase.n<0||!crypt(bf.n,plainBase.n,secret,static_cast<std::uint64_t>(bs.st_size),false,h,stop))return refuse();TreeState t{plainBase.n,0,0,0,{},stop,ks,{}};if(!unpackTree(t,-1)||!stable(bf.n,*bp,bs))return refuse();}
    auto baseStable=[&]{return !delta||stable(bf.n,*bp,bs);};
    auto authenticate=[&](int fd,std::uint64_t bytes){if(!delta)return authenticatedTree(fd,fp->dir.n,secret,bytes,stop);Fd d(openat(fp->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600)),t(openat(fp->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));Hash h{};if(d.n<0||t.n<0||!crypt(fd,d.n,secret,bytes,false,h,stop)||!expandDelta(plainBase.n,d.n,t.n,baseHash,stop))return false;TreeState tree{t.n,0,0,0,{},stop,ks,{}};return unpackTree(tree,-1)&&baseStable();};
    Fd source,snapshot;std::string hash=expected;std::uint64_t n=0;if(upload){source=input(*fp,ss,dropboxCap);if(source.n<0||(ss.st_mode&0777)!=0600||ss.st_size<44||!authenticate(source.n,ss.st_size)||!stable(source.n,*fp,ss))return refuse();n=ss.st_size;hash=digestFile(source.n,n);if(!validHash(hash)||(!expected.empty()&&expected!=hash))return refuse();snapshot=Fd(openat(fp->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));if(snapshot.n<0||lseek(source.n,0,SEEK_SET)<0)return refuse();std::array<unsigned char,65536> buffer{};auto left=n;while(left){if(stop&&stop())return refuse();auto size=static_cast<std::size_t>(std::min<std::uint64_t>(left,buffer.size()));if(!readAll(source.n,buffer.data(),size)||!writeAll(snapshot.n,buffer.data(),size))return refuse();left-=size;}if(!atEnd(source.n)||!stable(source.n,*fp,ss)||digestFile(snapshot.n,n)!=hash||!authenticate(snapshot.n,n))return refuse();}else if(!absent(*fp))return refuse();
    const std::string consent=delta?(upload?"UPLOAD DROPBOX DELTA":"FETCH DROPBOX DELTA"):(upload?"UPLOAD DROPBOX":"FETCH DROPBOX");out<<(delta?"Two-object delta depends on the exact remote full base. Keep both objects and the recovery key. ":"Authenticated encrypted archive transfer. ")<<"Type "<<consent<<"\n"<<std::flush;std::string answer;if(!std::getline(in,answer)||answer!=consent||(stop&&stop()))return 2;
    auto lock=lockOAuth(id);OAuthAccount a;a.id=id;a.report=&out;if(lock.n<0){out<<"OAUTH_STAGE PROFILE_LOCK_REFUSED\n";return refuse();}if(!loadOAuth(a)){out<<"OAUTH_STAGE KEYRING_LOAD_REFUSED\n";return refuse();}out<<"OAUTH_STAGE KEYRING_LOAD_OK\n";if(!accountPin.empty()&&accountPin!=challenge(a.client+"\n"+a.account)){out<<"OAUTH_STAGE ACCOUNT_PIN_REFUSED\n";return refuse();}if(!refreshOAuth(a,stop)){out<<"OAUTH_STAGE REFRESH_REFUSED\n";return refuse();}out<<"OAUTH_STAGE REFRESH_OK\n";
    if(delta){Fd remoteBase(openat(fp->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));if(remoteBase.n<0)return refuse();Response br;br.fd=remoteBase.n;br.limit=dropboxCap;if(!getObject(a,baseHash,br,stop)||br.status!=200||br.bytes!=static_cast<std::uint64_t>(bs.st_size)||digestFile(remoteBase.n,br.bytes,stop)!=baseHash||!baseStable()){out<<"OAUTH_STAGE DELTA_BASE_REFUSED\n";return refuse();}out<<"OAUTH_STAGE DELTA_BASE_OK\n";}
    Fd stage=upload?Fd(openat(fp->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600)):staging(*fp);if(stage.n<0)return refuse();Response r;r.fd=stage.n;r.limit=dropboxCap;
    if(!getObject(a,hash,r,stop)){out<<"OAUTH_STAGE DOWNLOAD_TRANSPORT_REFUSED\n";return refuse();}out<<"OAUTH_STAGE DOWNLOAD_HTTP "<<r.status<<"\n";out<<"OAUTH_STAGE DOWNLOAD_CLASS "<<downloadErrorClass(r)<<"\n";
    if(upload&&missingObject(r)){if(!quotaOAuth(a,n,stop)){out<<"OAUTH_STAGE QUOTA_REFUSED\n";return refuse();}out<<"OAUTH_STAGE QUOTA_OK\n";if(!stable(source.n,*fp,ss)||digestFile(source.n,n)!=hash)return refuse();Response send;bool sent=sendDropboxObject(a,snapshot.n,n,hash,send,out,stop);out<<"OAUTH_STAGE UPLOAD_HTTP "<<send.status<<"\n";if(!sent||(send.status!=200&&send.status!=409))return refuse();if(!getObject(a,hash,r,stop)){out<<"OAUTH_STAGE DOWNLOAD_TRANSPORT_REFUSED\n";return refuse();}out<<"OAUTH_STAGE DOWNLOAD_HTTP "<<r.status<<"\n";out<<"OAUTH_STAGE DOWNLOAD_CLASS "<<downloadErrorClass(r)<<"\n";}
    out<<"OAUTH_STAGE VERIFY_CIPHERTEXT\n";if(r.status!=200||r.bytes<44||(upload&&r.bytes!=n)||digestFile(stage.n,r.bytes)!=hash||!authenticate(stage.n,r.bytes)||!stable(kf.n,*kp,ks)||!baseStable()||(stop&&stop()))return refuse();
    if(upload){if(!stable(source.n,*fp,ss)||digestFile(source.n,n)!=hash)return refuse();}else if(!publish(*fp,stage.n))return refuse();out<<"Authenticated independent Dropbox readback. SHA256: "<<hash<<"\n";return 0;
}
int runDropboxOAuthTransfer(bool upload,const std::string& id,const std::string& file,const std::string& key,const std::string& expected,std::istream& in,std::ostream& out,const std::function<bool()>& stop){return transferDropboxPinned(upload,id,file,key,expected,in,out,stop,{},{});}
int runDropboxDeltaTransfer(bool upload,const std::string& id,const std::string& base,const std::string& file,const std::string& key,const std::string& expected,std::istream& in,std::ostream& out,const std::function<bool()>& stop){if(base.empty())return 4;return transferDropboxPinned(upload,id,file,key,expected,in,out,stop,{},{},base);}
#include "dropbox_schedule.inc"

#else
int reauthorizeDropboxOAuth(const std::string&,std::istream&,std::ostream&,const std::function<bool()>&){return 4;}
int disconnectDropboxOAuth(const std::string&,std::istream&,std::ostream&,const std::function<bool()>&){return 4;}
int enrollDropboxOAuth(const std::string&,std::istream&,std::ostream&,const std::function<bool()>&){return 4;}
int runDropboxDeltaTransfer(bool,const std::string&,const std::string&,const std::string&,const std::string&,const std::string&,std::istream&,std::ostream&,const std::function<bool()>&){return 4;}
int runDropboxOAuthTransfer(bool,const std::string&,const std::string&,const std::string&,const std::string&,std::istream&,std::ostream&,const std::function<bool()>&){return 4;}
int enrollDropboxSchedule(const std::string&,const std::string&,std::istream&,std::ostream&,const std::function<bool()>&){return 4;}
int revokeDropboxSchedule(const std::string&,std::istream&,std::ostream&){return 4;}
int runDropboxSchedule(const std::string&,std::ostream&,const std::function<bool()>&,const std::string&,const std::string&){return 4;}
int exportDropboxRecoveryTicket(const std::string&,const std::string&,const std::string&,std::istream&,std::ostream&,const std::function<bool()>&){return 4;}
int recoverDropboxTicket(const std::string&,const std::string&,const std::string&,const std::string&,std::istream&,std::ostream&,const std::function<bool()>&){return 4;}
int restoreDropboxSchedule(const std::string&,const std::string&,const std::string&,std::istream&,std::ostream&,const std::function<bool()>&){return 4;}
int inspectDropboxSchedule(const std::string&,std::ostream&,const std::function<bool()>&){return 4;}
int verifyDropboxSchedule(const std::string&,std::istream&,std::ostream&,const std::function<bool()>&,const std::string&){return 4;}
int exportDropboxScheduleTimer(const std::string&,const std::string&,std::istream&,std::ostream&){return 4;}
#endif
