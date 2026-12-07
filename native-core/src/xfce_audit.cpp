// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/xfce_audit.hpp"
#include "syspulse/native/archive_admission.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <sstream>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <pwd.h>
namespace syspulse::native {
namespace {
namespace fs=std::filesystem;
using V=std::string_view;
V trim(V s){auto a=s.find_first_not_of(" \t\r\n");return a==s.npos?V{}:s.substr(a,s.find_last_not_of(" \t\r\n")-a+1);}
V row(V& s){auto n=s.find('\n');auto v=s.substr(0,n);s=n==s.npos?V{}:s.substr(n+1);if(!v.empty()&&v.back()=='\r')v.remove_suffix(1);return v;}
std::optional<unsigned> number(V s){unsigned n{};if(s.empty()||s.size()>9)return {};auto r=std::from_chars(s.data(),s.data()+s.size(),n);return r.ec==std::errc{}&&r.ptr==s.data()+s.size()?std::optional<unsigned>(n):std::nullopt;}
std::optional<std::map<std::string,std::string>> fields(V text){
    if(text.empty()||text.size()>65536||text.find('\0')!=text.npos)return {};
    bool found=false,inside=false;std::map<std::string,std::string> m;unsigned rows=0;
    while(!text.empty()){auto l=trim(row(text));if(++rows>2048||l.size()>4096)return {};if(l.empty()||l.front()=='#')continue;
        if(l.front()=='['){if(l.back()!=']')return {};inside=l=="[Desktop Entry]";if(inside&&found)return {};found|=inside;continue;}
        if(!inside)continue;
        auto p=l.find('=');if(p==l.npos||p==0)return {};auto k=std::string(l.substr(0,p));if(!m.emplace(k,std::string(l.substr(p+1))).second)return {};
    }if(!found)return {};return m;
}
std::optional<std::string> unescape(V s){std::string r;for(std::size_t i=0;i<s.size();++i){char c=s[i];if(c=='\\'){if(++i>=s.size())return {};switch(s[i]){case 's':c=' ';break;case 'n':c='\n';break;case 't':c='\t';break;case 'r':c='\r';break;case '\\':c='\\';break;default:return {};}}r+=c;}return r;}
std::optional<std::string> execFirst(V s){auto decoded=unescape(s);if(!decoded)return {};V v=trim(*decoded);if(v.empty())return {};std::string first;bool quoted=v.front()=='"';std::size_t i=quoted?1:0;bool ended=!quoted;for(;i<v.size();++i){char c=v[i];if(quoted&&c=='"'){ended=true;++i;break;}if(!quoted&&(c==' '||c=='\t'))break;if(c=='\\'){if(!quoted||++i>=v.size()||V("\"`$\\").find(v[i])==V::npos)return {};c=v[i];}else if(V("`$%\n\r\t").find(c)!=V::npos||(!quoted&&V("\"'<>~|&;*?#()").find(c)!=V::npos))return {};first+=c;}
    if(!ended||first.empty()||first.size()>1024||(i<v.size()&&v[i]!=' '&&v[i]!='\t'))return {};
    if(first.find('/')!=first.npos&&first.front()!='/')return {};
    return first;
}
bool listContains(V s,V item){while(!s.empty()){auto p=s.find(';');if(s.substr(0,p)==item)return true;if(p==s.npos)break;s.remove_prefix(p+1);}return false;}
std::optional<std::string> readBounded(const fs::path& p){int fd=open(p.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);if(fd<0)return {};struct stat st{};if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||st.st_size>65536){close(fd);return {};}
    std::string r(static_cast<std::size_t>(st.st_size), '\0');std::size_t at=0;while(at<r.size()){auto n=read(fd,r.data()+at,r.size()-at);if(n<0&&errno==EINTR)continue;if(n<=0){close(fd);return {};}at+=static_cast<std::size_t>(n);}char extra{};auto n=read(fd,&extra,1);close(fd);if(n!=0)return {};return r;}
std::vector<fs::path> roots(const char* env,const char* fallback,bool& partial){std::vector<fs::path> out;const char* e=getenv(env);V s=e&&*e?e:fallback;if(s.size()>4096){partial=true;return out;}while(!s.empty()){auto p=s.find(':');auto v=s.substr(0,p);fs::path a(v);if(a.is_absolute()&&v.size()<=1024&&out.size()<16)out.push_back(a);else partial=true;if(p==s.npos)break;s.remove_prefix(p+1);}return out;}
std::optional<fs::path> home(){if(getuid()==0||getuid()!=geteuid()||getgid()!=getegid())return {};auto* p=getpwuid(getuid());if(!p||!p->pw_dir)return {};fs::path h(p->pw_dir);if(!h.is_absolute())return {};return h;}
std::optional<bool> existsFile(const fs::path& p){std::error_code ec;auto s=fs::status(p,ec);if(ec&&ec!=std::errc::no_such_file_or_directory&&ec!=std::errc::not_a_directory)return {};return fs::is_regular_file(s);}
std::optional<bool> executable(const std::string& name){if(name.empty())return {};auto check=[](const fs::path& p)->std::optional<bool>{auto f=existsFile(p);if(!f||!*f)return f;if(access(p.c_str(),X_OK)==0)return true;if(errno==EACCES)return false;return {};};if(name.front()=='/')return check(name);bool partial=false;auto paths=roots("PATH","/usr/local/bin:/usr/bin:/bin",partial);for(auto& p:paths){auto f=check(p/name);if(f.value_or(false))return true;if(!f)partial=true;}if(partial)return {};return false;}
}
DesktopEntryEvidence desktopEntryEvidence(V text){DesktopEntryEvidence e;auto m=fields(text);if(!m)return e;auto get=[&](const char* k){auto i=m->find(k);return i==m->end()?std::string{}:i->second;};e.module=get("X-XFCE-Module");
    for(auto k:{"Hidden","DBusActivatable","X-GNOME-Autostart-enabled"}){auto i=m->find(k);if(i!=m->end()&&i->second!="true"&&i->second!="false")return e;}
    if(get("Hidden")=="true"||get("X-GNOME-Autostart-enabled")=="false"){e.state=DesktopEntryEvidence::State::Excluded;return e;}
    if(m->count("OnlyShowIn")&&m->count("NotShowIn"))return e;
    if((m->count("OnlyShowIn")&&!listContains(get("OnlyShowIn"),"XFCE"))||listContains(get("NotShowIn"),"XFCE")){e.state=DesktopEntryEvidence::State::Excluded;return e;}
    if(get("Type")!="Application")return e;
    auto t=get("TryExec");if(!t.empty()){auto u=unescape(t);if(!u||u->empty()||u->find_first_of("\n\r\t")!=u->npos||(u->find('/')!=u->npos&&u->front()!='/'))return e;e.tryExec=*u;}
    if(get("DBusActivatable")=="true"){e.state=DesktopEntryEvidence::State::BusActivated;return e;}
    auto x=execFirst(get("Exec"));if(!x)return e;e.executable=*x;e.state=DesktopEntryEvidence::State::Candidate;return e;
}
std::optional<std::vector<unsigned>> xfceIdArray(V text){if(text.size()>4096||text.find('\0')!=text.npos)return {};text=trim(text);std::vector<unsigned> ids;std::set<unsigned> seen;constexpr V head="Value is an array with ",tail=" items:";auto first=trim(row(text));unsigned count=1;if(first.rfind(head,0)==0){if(first.size()<head.size()+tail.size()||first.substr(first.size()-tail.size())!=tail)return {};auto n=number(first.substr(head.size(),first.size()-head.size()-tail.size()));if(!n||*n>64)return {};count=*n;}else{auto n=number(first);if(!n||!*n||!trim(text).empty())return {};return std::vector<unsigned>{*n};}while(!text.empty()){auto v=trim(row(text));if(v.empty())continue;auto n=number(v);if(!n||!*n||!seen.insert(*n).second||ids.size()>=64)return {};ids.push_back(*n);}if(ids.size()!=count)return {};return ids;}
bool xfceModuleName(V v){return !v.empty()&&v.size()<=80&&std::all_of(v.begin(),v.end(),[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_';});}
std::string xfceAdditionalEvidence(V panelPaths){
    std::ostringstream o;auto h=home();if(!h)return "XFCE extended checks: ordinary account unavailable.\n";
    bool partial=false;auto cfg=roots("XDG_CONFIG_DIRS","/etc/xdg",partial);auto user=roots("XDG_CONFIG_HOME",(*h/".config").c_str(),partial);if(user.size()!=1)partial=true;cfg.insert(cfg.begin(),user.begin(),user.end());
    std::set<std::string> seen;unsigned active=0,excluded=0,bus=0,unknown=0,missing=0,trySkip=0,scanned=0;for(auto& root:cfg){std::error_code ec;fs::directory_iterator it(root/"autostart",ec),end;if(ec){if(ec!=std::errc::no_such_file_or_directory)partial=true;continue;}for(;it!=end;it.increment(ec)){if(ec){partial=true;break;}if(++scanned>512){partial=true;break;}auto p=it->path();if(p.extension()!=".desktop"||!seen.insert(p.filename().string()).second)continue;auto raw=readBounded(p);if(!raw){++unknown;continue;}auto e=desktopEntryEvidence(*raw);if(e.state==DesktopEntryEvidence::State::Excluded){++excluded;continue;}if(e.state==DesktopEntryEvidence::State::Unknown){++unknown;continue;}if(!e.tryExec.empty()){auto f=executable(e.tryExec);if(!f){++unknown;continue;}if(!*f){++trySkip;continue;}}if(e.state==DesktopEntryEvidence::State::BusActivated){++bus;continue;}auto f=executable(e.executable);if(!f)++unknown;else if(!*f)++missing;else ++active;}if(ec)partial=true;if(scanned>512)break;}
    o<<"XFCE autostart evidence: "<<active<<" executable candidates, "<<excluded<<" excluded, "<<trySkip<<" TryExec skipped, "<<bus<<" D-Bus activation candidates, "<<missing<<" executable not found or not executable, "<<unknown<<" unknown; "<<(partial?"partial":"bounded directory sample")<<". No launch tested.\n";
    bool dataPartial=false;auto data=roots("XDG_DATA_DIRS","/usr/local/share:/usr/share",dataPartial);auto ud=roots("XDG_DATA_HOME",(*h/".local/share").c_str(),dataPartial);data.insert(data.begin(),ud.begin(),ud.end());
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);unsigned queries=0;auto query=[&](const char* channel,const std::string& property)->std::optional<std::string>{if(++queries>16||std::chrono::steady_clock::now()>=deadline)return {};return captureDiagnosticInspection({"/usr/bin/xfconf-query","-c",channel,"-p",property},true);};
    unsigned linked=0,descriptor=0,module=0,unresolved=0;bool panelPartial=dataPartial;auto panels=query("xfce4-panel","/panels");auto ids=panels?xfceIdArray(*panels):std::nullopt;std::set<unsigned> pluginIds;
    if(!ids)panelPartial=true;else for(auto id:*ids){auto prop="/panels/panel-"+std::to_string(id)+"/plugin-ids";if([&]{auto paths=panelPaths;while(!paths.empty())if(trim(row(paths))==prop)return false;return true;}()){panelPartial=true;continue;}auto raw=query("xfce4-panel",prop);auto list=raw?xfceIdArray(*raw):std::nullopt;if(!list){panelPartial=true;continue;}for(auto n:*list){++linked;if(!pluginIds.insert(n).second){panelPartial=true;continue;}auto val=query("xfce4-panel","/plugins/plugin-"+std::to_string(n));if(!val||!xfceModuleName(trim(*val))){++unresolved;panelPartial=true;continue;}auto name=std::string(trim(*val));std::optional<std::string> file;for(auto& d:data){file=readBounded(d/"xfce4/panel/plugins"/(name+".desktop"));if(file)break;}if(!file){++unresolved;continue;}++descriptor;auto f=fields(*file);if(!f||!f->count("X-XFCE-Module")||!xfceModuleName(f->at("X-XFCE-Module"))){++unresolved;continue;}auto lib="lib"+f->at("X-XFCE-Module")+".so";bool present=false;for(const char* dir:{"/usr/lib/x86_64-linux-gnu/xfce4/panel/plugins","/usr/lib/xfce4/panel/plugins","/usr/local/lib/xfce4/panel/plugins"})if(existsFile(fs::path(dir)/lib).value_or(false))present=true;if(present)++module;else ++unresolved;}}
    o<<"XFCE panel linkage: "<<linked<<" configured ID references, "<<descriptor<<" descriptors read, "<<module<<" matching library files in known AMD64 locations, "<<unresolved<<" unresolved; "<<(panelPartial||queries>16?"partial":"bounded sample")<<". Presence is not plugin load or ABI verification.\n";
    auto theme=captureDiagnosticInspection({"/usr/bin/xfconf-query","-c","xsettings","-p","/Net/ThemeName"},true);bool found=false;auto themeName=theme?trim(*theme):V{};bool valid=!themeName.empty()&&themeName.size()<=120&&themeName!="."&&themeName!=".."&&themeName.find_first_of("/\\\r\n") == V::npos&&themeName.find('\0')==V::npos;
    if(valid){std::vector<fs::path> ts{*h/".themes"};for(auto& d:data)ts.push_back(d/"themes");for(auto& t:ts)if(existsFile(t/std::string(themeName)/"gtk-3.0/gtk.css").value_or(false))found=true;}
    o<<"XFCE extended status: "<<(missing||unresolved?"REVIEW":partial||dataPartial||panelPartial||unknown||!valid||!found?"UNKNOWN":"NO FLAG IN SAMPLE")<<"; configuration and functionality remain separate.\n";
    o<<"XFCE GTK theme: "<<(found?"GTK3 stylesheet observed":valid?"stylesheet not observed in bounded XDG roots (built-in or other layouts possible)":"UNKNOWN")<<". Theme compatibility and rendering not verified.\n";return o.str();
}
}
