// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/knowledge.hpp"
#include <sqlite3.h>
#include <json-c/json.h>
#include <libxml/tree.h>
#include <algorithm>
#include <array>
#include <memory>
#include <sstream>
#include <vector>
namespace syspulse::native {
namespace {
struct Article{const char* id;int check;const char* title;const char* keywords;const char* advice;const char* source;};
constexpr Article seed[]={
{"storage-media",0,"Storage errors and backup readiness","disk smart io ext4 filesystem read only recovery","Preserve data before stressing suspect storage. Review I/O and media health; independently verify backup and offline recovery readiness.","https://docs.kernel.org/admin-guide/RAS/main.html"},
{"storage-capacity",1,"Filesystem capacity and inodes","disk full root capacity free space inode","Measure both blocks and inodes on the affected filesystem. Compare mount identity; review reversible cleanup candidates instead of deleting arbitrary files.","https://manpages.ubuntu.com/"},
{"service-failure",2,"Failed system services","systemd unit failed service journal dependency","Review the exact failed unit and its journal and dependencies. Verify the original symptom after any separately authorized change.","https://www.freedesktop.org/software/systemd/man/latest/systemctl.html"},
{"package-audit",3,"Package consistency and trusted repositories","apt dpkg broken interrupted update lock security package","Identify package-manager activity before recovery. Inspect package consistency and simulate a no-removal plan; preserve APT authentication.","https://wiki.debian.org/SecureApt"},
{"memory-pressure",4,"Memory and CPU pressure","ram memory oom swap cpu psi performance","Compare resource stall measurements with workload and memory pressure. Avoid interpreting cache usage alone as a fault.","https://docs.kernel.org/accounting/psi.html"},
{"thermal",5,"Temperature sensors and thermal evidence","thermal heat cooling temperature sensor fan throttle","Identify the sensor and its documented thresholds. Missing readings do not establish safe temperature; do not disable thermal protection.","https://docs.kernel.org/hwmon/sysfs-interface.html"},
{"graphics-driver",6,"Graphics driver and kernel evidence","graphics gpu drm rendering driver display","Compare device, kernel, driver and renderer evidence with the symptom. Avoid indiscriminate driver replacement.","https://docs.kernel.org/gpu/index.html"},
{"pointer-input",6,"Pointer and button regressions","mouse drag input touchpad click libinput debounce","Compare input devices and reproduce the symptom locally before changing settings or drivers; upstream issue closure does not prove a fix is installed.","https://wayland.freedesktop.org/libinput/doc/latest/reporting-bugs.html"},
{"security-advisory",-1,"Distribution security notices","security cve vulnerability ubuntu mint update patch","Compare the installed package version and distribution release against official security advisories. Do not infer exposure solely from a package name.","https://ubuntu.com/security/notices?release=noble"},
{"backup-restore",0,"Independent backup verification","restic backup restore snapshot integrity encryption recovery","Check backup integrity and verify restoration of representative files to a separate safe destination. A successful backup command alone is insufficient.","https://restic.readthedocs.io/"},
{"filesystem-recovery",0,"Offline filesystem recovery","e2fsck ext4 filesystem fsck mounted recovery","Use the reviewed offline, copy-first recovery workflow; never authorize repair of an active mounted filesystem from reference text.","https://manpages.ubuntu.com/"},
{"package-signature",3,"Authenticated package installation","apt repository signature release metadata trusted key","Use distribution-authenticated metadata and independently verified application release signatures. Never bypass authentication to resolve an installation problem.","https://wiki.debian.org/SecureApt"}
};
using Db=std::unique_ptr<sqlite3,decltype(&sqlite3_close)>;
using Stmt=std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)>;
Db database(){
 sqlite3* raw=nullptr;int rc=sqlite3_open_v2(":memory:",&raw,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_PRIVATECACHE,nullptr);Db db(raw,sqlite3_close);if(rc!=SQLITE_OK)return Db(nullptr,sqlite3_close);
 sqlite3_limit(raw,SQLITE_LIMIT_LENGTH,131072);sqlite3_limit(raw,SQLITE_LIMIT_SQL_LENGTH,4096);
 if(sqlite3_exec(raw,"PRAGMA trusted_schema=OFF; CREATE VIRTUAL TABLE kb USING fts5(id UNINDEXED,check_id UNINDEXED,title,keywords,advice,source UNINDEXED,tokenize='unicode61');",nullptr,nullptr,nullptr)!=SQLITE_OK)return Db(nullptr,sqlite3_close);
 sqlite3_stmt* p=nullptr;rc=sqlite3_prepare_v2(raw,"INSERT INTO kb VALUES(?,?,?,?,?,?)",-1,&p,nullptr);Stmt s(p,sqlite3_finalize);if(rc!=SQLITE_OK)return Db(nullptr,sqlite3_close);
 for(const auto& a:seed){sqlite3_reset(p);sqlite3_clear_bindings(p);sqlite3_bind_text(p,1,a.id,-1,SQLITE_STATIC);sqlite3_bind_int(p,2,a.check);sqlite3_bind_text(p,3,a.title,-1,SQLITE_STATIC);sqlite3_bind_text(p,4,a.keywords,-1,SQLITE_STATIC);sqlite3_bind_text(p,5,a.advice,-1,SQLITE_STATIC);sqlite3_bind_text(p,6,a.source,-1,SQLITE_STATIC);if(sqlite3_step(p)!=SQLITE_DONE)return Db(nullptr,sqlite3_close);}
 return db;
}
struct Row{std::string id,title,advice,source;};
std::string match(std::string_view q){
 if(q.size()>256)return {};
 std::string word,out;unsigned count=0;
 auto flush=[&]{if(word.empty()||count>=12)return;if(!out.empty())out+=" OR ";out+='"';out+=word;out+='"';word.clear();++count;};
 for(unsigned char c:q){if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')){if(word.size()<40)word+=static_cast<char>(c);}else flush();if(count>=12)break;}flush();return out;
}
std::vector<Row> rows(sqlite3* db,std::string_view query,int id,bool& ok){
 ok=false;std::vector<Row> out;auto q=match(query);if(id<0&&query!="*"&&q.empty())return out;
 const char* sql=id>=0?"SELECT id,title,advice,source FROM kb WHERE check_id=? ORDER BY id LIMIT 6":query=="*"?"SELECT id,title,advice,source FROM kb ORDER BY id LIMIT 32":"SELECT id,title,advice,source FROM kb WHERE kb MATCH ? ORDER BY bm25(kb),id LIMIT 8";
 sqlite3_stmt* p=nullptr;int rc=sqlite3_prepare_v2(db,sql,-1,&p,nullptr);Stmt st(p,sqlite3_finalize);if(rc!=SQLITE_OK)return out;
 if(id>=0)sqlite3_bind_int(p,1,id);else if(query!="*")sqlite3_bind_text(p,1,q.c_str(),-1,SQLITE_TRANSIENT);
 while((rc=sqlite3_step(p))==SQLITE_ROW){auto col=[&](int i){const auto* v=sqlite3_column_text(p,i);return v?std::string(reinterpret_cast<const char*>(v)):std::string();};out.push_back({col(0),col(1),col(2),col(3)});}
 ok=rc==SQLITE_DONE;return out;
}
std::string render(const std::vector<Row>& r,std::string_view format){
 if(format=="json"){auto* obj=json_object_new_object();if(!obj)return {};std::unique_ptr<json_object,decltype(&json_object_put)> root(obj,json_object_put);auto* a=json_object_new_array();json_object_object_add(obj,"schema",json_object_new_int(1));json_object_object_add(obj,"definition_version",json_object_new_string("2026.12.07.1"));json_object_object_add(obj,"advisory_only",json_object_new_boolean(true));json_object_object_add(obj,"articles",a);for(const auto& x:r){auto* v=json_object_new_object();json_object_object_add(v,"id",json_object_new_string(x.id.c_str()));json_object_object_add(v,"title",json_object_new_string(x.title.c_str()));json_object_object_add(v,"advice",json_object_new_string(x.advice.c_str()));json_object_object_add(v,"source",json_object_new_string(x.source.c_str()));json_object_array_add(a,v);}return std::string(json_object_to_json_string_ext(obj,JSON_C_TO_STRING_PRETTY))+"\n";}
 if(format=="xml"){std::unique_ptr<xmlDoc,decltype(&xmlFreeDoc)> doc(xmlNewDoc(BAD_CAST "1.0"),xmlFreeDoc);if(!doc)return {};auto* root=xmlNewNode(nullptr,BAD_CAST "knowledge");xmlDocSetRootElement(doc.get(),root);xmlNewProp(root,BAD_CAST "schema",BAD_CAST "1");xmlNewProp(root,BAD_CAST "definition_version",BAD_CAST "2026.12.07.1");xmlNewProp(root,BAD_CAST "advisory_only",BAD_CAST "true");for(const auto& x:r){auto* node=xmlNewChild(root,nullptr,BAD_CAST "article",nullptr);xmlNewProp(node,BAD_CAST "id",BAD_CAST x.id.c_str());xmlNewTextChild(node,nullptr,BAD_CAST "title",BAD_CAST x.title.c_str());xmlNewTextChild(node,nullptr,BAD_CAST "advice",BAD_CAST x.advice.c_str());xmlNewTextChild(node,nullptr,BAD_CAST "source",BAD_CAST x.source.c_str());}xmlChar* mem=nullptr;int len=0;xmlDocDumpFormatMemoryEnc(doc.get(),&mem,&len,"UTF-8",1);std::string out;if(mem&&len>0)out.assign(reinterpret_cast<char*>(mem),static_cast<std::size_t>(len));if(mem)xmlFree(mem);return out;}
 if(format!="text")return {};
 std::ostringstream out;out<<"Knowledge definitions 2026.12.07.1 (bundled reference leads, not live web verification; advisory only)\n";for(const auto& x:r)out<<x.title<<": "<<x.advice<<"\nSource: "<<x.source<<"\n";if(r.empty())out<<"No matching definition; no diagnosis inferred.\n";return out.str();
}
}
std::string knowledgeSearch(std::string_view q,std::string_view format){auto db=database();if(!db)return {};bool ok=false;auto found=rows(db.get(),q,-1,ok);return ok?render(found,format):std::string();}
std::string knowledgeForCheck(unsigned id){if(id>6)return {};auto db=database();if(!db)return {};bool ok=false;auto found=rows(db.get(),{},static_cast<int>(id),ok);if(!ok)return {};std::ostringstream out;for(const auto& x:found)out<<"Reference: "<<x.title<<" — "<<x.source<<"\n";return out.str();}
}
