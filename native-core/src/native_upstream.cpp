// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/native_upstream.hpp"
#include "evidence_file.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <memory>
#include <sstream>
#include <string_view>
#include <cstdint>
// Prefer distribution development headers. Minimal stable C ABI declarations
// when the runtime libraries are installed without the development headers.
// util-linux libblkid/src/blkid.h.in and systemd src/systemd/sd-journal.h.
#if __has_include(<blkid/blkid.h>)
#include <blkid/blkid.h>
#else
extern "C" {
struct blkid_struct_probe;
using blkid_probe=blkid_struct_probe*;
blkid_probe blkid_new_probe();
void blkid_free_probe(blkid_probe);
int blkid_probe_set_device(blkid_probe,int,int64_t,int64_t);
int blkid_probe_enable_superblocks(blkid_probe,int);
int blkid_probe_enable_partitions(blkid_probe,int);
int blkid_probe_set_superblocks_flags(blkid_probe,int);
int blkid_do_safeprobe(blkid_probe);
int blkid_probe_lookup_value(blkid_probe,const char*,const char**,size_t*);
}
constexpr int BLKID_SUBLKS_TYPE=1<<5,BLKID_SUBLKS_USAGE=1<<7,BLKID_SUBLKS_VERSION=1<<8;
#endif
#if __has_include(<systemd/sd-journal.h>)
#include <systemd/sd-journal.h>
#else
extern "C" {
struct sd_journal;
int sd_journal_open(sd_journal**,int);
void sd_journal_close(sd_journal*);
int sd_journal_add_match(sd_journal*,const void*,size_t);
int sd_journal_seek_tail(sd_journal*);
int sd_journal_previous(sd_journal*);
int sd_journal_get_data(sd_journal*,const char*,const void**,size_t*);
int sd_journal_set_data_threshold(sd_journal*,size_t);
}
constexpr int SD_JOURNAL_LOCAL_ONLY=1;
#endif
namespace syspulse::native {
namespace {
TechnologyOperationResult fail(const char* text,int status=3){return {status,std::string(text)+"\n"};}
bool ordinary(){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid();}
std::string token(blkid_probe p,const char* key){const char* value=nullptr;size_t len=0;if(blkid_probe_lookup_value(p,key,&value,&len)||!value||!len||len>129)return {};if(value[len-1]=='\0')--len;std::string s(value,len);if(s.empty()||std::any_of(s.begin(),s.end(),[](unsigned char c){return !((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-'||c=='+');}))return {};return s;}
}
TechnologyOperationResult filesystemSignature(const std::string& path){
 if(!ordinary())return fail("Ordinary account required.",2);
 auto pinned=evidence_file::openPath(path,false);struct stat before{},after{},current{};
 if(pinned.n<0||fstat(pinned.n,&before)||!evidence_file::regular(before)||before.st_nlink!=1||before.st_size<512||static_cast<uint64_t>(before.st_size)>8ULL*1024*1024*1024)return fail("Select a single-link regular image between 512 bytes and 8 GiB; no devices or aliases.",2);
 auto fd=evidence_file::readable(pinned.n,before);if(fd.n<0)return fail("Image changed or unavailable.");
 std::unique_ptr<blkid_struct_probe,decltype(&blkid_free_probe)> pr(blkid_new_probe(),blkid_free_probe);
 if(!pr||blkid_probe_set_device(pr.get(),fd.n,0,before.st_size)||blkid_probe_enable_superblocks(pr.get(),1)||blkid_probe_enable_partitions(pr.get(),1)||blkid_probe_set_superblocks_flags(pr.get(),BLKID_SUBLKS_TYPE|BLKID_SUBLKS_USAGE|BLKID_SUBLKS_VERSION))return fail("libblkid setup failed.");
 const int result=blkid_do_safeprobe(pr.get());
 auto now=evidence_file::openPath(path,false);if(fstat(fd.n,&after)||now.n<0||fstat(now.n,&current)||!evidence_file::same(before,after)||!evidence_file::same(before,current))return fail("Image changed during probe.");
 if(result==-2)return fail("Ambiguous signatures: do not automatically mount or repair.");
 if(result==1)return fail("No recognized signature; filesystem state unknown.");
 if(result)return fail("libblkid probe failed; filesystem state unknown.");
 auto type=token(pr.get(),"TYPE"),usage=token(pr.get(),"USAGE"),version=token(pr.get(),"VERSION"),partition=token(pr.get(),"PTTYPE");
 if(type.empty()&&partition.empty())return fail("Probe returned no supported type evidence.");
 std::ostringstream out;out<<"Native libblkid read-only signature evidence\nImage bytes: "<<before.st_size<<"\nFilesystem signature: "<<(type.empty()?"unknown":type)<<"\nUsage: "<<(usage.empty()?"unknown":usage)<<"\nVersion: "<<(version.empty()?"unknown":version)<<"\nPartition table: "<<(partition.empty()?"unknown":partition)<<"\nSignature only; not filesystem integrity, device identity or authorization. No mount or writes.\n";return {0,out.str()};
}
TechnologyOperationResult journalSummary(){
 if(!ordinary())return fail("Ordinary account required.",2);
 std::ifstream boot("/proc/sys/kernel/random/boot_id");std::string id;boot>>id;if(id.size()!=36)return fail("Current boot identity unavailable.");id.erase(std::remove(id.begin(),id.end(),'-'),id.end());if(id.size()!=32||!std::all_of(id.begin(),id.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');}))return fail("Current boot identity invalid.");
 sd_journal* raw=nullptr;if(sd_journal_open(&raw,SD_JOURNAL_LOCAL_ONLY)<0||!raw)return fail("Local journal inaccessible.");std::unique_ptr<sd_journal,decltype(&sd_journal_close)> journal(raw,sd_journal_close);
 const std::string match="_BOOT_ID="+id;if(sd_journal_set_data_threshold(raw,64)<0||sd_journal_add_match(raw,match.data(),match.size())<0||sd_journal_seek_tail(raw)<0)return fail("Current boot journal query failed.");
 std::array<unsigned,8> counts{};unsigned total=0,unknown=0;const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);bool limited=false;
 for(;total<512;){if(std::chrono::steady_clock::now()>=deadline){limited=true;break;}const auto rc=sd_journal_previous(raw);if(rc<0)return fail("Journal iteration failed; no complete summary.");if(!rc)break;++total;const void* data=nullptr;size_t n=0;if(sd_journal_get_data(raw,"PRIORITY",&data,&n)<0||!data||n!=10){++unknown;continue;}std::string_view s(static_cast<const char*>(data),n);if(s.substr(0,9)!="PRIORITY="||s[9]<'0'||s[9]>'7'){++unknown;continue;}++counts[s[9]-'0'];}
 if(!total)return fail("No visible current-boot journal entries; coverage unknown, not healthy.");
 std::ostringstream out;out<<"Native libsystemd journal summary (current boot; ordinary account visibility)\nEntries sampled: "<<total<<"\nEmergency/alert/critical: "<<counts[0]+counts[1]+counts[2]<<"\nErrors: "<<counts[3]<<"\nWarnings: "<<counts[4]<<"\nNotice/info/debug: "<<counts[5]+counts[6]+counts[7]<<"\nUnknown priority: "<<unknown<<"\nBounded sample: "<<((limited||total==512)?"limit reached":"visible entries exhausted")<<"\nNo message text, identifiers, upload or repair. Not a complete health assessment.\n";return {0,out.str()};
}
}
