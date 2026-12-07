// SPDX-License-Identifier: GPL-3.0-or-later
// Port of the original SysPulse offline_filesystem.hpp contract; native JSON parser.
#include "syspulse/native/offline_storage.hpp"
#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <regex>
#include <sstream>
#include <charconv>
#include <cstdint>
#if defined(__linux__)
#include <sys/sysmacros.h>
#endif
#include <json-c/json.h>
namespace syspulse::native {
namespace {
bool match(const std::string& s,const char* expression){return s.size()<=256&&std::regex_match(s,std::regex(expression));}
std::string lower(std::string s){for(char& c:s)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));return s;}
std::string trim(std::string s){auto a=s.find_first_not_of(" \t\r\n");if(a==s.npos)return {};return s.substr(a,s.find_last_not_of(" \t\r\n")-a+1);}
json_object* get(json_object* obj,const char* key){json_object* p=nullptr;return json_object_object_get_ex(obj,key,&p)?p:nullptr;}
std::string field(json_object* obj,const char* key){auto* p=get(obj,key);if(!p||json_object_get_type(p)!=json_type_string)return {};auto n=json_object_get_string_len(p);if(n>256)return {};std::string s(json_object_get_string(p),static_cast<std::size_t>(n));return s.find('\0')==s.npos?s:std::string{};}
std::string bytesField(json_object* obj){auto* value=get(obj,"size");if(value&&json_object_is_type(value,json_type_int)&&json_object_get_int64(value)>0)return std::to_string(json_object_get_uint64(value));return field(obj,"size");}
bool uuid(const std::string& s){return match(s,"[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}");}
}
bool offlinePath(const std::string& p){return match(p,"/dev/[A-Za-z0-9][A-Za-z0-9._+-]{0,100}");}
bool offlineObject(const std::string& p){return match(p,"/org/freedesktop/UDisks2/block_devices/[A-Za-z0-9_]{1,160}");}
std::optional<std::vector<OfflineDevice>> offlineDevices(const std::string& data){
    if(data.empty()||data.size()>65536||data.find('\0')!=data.npos)return {};
    std::unique_ptr<json_tokener,decltype(&json_tokener_free)> tok(json_tokener_new_ex(16),json_tokener_free);if(!tok)return {};
    json_tokener_set_flags(tok.get(),JSON_TOKENER_STRICT|JSON_TOKENER_VALIDATE_UTF8);
    std::unique_ptr<json_object,decltype(&json_object_put)> root(json_tokener_parse_ex(tok.get(),data.data(),static_cast<int>(data.size())),json_object_put);
    if(!root||json_tokener_get_error(tok.get())!=json_tokener_success||json_tokener_get_parse_end(tok.get())!=data.size()||json_object_get_type(root.get())!=json_type_object)return {};
    auto* rows=get(root.get(),"blockdevices");if(!rows||json_object_get_type(rows)!=json_type_array||json_object_array_length(rows)>1024)return {};
    std::map<std::string,unsigned> ids,paths,devnos;std::vector<OfflineDevice> result;
    for(std::size_t i=0;i<json_object_array_length(rows);++i){auto* r=json_object_array_get_idx(rows,i);if(!r||json_object_get_type(r)!=json_type_object)return {};
        auto name=field(r,"path"),id=lower(field(r,"uuid")),fs=field(r,"fstype"),number=field(r,"maj:min"),kind=field(r,"type"),size=bytesField(r);
        if(offlinePath(name))++paths[name];
        if(uuid(id))++ids[id];
        if(match(number,"[0-9]{1,10}:[0-9]{1,10}"))++devnos[number];
        auto* ro=get(r,"ro");auto* mounts=get(r,"mountpoints");
        if(!offlinePath(name)||!uuid(id)||(fs!="ext2"&&fs!="ext3"&&fs!="ext4")||!match(number,"[0-9]{1,10}:[0-9]{1,10}")||(kind!="part"&&kind!="disk"&&kind!="loop")||!match(size,"[0-9]+([.,][0-9]+)?[BKMGTPE]?"))continue;
        if(!ro||json_object_get_type(ro)!=json_type_boolean||json_object_get_boolean(ro)||!mounts||json_object_get_type(mounts)!=json_type_array)continue;
        bool mounted=false;for(std::size_t j=0;j<json_object_array_length(mounts);++j)if(json_object_array_get_idx(mounts,j)!=nullptr)mounted=true;
        if(!mounted)result.push_back({name,id,fs,number,size});
    }
    result.erase(std::remove_if(result.begin(),result.end(),[&](const auto& d){return paths[d.path]!=1||ids[d.uuid]!=1||devnos[d.majorMinor]!=1;}),result.end());
    return result;
}
std::optional<std::string> offlineObjectInfo(const std::string& info,const OfflineDevice& d){
    if(info.empty()||info.size()>65536||info.find('\0')!=info.npos)return {};
    std::istringstream in(info);std::string line;if(!std::getline(in,line))return {};auto object=trim(line);if(!object.empty()&&object.back()==':')object.pop_back();if(!offlineObject(object))return {};
    std::string path,uuidValue,type;bool block=false;
    while(std::getline(in,line)){if(line.size()>4096)return {};line=trim(line);if(line.rfind("org.freedesktop.UDisks2.",0)==0){block=line=="org.freedesktop.UDisks2.Block:";continue;}if(!block)continue;
        auto set=[&](const char* key,std::string& value){std::string k(key);if(line.rfind(k,0)!=0)return true;if(!value.empty())return false;value=trim(line.substr(k.size()));return !value.empty();};
        if(!set("Device:",path)||!set("IdUUID:",uuidValue)||!set("IdType:",type))return {};
    }
    if(path!=d.path||lower(uuidValue)!=d.uuid||type!=d.type)return {};
    return object;
}
// Cross-check the reviewed lsblk record against a freshly typed D-Bus response.
// No text fallback: all identity fields and the unmounted/writable state must agree.
std::optional<std::string> offlineStructuredObject(const std::string& input,const OfflineDevice& selected){
#if defined(__linux__)
 if(input.empty()||input.size()>65536||input.find('\0')!=input.npos||!offlinePath(selected.path)||!uuid(selected.uuid)||(selected.type!="ext2"&&selected.type!="ext3"&&selected.type!="ext4"))return {};
 std::uint64_t wantedBytes{};const auto parsed=std::from_chars(selected.size.data(),selected.size.data()+selected.size.size(),wantedBytes);
 if(!wantedBytes||parsed.ec!=std::errc{}||parsed.ptr!=selected.size.data()+selected.size.size()||selected.size!=std::to_string(wantedBytes))return {};
 std::unique_ptr<json_tokener,decltype(&json_tokener_free)> tok(json_tokener_new_ex(32),json_tokener_free);if(!tok)return {};
 json_tokener_set_flags(tok.get(),JSON_TOKENER_STRICT|JSON_TOKENER_VALIDATE_UTF8);
 std::unique_ptr<json_object,decltype(&json_object_put)> root(json_tokener_parse_ex(tok.get(),input.data(),static_cast<int>(input.size())),json_object_put);
 if(!root||json_tokener_get_error(tok.get())!=json_tokener_success||input.find_first_not_of(" \t\r\n",json_tokener_get_parse_end(tok.get()))!=std::string::npos||!json_object_is_type(root.get(),json_type_object)||field(root.get(),"type")!="a{oa{sa{sv}}}")return {};
 auto* data=get(root.get(),"data");if(!data||!json_object_is_type(data,json_type_array)||json_object_array_length(data)!=1)return {};
 auto* objects=json_object_array_get_idx(data,0);if(!objects||!json_object_is_type(objects,json_type_object)||json_object_object_length(objects)>512)return {};
 auto typed=[](json_object* block,const char* key,const char* signature)->json_object*{if(!block||!json_object_is_type(block,json_type_object))return nullptr;auto* v=get(block,key);if(!v||!json_object_is_type(v,json_type_object)||field(v,"type")!=signature)return nullptr;return get(v,"data");};
 auto str=[](json_object* v)->std::optional<std::string>{if(!v||!json_object_is_type(v,json_type_string)||json_object_get_string_len(v)>256)return {};std::string s(json_object_get_string(v),static_cast<std::size_t>(json_object_get_string_len(v)));if(s.find('\0')!=s.npos||std::any_of(s.begin(),s.end(),[](unsigned char c){return c<32||c==127;}))return {};return s;};
 auto number=[](json_object* v)->std::optional<std::uint64_t>{if(!v||!json_object_is_type(v,json_type_int)||json_object_get_int64(v)<0)return {};return json_object_get_uint64(v);};
 auto pathOf=[&](json_object* a)->std::optional<std::string>{if(!a||!json_object_is_type(a,json_type_array))return {};const auto n=json_object_array_length(a);if(n<2||n>257)return {};std::string path;for(std::size_t i=0;i<n;++i){const auto v=number(json_object_array_get_idx(a,i));if(!v||*v>255||(i+1==n?*v!=0:(*v<32||*v==127)))return {};if(i+1<n)path+=static_cast<char>(*v);}return offlinePath(path)?std::optional<std::string>(path):std::nullopt;};
 unsigned samePath=0,sameUuid=0,sameDev=0;std::optional<std::string> result;
 json_object_object_foreach(objects,path,interfaces){
  if(!interfaces||!json_object_is_type(interfaces,json_type_object))return {};
  auto* block=get(interfaces,"org.freedesktop.UDisks2.Block");if(!block)continue;
  if(!offlineObject(path))return {};
  auto device=pathOf(typed(block,"Device","ay"));auto id=str(typed(block,"IdUUID","s"));auto dev=number(typed(block,"DeviceNumber","t"));
  if(!device||!id||!dev)return {};
  const auto numberString=std::to_string(major(static_cast<dev_t>(*dev)))+":"+std::to_string(minor(static_cast<dev_t>(*dev)));
  const bool p=*device==selected.path,u=lower(*id)==lower(selected.uuid),d=numberString==selected.majorMinor;
  samePath+=p;sameUuid+=u;sameDev+=d;
  if(!p||!u||!d)continue;
  auto bytes=number(typed(block,"Size","t"));auto fs=str(typed(block,"IdType","s"));auto usage=str(typed(block,"IdUsage","s"));auto* ro=typed(block,"ReadOnly","b");
  auto* filesystem=get(interfaces,"org.freedesktop.UDisks2.Filesystem");auto* mounts=typed(filesystem,"MountPoints","aay");
  if(!bytes||*bytes!=wantedBytes||!fs||*fs!=selected.type||!usage||*usage!="filesystem"||!ro||!json_object_is_type(ro,json_type_boolean)||json_object_get_boolean(ro)||!mounts||!json_object_is_type(mounts,json_type_array)||json_object_array_length(mounts)!=0)return {};
  if(result)return {};
  result=path;
 }
 return samePath==1&&sameUuid==1&&sameDev==1?result:std::nullopt;
#else
 (void)input;(void)selected;return {};
#endif
}
int offlineReply(const std::string& s){const auto v=trim(s);return v=="(true,)"?1:v=="(false,)"?0:-1;}
}
