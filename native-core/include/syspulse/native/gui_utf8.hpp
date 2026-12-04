// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native {
struct Utf8Scalar { std::uint32_t value; std::size_t bytes; };
inline Utf8Scalar utf8Scalar(std::string_view s) {
    if(s.empty())return {0,0};
    const auto b=static_cast<unsigned char>(s[0]);
    if(b<0x80)return {b,1};
    const std::size_t n=b>=0xc2&&b<=0xdf?2:b>=0xe0&&b<=0xef?3:b>=0xf0&&b<=0xf4?4:0;
    if(!n||s.size()<n)return {0,0};
    std::uint32_t cp=b&((1u<<(7-n))-1);
    for(std::size_t i=1;i<n;++i){const auto c=static_cast<unsigned char>(s[i]);if((c&0xc0)!=0x80)return {0,0};cp=(cp<<6)|(c&63);}
    if((n==2&&cp<0x80)||(n==3&&cp<0x800)||(n==4&&cp<0x10000)||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff))return {0,0};
    return {cp,n};
}
// Reject controls, directional overrides/isolates, invisible format controls and noncharacters.
// Joiners are intentionally refused in editable paths; never normalize filesystem bytes.
inline bool visibleScalar(std::uint32_t c){return c>=32&&!(c>=0x7f&&c<=0x9f)&&c!=0xad&&c!=0x61c&&c!=0x180e&&!(c>=0x200b&&c<=0x200f)&&!(c>=0x2028&&c<=0x202e)&&!(c>=0x2060&&c<=0x206f)&&c!=0xfeff&&!(c>=0xfdd0&&c<=0xfdef)&&(c&0xffff)<0xfffe&&!(c>=0xfff9&&c<=0xfffb)&&!(c>=0xe0000&&c<=0xe007f);}
inline bool visibleUtf8(std::string_view s){while(!s.empty()){auto p=utf8Scalar(s);if(!p.bytes||!visibleScalar(p.value))return false;s.remove_prefix(p.bytes);}return true;}
inline std::string displayUtf8(std::string_view s){std::string out;out.reserve(s.size());while(!s.empty()){auto p=utf8Scalar(s);if(p.bytes&&visibleScalar(p.value))out.append(s.substr(0,p.bytes));else out+='?';s.remove_prefix(p.bytes?p.bytes:1);}return out;}
// Exact reversible byte representation for reviewed file paths (including backslashes).
inline std::string escapedPath(std::string_view s){std::string out;const char* hex="0123456789ABCDEF";for(unsigned char b:s){if(b>=32&&b<127&&b!='\\')out+=static_cast<char>(b);else if(b=='\\')out+="\\\\";else{out+="\\x";out+=hex[b>>4];out+=hex[b&15];}}return out;}
inline bool appendGuiUtf8(std::string& dst,std::string_view input,std::size_t limit){if(input.empty()||dst.size()>limit||input.size()>limit-dst.size()||!visibleUtf8(input))return false;dst.append(input);return true;}
inline void popGuiUtf8(std::string& s){if(s.empty())return;auto p=s.size()-1;while(p&&((static_cast<unsigned char>(s[p])&0xc0)==0x80))--p;s.erase(p);}
inline std::vector<std::size_t> utf8Boundaries(std::string_view s){std::vector<std::size_t> out{0};for(std::size_t i=0;i<s.size();){auto p=utf8Scalar(s.substr(i));i+=p.bytes?p.bytes:1;out.push_back(i);}return out;}
}
