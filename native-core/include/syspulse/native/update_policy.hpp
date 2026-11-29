// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <optional>
#include <string_view>
#include <openssl/sha.h>
namespace syspulse::native {
// Only the existing owner Alpha key is provisioned. Never trust a network key.
inline constexpr std::string_view alphaKeyDigest="1d16b08d5bf50ba03cd8f294a94ef7f5259f9c5f4795a39134e9fde4b5968dc6";
inline bool alphaKeyMatches(std::string_view bytes){
    if(bytes.empty()||bytes.size()>65536)return false;
    std::array<unsigned char,SHA256_DIGEST_LENGTH> digest{};
    if(!SHA256(reinterpret_cast<const unsigned char*>(bytes.data()),bytes.size(),digest.data()))return false;
    constexpr char hex[]="0123456789abcdef";
    for(std::size_t i=0;i<digest.size();++i)if(alphaKeyDigest[2*i]!=hex[digest[i]>>4]||alphaKeyDigest[2*i+1]!=hex[digest[i]&15])return false;
    return true;
}
struct AlphaVersion { std::array<unsigned,4> parts{}; unsigned render{}; };
// Deliberately narrower than dpkg: canonical alpha versions only. Preview,
// epoch, unknown suffix, beta, stable and historical local repacks are refused.
inline std::optional<AlphaVersion> parseAlphaVersion(std::string_view value){
    if(value.empty()||value.size()>40)return {};
    AlphaVersion v;std::size_t p=0;
    for(std::size_t i=0;i<v.parts.size();++i){
        const auto start=p;unsigned n=0;
        while(p<value.size()&&value[p]>='0'&&value[p]<='9'){
            if(p-start==6)return {};
            n=n*10+static_cast<unsigned>(value[p++]-'0');
        }
        if(p==start||(p-start>1&&value[start]=='0'))return {};
        v.parts[i]=n;
        if(i<2){if(p==value.size()||value[p++]!='.')return {};}
        else if(i==2){if(value.substr(p,6)!="~alpha")return {};p+=6;}
    }
    if(p!=value.size()){
        if(value.substr(p,7)!="~render")return {};
        p+=7;const auto start=p;
        while(p<value.size()&&value[p]>='0'&&value[p]<='9'){
            if(p-start==6)return {};
            v.render=v.render*10+static_cast<unsigned>(value[p++]-'0');
        }
        if(p==start||value[start]=='0'||p!=value.size())return {};
    }
    return v;
}
enum class UpdateEligibility { WrongIdentity, UnsupportedVersion, NotNewer, EligibleForSignatureReview };
// Eligibility is NOT authentication or authorization to install. APT must
// independently verify signed metadata, package bytes and reviewed transaction.
inline UpdateEligibility alphaUpdateEligibility(std::string_view package,std::string_view architecture,std::string_view current,std::string_view candidate){
    if(package!="syspulse"||architecture!="amd64")return UpdateEligibility::WrongIdentity;
    const auto old=parseAlphaVersion(current),next=parseAlphaVersion(candidate);
    if(!old||!next)return UpdateEligibility::UnsupportedVersion;
    // A tilde suffix sorts before the unsuffixed version in dpkg.
    const bool newer=old->parts<next->parts||(old->parts==next->parts&&old->render!=0&&(next->render==0||old->render<next->render));
    return newer?UpdateEligibility::EligibleForSignatureReview:UpdateEligibility::NotNewer;
}
}
