// SPDX-License-Identifier: GPL-3.0-or-later
// Read-only adaptation of the storage and network tuning evidence in sysdiag.
#include "syspulse/native/device_health.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>
namespace syspulse::native {
namespace {
std::string_view trim(std::string_view s){auto a=s.find_first_not_of(" \t\r\n");return a==s.npos?std::string_view{}:s.substr(a,s.find_last_not_of(" \t\r\n")-a+1);}
std::optional<std::uint64_t> number(std::string_view s){s=trim(s);if(s.empty()||s.size()>20)return {};std::uint64_t n{};const auto r=std::from_chars(s.data(),s.data()+s.size(),n);if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size())return {};return n;}
bool safeToken(std::string_view s){return !s.empty()&&s.size()<=32&&std::all_of(s.begin(),s.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.';});}
std::string read(const std::filesystem::path& path,std::size_t limit){std::ifstream f(path,std::ios::binary);if(!f)return {};std::string b(limit+1,'\0');f.read(b.data(),static_cast<std::streamsize>(b.size()));if(f.bad()||static_cast<std::size_t>(f.gcount())>limit)return {};b.resize(static_cast<std::size_t>(f.gcount()));return b;}
std::string compact(std::string_view s){std::string out;for(char c:s)if(c!=' '&&c!='\t'&&c!='\r'&&c!='\n')out+=c;return out;}
bool add(std::uint64_t& n,std::uint64_t v){if(v>std::numeric_limits<std::uint64_t>::max()-n)return false;n+=v;return true;}
}
std::optional<std::string> activeScheduler(std::string_view s){if(s.empty()||s.size()>256)return {};std::istringstream in{std::string(s)};std::set<std::string> seen;std::string tok,active;while(in>>tok){bool selected=tok.size()>2&&tok.front()=='['&&tok.back()==']';if(selected)tok=tok.substr(1,tok.size()-2);if(!safeToken(tok)||!seen.insert(tok).second)return {};if(selected){if(!active.empty())return {};active=tok;}}if(active.empty())return {};return active;}
QueueEvidence parseQueueEvidence(std::string_view rotation,std::string_view scheduler,std::string_view ahead,std::string_view discard){QueueEvidence q;auto rot=number(rotation);if(rot&&*rot<=1)q.rotational=*rot==1;q.scheduler=activeScheduler(scheduler);q.readAheadKiB=number(ahead);q.discardBytes=number(discard);return q;}
DeviceHealth collectDeviceHealth(){DeviceHealth d;
#if defined(__linux__)
    std::error_code ec;std::filesystem::directory_iterator it("/sys/block",ec),end;if(ec)return d;d.available=true;unsigned scanned=0;for(;!ec&&it!=end;it.increment(ec)){if(++scanned>4096){d.partial=true;break;}auto path=it->path();auto name=path.filename().string();if(name.rfind("loop",0)==0||name.rfind("ram",0)==0||name.rfind("zram",0)==0||name.rfind("sr",0)==0)continue;
        // Only actual device-backed queues: exclude dm/md and other virtual devices.
        std::error_code deviceError;const bool physical=std::filesystem::exists(path/"device",deviceError);if(deviceError){d.partial=true;continue;}if(!physical)continue;if(d.queues.size()>=32){d.partial=true;break;}auto q=path/"queue";auto evidence=parseQueueEvidence(read(q/"rotational",64),read(q/"scheduler",256),read(q/"read_ahead_kb",64),read(q/"discard_max_bytes",64));if(!evidence.rotational||!evidence.scheduler||!evidence.readAheadKiB||!evidence.discardBytes)d.partial=true;d.queues.push_back(std::move(evidence));}if(ec)d.partial=true;
#endif
    return d;}
std::string deviceHealthReport(const DeviceHealth& d){std::ostringstream out;out<<"Storage queue evidence (read-only)\n";if(!d.available){out<<"Device queue evidence unavailable.\n";return out.str();}if(d.queues.empty())out<<"No readable device-backed queues found.\n";unsigned rotational=0,solid=0,unknown=0,discard=0,unknownDiscard=0;std::set<std::string> schedulers;std::optional<std::uint64_t> min,max;for(const auto& q:d.queues){if(!q.rotational)++unknown;else if(*q.rotational)++rotational;else ++solid;if(q.scheduler)schedulers.insert(*q.scheduler);if(q.readAheadKiB){min=min?std::min(*min,*q.readAheadKiB):*q.readAheadKiB;max=max?std::max(*max,*q.readAheadKiB):*q.readAheadKiB;}if(!q.discardBytes)++unknownDiscard;else if(*q.discardBytes)++discard;}
    out<<"Queues: "<<rotational<<" rotational, "<<solid<<" non-rotational, "<<unknown<<" unknown.\n";out<<"Active schedulers:";if(schedulers.empty())out<<" unknown";else for(const auto& s:schedulers)out<<' '<<s;out<<'\n';out<<"Read-ahead KiB range: ";if(min)out<<*min<<" - "<<*max;else out<<"unknown";out<<'\n'<<"Discard advertised by "<<discard<<" queues; "<<unknownDiscard<<" unknown.\n";if(d.partial)out<<"Queue evidence incomplete or capped.\n";out<<"Discard is not proof of TRIM or drive health.\nNo scheduler or read-ahead settings changed.\n";return out.str();}
std::optional<NetworkHealth> parseNetworkHealth(std::string_view s){if(s.empty()||s.size()>65536||s.find('\0')!=s.npos)return {};std::istringstream in{std::string(s)};std::string line;if(!std::getline(in,line)||compact(line)!="Inter-|Receive|Transmit")return {};if(!std::getline(in,line)||compact(line)!="face|bytespacketserrsdropfifoframecompressedmulticast|bytespacketserrsdropfifocollscarriercompressed")return {};NetworkHealth h;std::set<std::string> names;while(std::getline(in,line)){if(trim(line).empty())continue;auto colon=line.find(':');if(colon==line.npos||line.find(':',colon+1)!=line.npos)return {};auto name=trim(std::string_view(line).substr(0,colon));if(name.empty()||name.size()>15||!safeToken(name)||!names.emplace(name).second||names.size()>256)return {};std::istringstream fields(line.substr(colon+1));std::array<std::uint64_t,16> counts{};std::string tok;for(auto& n:counts){if(!(fields>>tok))return {};auto value=number(tok);if(!value)return {};n=*value;}if(fields>>tok)return {};if(name=="lo")continue;++h.interfaces;if(!add(h.rxErrors,counts[2])||!add(h.rxDrops,counts[3])||!add(h.txErrors,counts[10])||!add(h.txDrops,counts[11]))return {}; }if(names.empty())return {};return h;}
std::optional<NetworkHealth> collectNetworkHealth(){
#if defined(__linux__)
return parseNetworkHealth(read("/proc/net/dev",65536));
#else
return {};
#endif
}
std::string networkHealthReport(const std::optional<NetworkHealth>& h){std::ostringstream out;out<<"Network interface counters (read-only)\n";if(!h){out<<"Interface counters unavailable or incomplete.\n";return out.str();}out<<"Non-loopback interfaces: "<<h->interfaces<<'\n'<<"Cumulative receive/transmit errors: "<<h->rxErrors<<" / "<<h->txErrors<<'\n'<<"Cumulative receive/transmit drops: "<<h->rxDrops<<" / "<<h->txDrops<<'\n';if(h->rxErrors||h->txErrors||h->rxDrops||h->txDrops)out<<"Review trends and interface-specific evidence; historical counters alone do not establish current faults.\n";out<<"No addresses, interface names or network settings exported.\n";return out.str();}
}
