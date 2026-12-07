// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/cleanerml_review.hpp"
#include <algorithm>
#include <set>
#include <sstream>
#if defined(__linux__)
#include "evidence_file.hpp"
#include <pwd.h>
#include <limits>
#include <openssl/sha.h>
#include <chrono>
#endif
#ifdef SYSPULSE_CLEANERML_XML
#include <libxml/parser.h>
#include <libxml/tree.h>
#include <memory>
#endif
namespace syspulse::native {
bool cleanerRuleReviewAvailable() noexcept {
#ifdef SYSPULSE_CLEANERML_XML
 return true;
#else
 return false;
#endif
}
#ifdef SYSPULSE_CLEANERML_XML
namespace {
bool named(const xmlNode* n,const char* name){return n&&n->type==XML_ELEMENT_NODE&&!n->ns&&!n->nsDef&&xmlStrEqual(n->name,BAD_CAST name);}
bool blank(const xmlNode* n){return n&&n->type==XML_TEXT_NODE&&xmlIsBlankNode(const_cast<xmlNode*>(n));}
std::optional<std::string> prop(const xmlNode* n,const char* name){
 // No entity expansion through xmlGetProp; accept only a literal text attribute.
 for(auto* a=n->properties;a;a=a->next)if(!a->ns&&xmlStrEqual(a->name,BAD_CAST name)){
  const auto* c=a->children;if(!c||c->next||c->type!=XML_TEXT_NODE||!c->content)return {};
  return std::string(reinterpret_cast<const char*>(c->content));
 }return {};
}
bool attrs(const xmlNode* n,std::initializer_list<const char*> expected){
 std::size_t count=0;for(auto* a=n->properties;a;a=a->next){if(a->ns||std::none_of(expected.begin(),expected.end(),[&](const char* x){return xmlStrEqual(a->name,BAD_CAST x);}))return false;++count;}return count==expected.size();
}
bool idOk(std::string_view s){return !s.empty()&&s.size()<=64&&std::all_of(s.begin(),s.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-';});}
bool metadata(const xmlNode* n){if(!attrs(n,{}))return false;std::size_t bytes=0;for(auto* c=n->children;c;c=c->next){if(c->type!=XML_TEXT_NODE||!c->content)return false;bytes+=xmlStrlen(c->content);if(bytes>4096)return false;}return bytes>0;}
bool cachePath(std::string_view p){constexpr std::string_view prefix="$HOME/.cache/";if(p.rfind(prefix,0)!=0||p.size()>512)return false;p.remove_prefix(prefix.size());unsigned components=0;while(!p.empty()){auto slash=p.find('/');const auto part=p.substr(0,slash);if(part.empty()||part.size()>128||part=="."||part==".."||part.front()=='.'||!std::all_of(part.begin(),part.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'||c==' ';}))return false;++components;if(slash==p.npos)return components>=2;if(slash+1==p.size())return false;p.remove_prefix(slash+1);}return false;}
}
#endif
std::optional<CleanerRuleReview> reviewCleanerRule(std::string_view bytes){
#ifdef SYSPULSE_CLEANERML_XML
 // UTF-8 only. Reject all markup declarations, including DTD/entity definitions,
 // comments and CDATA, before parsing; this is a strict admission subset.
 if(bytes.empty()||bytes.size()>65536||bytes.find('\0')!=bytes.npos||bytes.find("<!")!=bytes.npos)return {};
 const auto pi=bytes.find("<?");if(pi!=bytes.npos&&(pi!=0||bytes.rfind("<?xml ",0)!=0||bytes.find("<?",2)!=bytes.npos))return {};
 std::unique_ptr<xmlDoc,decltype(&xmlFreeDoc)> doc(xmlReadMemory(bytes.data(),static_cast<int>(bytes.size()),nullptr,"UTF-8",XML_PARSE_NONET|XML_PARSE_NOERROR|XML_PARSE_NOWARNING|XML_PARSE_COMPACT),xmlFreeDoc);
 if(!doc||doc->intSubset||doc->extSubset)return {};
 auto* root=xmlDocGetRootElement(doc.get());if(!named(root,"cleaner")||!attrs(root,{"id"}))return {};
 auto id=prop(root,"id");if(!id||!idOk(*id))return {};
 for(auto* c=doc->children;c;c=c->next)if(c!=root&&!blank(c))return {};
 CleanerRuleReview result{*id,{}};std::set<std::string> options,paths;unsigned nodes=0;std::set<std::string> rootMetadata;
 for(auto* c=root->children;c;c=c->next){if(blank(c))continue;if(++nodes>256)return {};
  if(named(c,"label")||named(c,"description")){if(!metadata(c)||!rootMetadata.insert(reinterpret_cast<const char*>(c->name)).second)return {};continue;}
  if(!named(c,"option")||!attrs(c,{"id"}))return {};
  auto opt=prop(c,"id");if(!opt||!idOk(*opt)||!options.insert(*opt).second||options.size()>32)return {};
  bool action=false;std::set<std::string> optionMetadata;
  for(auto* a=c->children;a;a=a->next){if(blank(a))continue;if(++nodes>256)return {};
   if(named(a,"label")||named(a,"description")){if(!metadata(a)||!optionMetadata.insert(reinterpret_cast<const char*>(a->name)).second)return {};continue;}
   if(!named(a,"action")||!attrs(a,{"command","search","path"}))return {};
   for(auto* t=a->children;t;t=t->next)if(!blank(t))return {};
   auto cmd=prop(a,"command"),search=prop(a,"search"),path=prop(a,"path");
   if(!cmd||*cmd!="delete"||!search||*search!="file"||!path||!cachePath(*path)||!paths.insert(*path).second||paths.size()>128)return {};
   result.paths.push_back(*path);action=true;
  }if(!action)return {};
 }
 if(result.paths.empty())return {};
 return result;
#else
 (void)bytes;return {};
#endif
}
std::string cleanerRuleReviewReport(const CleanerRuleReview& r){std::ostringstream out;out<<"CleanerML limited rule review: "<<r.id<<"\nDeclared exact cache-file selectors: "<<r.paths.size()<<"\n";for(const auto& p:r.paths)out<<p<<"\n";out<<"Rule syntax and restricted selector scope only. No path expansion, directory enumeration, deletion or cleanup authorization. License, provenance, file ownership and recoverability must be independently reviewed before use.\n";return out.str();}
std::optional<std::string> cleanerAccountHome(){
#if defined(__linux__)
 if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return {};
 std::array<char,32768> buf{};struct passwd user{},*result=nullptr;
 if(getpwuid_r(getuid(),&user,buf.data(),buf.size(),&result)||!result||!user.pw_dir)return {};
 std::string home(user.pw_dir);if(!evidence_file::cleanPath(home))return {};return home;
#else
 return {};
#endif
}
std::optional<std::string> cleanerRulePreview(std::string_view xml,const std::string& home,bool fingerprints){
#if defined(__linux__)
 if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return {};
 auto rule=reviewCleanerRule(xml);if(!rule)return {};
 auto root=evidence_file::openPath(home,true);struct stat rootStat{};
 if(root.n<0||fstat(root.n,&rootStat)||rootStat.st_uid!=getuid()||(rootStat.st_mode&0022))return {};
 auto cacheRoot=evidence_file::openPath(home+"/.cache",true);struct stat cacheStat{};
 if(cacheRoot.n<0||fstat(cacheRoot.n,&cacheStat)||cacheStat.st_uid!=getuid()||(cacheStat.st_mode&0022))return {};
 std::ostringstream out;out<<(fingerprints?"CleanerML exact-file digest review: ":"CleanerML exact-file preview: ")<<rule->id<<"\n";
 constexpr std::uint64_t perFile=16ull*1024*1024,totalBudget=64ull*1024*1024;std::uint64_t readBytes=0;const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(12);
 std::uint64_t total=0;unsigned eligible=0,excluded=0;
 for(const auto& selector:rule->paths){
  const std::string path=home+selector.substr(5);auto fd=evidence_file::openPath(path,false);struct stat st{},after{},currentRoot{};
  auto current=evidence_file::openPath(home,true);
  if(current.n<0||fstat(current.n,&currentRoot)||!evidence_file::same(rootStat,currentRoot))return {};
  auto currentCache=evidence_file::openPath(home+"/.cache",true);struct stat cs{};if(currentCache.n<0||fstat(currentCache.n,&cs)||!evidence_file::same(cacheStat,cs))return {};
  if(fd.n<0||fstat(fd.n,&st)||!evidence_file::regular(st)||st.st_uid!=getuid()||st.st_nlink!=1||st.st_dev!=cacheStat.st_dev||st.st_mode&0022||static_cast<std::uint64_t>(st.st_size)>std::numeric_limits<std::uint64_t>::max()-total){++excluded;out<<"Excluded or unavailable: "<<selector<<"\n";continue;}
  auto verify=evidence_file::openPath(path,false);
  if(verify.n<0||fstat(verify.n,&after)||!evidence_file::same(st,after)){++excluded;out<<"Changed or unavailable: "<<selector<<"\n";continue;}
  if(fingerprints){
   const auto size=static_cast<std::uint64_t>(st.st_size);
   // Apply admission is stricter than metadata preview; pin the parent too.
   auto parent=evidence_file::openPath(path.substr(0,path.rfind('/')),true);struct stat ps{};
   if(parent.n<0||fstat(parent.n,&ps)||ps.st_uid!=getuid()||(ps.st_mode&0022)||ps.st_dev!=cacheStat.st_dev||size>perFile||size>totalBudget-readBytes||std::chrono::steady_clock::now()>deadline){++excluded;out<<"Excluded from digest review: "<<selector<<"\n";continue;}
   readBytes+=size;auto bytes=evidence_file::readStable(path,perFile);auto recheck=evidence_file::openPath(path,false);struct stat checked{};
   if(!bytes||bytes->size()!=size||recheck.n<0||fstat(recheck.n,&checked)||!evidence_file::same(st,checked)){++excluded;out<<"Changed or unavailable: "<<selector<<"\n";continue;}
   std::array<unsigned char,SHA256_DIGEST_LENGTH> hash{};if(!SHA256(reinterpret_cast<const unsigned char*>(bytes->data()),bytes->size(),hash.data()))return {};
   std::string hex;for(auto b:hash){hex+="0123456789abcdef"[b>>4];hex+="0123456789abcdef"[b&15];}
   out<<"Reviewed selector: "<<selector<<"\nSHA256: "<<hex<<"\nLogical bytes: "<<size<<"\n";
  }else out<<"Observed regular file: "<<selector<<" | logical bytes: "<<st.st_size<<"\n";
  ++eligible;total+=static_cast<std::uint64_t>(st.st_size);
 }
 out<<"Observed files: "<<eligible<<"\nExcluded or unavailable: "<<excluded<<"\nLogical bytes: "<<total<<"\n";
 out<<(fingerprints?"Read-only exact-file hashes for separate reviewed quarantine. No file contents exported; no changes made. Revalidate before apply. Limits: 16 MiB/file, 64 MiB total.\n":"Read-only point-in-time metadata; not reclaimable-space proof or deletion authorization. No file contents read, no changes made.\n");return out.str();
#else
 (void)xml;(void)home;(void)fingerprints;return {};
#endif
}
}
