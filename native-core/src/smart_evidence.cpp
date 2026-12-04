// SPDX-License-Identifier: GPL-3.0-or-later
// Native adaptation of tools/syspulse_smart_evidence.py.
#include "syspulse/native/smart_evidence.hpp"
#include <json-c/json.h>
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <vector>
namespace syspulse::native {
namespace {
using Object=std::unique_ptr<json_object,decltype(&json_object_put)>;
constexpr auto unknown="{\"status\":\"partial\",\"health\":\"unknown\"}";
bool white(char c){return c==' '||c=='\t'||c=='\r'||c=='\n';}
Object parse(std::string_view input){std::unique_ptr<json_tokener,decltype(&json_tokener_free)> t(json_tokener_new_ex(32),json_tokener_free);if(!t)return Object(nullptr,json_object_put);json_tokener_set_flags(t.get(),JSON_TOKENER_STRICT|JSON_TOKENER_VALIDATE_UTF8);Object o(json_tokener_parse_ex(t.get(),input.data(),static_cast<int>(input.size())),json_object_put);if(json_tokener_get_error(t.get())!=json_tokener_success)return Object(nullptr,json_object_put);for(auto c:input.substr(json_tokener_get_parse_end(t.get())))if(!white(c))return Object(nullptr,json_object_put);return o;}
// json-c normally replaces duplicate keys and saturates oversized integer tokens.
// Independently reject ambiguity after its strict syntax check, including escaped
// equivalent keys. Inspect integer token spelling before accepting parsed values.
bool unambiguous(std::string_view s){struct Scope{bool object;std::set<std::string> keys;};std::vector<Scope> scopes;for(std::size_t i=0;i<s.size();){char c=s[i];if(white(c)||c==','||c==':'){++i;continue;}if(c=='{'||c=='['){if(scopes.size()>=32)return false;scopes.push_back({c=='{',{}});++i;continue;}if(c=='}'||c==']'){if(scopes.empty()||scopes.back().object!=(c=='}'))return false;scopes.pop_back();++i;continue;}if(c=='"'){auto start=i++;bool closed=false;while(i<s.size()){if(s[i]=='\\'){i+=2;continue;}if(s[i++]=='"'){closed=true;break;}}if(!closed)return false;auto j=i;while(j<s.size()&&white(s[j]))++j;if(j<s.size()&&s[j]==':'){if(scopes.empty()||!scopes.back().object)return false;auto key=parse(s.substr(start,i-start));if(!key||!json_object_is_type(key.get(),json_type_string))return false;std::string k(json_object_get_string(key.get()),static_cast<std::size_t>(json_object_get_string_len(key.get())));if(k.find('\0')!=k.npos||!scopes.back().keys.insert(k).second)return false;}continue;}
        const auto start=i;while(i<s.size()&&!white(s[i])&&s[i]!=','&&s[i]!=']'&&s[i]!='}')++i;if(i==start)return false;auto tok=s.substr(start,i-start);if(tok=="true"||tok=="false"||tok=="null")continue;if(tok.front()=='-')tok.remove_prefix(1);if(tok.empty()||tok.front()<'0'||tok.front()>'9')return false;if(tok.find_first_of(".eE")==tok.npos){std::uint64_t n{};auto r=std::from_chars(tok.data(),tok.data()+tok.size(),n);if(r.ec!=std::errc{}||r.ptr!=tok.data()+tok.size())return false;}}
    return scopes.empty();}
json_object* field(json_object* o,const char* key){json_object* v=nullptr;return o&&json_object_is_type(o,json_type_object)&&json_object_object_get_ex(o,key,&v)?v:nullptr;}
bool present(json_object* o,const char* key){json_object* v=nullptr;return o&&json_object_is_type(o,json_type_object)&&json_object_object_get_ex(o,key,&v);}
std::optional<std::uint64_t> integer(json_object* o){if(!o||!json_object_is_type(o,json_type_int))return {};std::string_view s(json_object_get_string(o));std::uint64_t n{};auto r=std::from_chars(s.data(),s.data()+s.size(),n);if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size())return {};return n;}
}
std::string smartEvidenceJson(std::string_view input,unsigned exitCode,bool bounded){if(bounded)return "{\"status\":\"bounded\",\"health\":\"unknown\"}";if(exitCode>255||input.empty()||input.size()>131072||input.find('\0')!=input.npos)return unknown;auto root=parse(input);if(!root||!json_object_is_type(root.get(),json_type_object)||!unambiguous(input))return unknown;auto* r=root.get();auto rc=integer(field(field(r,"smartctl"),"exit_status"));if(!rc||*rc>255)return unknown;bool malformed=*rc!=exitCode;std::optional<bool> passed;auto* health=field(field(r,"smart_status"),"passed");if(health&&json_object_is_type(health,json_type_boolean))passed=json_object_get_boolean(health)!=0;else if(present(r,"smart_status"))malformed=true;
    std::optional<std::uint64_t> critical,media,reallocated,pending,uncorrectable;auto* nv=field(r,"nvme_smart_health_information_log");if(present(r,"nvme_smart_health_information_log")&&(!nv||!json_object_is_type(nv,json_type_object)))malformed=true;
    if(present(nv,"critical_warning")){critical=integer(field(nv,"critical_warning"));if(!critical||*critical>255){malformed=true;critical.reset();}}
    if(present(nv,"media_errors")){media=integer(field(nv,"media_errors"));if(!media)malformed=true;}
    auto* ata=field(r,"ata_smart_attributes");auto* table=field(ata,"table");if(present(r,"ata_smart_attributes")){if(!ata||!json_object_is_type(ata,json_type_object)||!table||!json_object_is_type(table,json_type_array)||json_object_array_length(table)>256)malformed=true;}
    if(table&&json_object_is_type(table,json_type_array)){auto n=std::min<std::size_t>(256,json_object_array_length(table));for(std::size_t i=0;i<n;++i){auto* item=json_object_array_get_idx(table,i);auto id=integer(field(item,"id"));if(!id){malformed=true;continue;}auto* target=*id==5?&reallocated:*id==197?&pending:*id==198?&uncorrectable:nullptr;if(!target)continue;auto v=integer(field(field(item,"raw"),"value"));if(!v){malformed=true;continue;}if(*target)malformed=true;*target=std::max(v.value(),target->value_or(0));}}
    const bool risk=passed==false||(*rc&0x18)||critical.value_or(0)||pending.value_or(0)||uncorrectable.value_or(0);const bool caution=(*rc&0xe0)||media.value_or(0)||reallocated.value_or(0);const bool partial=malformed||(*rc&7)||!passed;std::ostringstream out;out<<"{\"status\":\""<<(partial?"partial":"ok")<<"\",\"health\":\""<<(risk?"critical":caution?"warning":passed==true&&!partial?"passed":"unknown")<<'"';auto add=[&](const char* key,const std::optional<std::uint64_t>& value){if(value)out<<",\""<<key<<"\":"<<*value;};add("pending_sectors",pending);add("uncorrectable_sectors",uncorrectable);add("reallocated_sectors",reallocated);add("media_errors",media);add("nvme_critical_warning",critical);out<<'}';return out.str();}
}
