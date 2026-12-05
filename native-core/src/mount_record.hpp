// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native::mount_record {
// Strict subset of Linux mountinfo. Unrepresentable control-character paths
// deliberately make the snapshot incomplete; do not guess a recovery target.
inline bool number(std::string_view s,unsigned& n){
    if(s.empty()||(s.size()>1&&s.front()=='0'))return false;
    const auto r=std::from_chars(s.data(),s.data()+s.size(),n);
    return r.ec==std::errc{}&&r.ptr==s.data()+s.size();
}
inline bool clean(std::string_view s){return !s.empty()&&std::all_of(s.begin(),s.end(),[](unsigned char c){return c>32&&c!=127;});}
inline bool type(std::string_view s){return !s.empty()&&s.size()<=128&&std::all_of(s.begin(),s.end(),[](unsigned char c){return (c>='0'&&c<='9')||(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='-'||c=='_'||c=='.';});}
inline std::optional<std::string> path(std::string_view s){
    if(!clean(s)||s.front()!='/')return {};
    std::string out;out.reserve(s.size());
    for(std::size_t i=0;i<s.size();++i){
        if(s[i]!='\\'){out+=s[i];continue;}
        if(i+3>=s.size())return {};
        const auto esc=s.substr(i+1,3);
        if(esc=="040")out+=' ';else if(esc=="134")out+='\\';else return {};
        i+=3;
    }
    return out;
}
inline std::optional<bool> readOnly(std::string_view s){
    unsigned ro=0,rw=0;
    while(true){const auto p=s.find(',');const auto item=s.substr(0,p);
        if(!clean(item))return {};
        if(item=="ro")++ro;else if(item=="rw")++rw;
        if(p==s.npos)break;
        s.remove_prefix(p+1);
    }
    if(ro+rw!=1)return {};
    return ro==1;
}
struct Record {unsigned id{},major{},minor{};std::string target;std::string_view device,fs,source;bool readOnly{},superReadOnly{};};
inline std::optional<Record> parse(std::string_view line){
    if(line.empty()||line.size()>8192)return {};
    std::vector<std::string_view> f;f.reserve(16);
    while(true){const auto p=line.find(' ');const auto field=line.substr(0,p);
        if(!clean(field))return {};
        f.push_back(field);
        if(p==line.npos)break;
        line.remove_prefix(p+1);
    }
    if(f.size()<10)return {};
    const auto sep=std::find(f.begin()+6,f.end(),"-");
    if(f.end()-sep!=4)return {};
    Record r;unsigned parent{};const auto colon=f[2].find(':');
    if(!number(f[0],r.id)||!r.id||!number(f[1],parent)||colon==f[2].npos||
       !number(f[2].substr(0,colon),r.major)||!number(f[2].substr(colon+1),r.minor))return {};
    const auto root=path(f[3]);auto target=path(f[4]);
    const auto mount=readOnly(f[5]),super=readOnly(*(sep+3));
    if(!root||!target||!mount||!super||!type(*(sep+1)))return {};
    r.target=std::move(*target);r.device=f[2];r.fs=*(sep+1);r.source=*(sep+2);
    r.superReadOnly=*super;r.readOnly=*mount||*super;
    return r;
}
}
