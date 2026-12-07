// SPDX-License-Identifier: GPL-3.0-or-later
// R137 bounded two-snapshot delta. Never remove the independently recoverable base.
// Fixed 64 KiB blocks of authenticated serialized tree bytes; no chains.
#if defined(__linux__)
namespace {
constexpr std::array<unsigned char,8> deltaMagic{'S','P','D','L','T','0','0','1'};
struct DeltaBuffers {std::array<unsigned char,chunkSize> a{},b{};~DeltaBuffers(){OPENSSL_cleanse(a.data(),a.size());OPENSSL_cleanse(b.data(),b.size());}};
bool deltaTree(int fd){std::array<unsigned char,8> m{};return lseek(fd,0,SEEK_SET)==0&&readAll(fd,m.data(),m.size())&&(m==treeMagic||m==treeMagic2);}
bool deltaBlock(int fd,std::uint64_t off,unsigned char* b,std::size_t n){return lseek(fd,static_cast<off_t>(off),SEEK_SET)==static_cast<off_t>(off)&&readAll(fd,b,n);}
bool deltaHash(const unsigned char* b,std::size_t n,Hash& h){unsigned len=0;return EVP_Digest(b,n,h.data(),&len,EVP_sha256(),nullptr)==1&&len==h.size();}
bool deltaSize(int fd,std::uint64_t& n){struct stat s{};if(fstat(fd,&s)||s.st_size<0||static_cast<std::uint64_t>(s.st_size)>treeCipherCap)return false;n=static_cast<std::uint64_t>(s.st_size);return true;}
bool expandDelta(int base,int delta,int target,const std::string& baseHash,const std::function<bool()>& stop){
    std::uint64_t baseSize=0,total=0;std::array<unsigned char,8> m{};std::array<unsigned char,64> bh{},th{};DeltaBuffers buf;
    if(!deltaSize(base,baseSize)||lseek(delta,0,SEEK_SET)!=0||!readAll(delta,m.data(),m.size())||m!=deltaMagic||!readAll(delta,bh.data(),bh.size())||std::string(bh.begin(),bh.end())!=baseHash||!readAll(delta,th.data(),th.size())||!number(delta,total,true)||total<9||total>treeCipherCap)return false;
    const std::string expected(th.begin(),th.end());if(!validHash(expected))return false;
    for(std::uint64_t pos=0;pos<total;){if(stop&&stop())return false;const auto n=static_cast<std::size_t>(std::min<std::uint64_t>(chunkSize,total-pos));unsigned char kind=0;if(!readAll(delta,&kind,1))return false;
        if(kind==0){if(!readAll(delta,buf.a.data(),n))return false;}
        else if(kind==1){std::uint64_t off=0;if(!number(delta,off,true)||off%chunkSize||off>baseSize||n>baseSize-off||!deltaBlock(base,off,buf.a.data(),n))return false;}
        else return false;
        if(!writeAll(target,buf.a.data(),n))return false;
        pos+=n;
    }
    return atEnd(delta)&&digestFile(target,total,stop)==expected&&deltaTree(target);
}
bool encodeDelta(int base,int target,int delta,const std::string& baseHash,const std::function<bool()>& stop,std::uint64_t& reused){
    std::uint64_t bs=0,ts=0;DeltaBuffers buf;std::map<Hash,std::uint64_t> index;
    if(!deltaTree(base)||!deltaTree(target)||!deltaSize(base,bs)||!deltaSize(target,ts))return false;
    const auto targetHash=digestFile(target,ts,stop);if(!validHash(targetHash)||!validHash(baseHash))return false;
    if(!writeAll(delta,deltaMagic.data(),deltaMagic.size())||!writeAll(delta,reinterpret_cast<const unsigned char*>(baseHash.data()),baseHash.size())||!writeAll(delta,reinterpret_cast<const unsigned char*>(targetHash.data()),targetHash.size())||!number(delta,ts))return false;
    for(std::uint64_t off=0;off<bs;off+=chunkSize){if(stop&&stop())return false;const auto n=static_cast<std::size_t>(std::min<std::uint64_t>(chunkSize,bs-off));Hash h{};if(!deltaBlock(base,off,buf.a.data(),n)||!deltaHash(buf.a.data(),n,h))return false;index.emplace(h,off);}
    for(std::uint64_t off=0;off<ts;off+=chunkSize){if(stop&&stop())return false;const auto n=static_cast<std::size_t>(std::min<std::uint64_t>(chunkSize,ts-off));Hash h{};if(!deltaBlock(target,off,buf.a.data(),n)||!deltaHash(buf.a.data(),n,h))return false;const auto it=index.find(h);bool equal=false;
        if(it!=index.end()&&n<=bs-it->second){if(!deltaBlock(base,it->second,buf.b.data(),n))return false;equal=CRYPTO_memcmp(buf.a.data(),buf.b.data(),n)==0;}
        const unsigned char kind=equal?1:0;if(!writeAll(delta,&kind,1))return false;
        if(equal){if(!number(delta,it->second))return false;reused+=n;}else if(!writeAll(delta,buf.a.data(),n))return false;
    }
    return true;
}
}
#endif
int runCloudDelta(bool create,const std::string& base,const std::string& other,const std::string& key,const std::string& dest,std::istream& in,std::ostream& out,const std::function<bool()>& stop){
#if defined(__linux__)
    auto refuse=[&]{out<<"Delta operation refused; no verified publication claimed. Keep the full base archive.\n";return 4;};
    if(!ordinary()||(stop&&stop()))return refuse();
    auto bp=parent(base),op=parent(other),kp=parent(key),dp=parent(dest);if(!bp||!op||!kp||!dp||!privateDir(kp->dir.n)||!privateDir(dp->dir.n)||!absent(*dp))return refuse();
    struct stat bs{},os{},ks{};Key secret;auto bf=input(*bp,bs,treeCipherCap+44),of=input(*op,os,treeCipherCap+44),kf=input(*kp,ks,32);
    if(bf.n<0||of.n<0||kf.n<0||ks.st_size!=32||(ks.st_mode&0777)!=0600||!readAll(kf.n,secret.bytes.data(),32)||!atEnd(kf.n))return refuse();
    if((bs.st_dev==ks.st_dev&&bs.st_ino==ks.st_ino)||(os.st_dev==ks.st_dev&&os.st_ino==ks.st_ino))return refuse();
    out<<(create?"Create encrypted delta from two full snapshots. Keep the original full base; delta is NOT standalone. Type CREATE DELTA\n":"Restore using the exact full base and encrypted delta to a NEW private directory. Type RESTORE DELTA\n")<<std::flush;std::string answer;if(!std::getline(in,answer)||answer!=(create?"CREATE DELTA":"RESTORE DELTA")||(stop&&stop()))return 2;
    auto anon=[&]{return Fd(openat(dp->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));};
    auto plainBase=anon(),plainOther=anon(),work=anon();if(plainBase.n<0||plainOther.n<0||work.n<0)return refuse();
    Hash h{},check{};const auto baseHash=digestFile(bf.n,static_cast<std::uint64_t>(bs.st_size),stop);
    if(!validHash(baseHash)||!crypt(bf.n,plainBase.n,secret,static_cast<std::uint64_t>(bs.st_size),false,h,stop)||!deltaTree(plainBase.n)||!crypt(of.n,plainOther.n,secret,static_cast<std::uint64_t>(os.st_size),false,h,stop))return refuse();
    auto unchanged=[&]{return stable(bf.n,*bp,bs)&&stable(of.n,*op,os)&&stable(kf.n,*kp,ks)&&!(stop&&stop());};
    TreeState baseTree{plainBase.n,0,0,0,{},stop,ks,{}};if(!unpackTree(baseTree,-1))return refuse();
    if(create){TreeState targetTree{plainOther.n,0,0,0,{},stop,ks,{}};if(!unpackTree(targetTree,-1))return refuse();
        std::uint64_t reused=0,n=0,ts=0;if(!encodeDelta(plainBase.n,plainOther.n,work.n,baseHash,stop,reused)||!deltaSize(work.n,n)||!deltaSize(plainOther.n,ts))return refuse();
        auto reconstructed=anon();if(reconstructed.n<0||!expandDelta(plainBase.n,work.n,reconstructed.n,baseHash,stop)||digestFile(reconstructed.n,ts,stop)!=digestFile(plainOther.n,ts,stop))return refuse();
        auto enc=staging(*dp);if(enc.n<0||!crypt(work.n,enc.n,secret,n,true,h,stop)||!crypt(enc.n,-1,secret,n+44,false,check,stop)||CRYPTO_memcmp(h.data(),check.data(),h.size())||!unchanged()||!publish(*dp,enc.n))return refuse();
        out<<"Verified encrypted delta: "<<reused<<" serialized bytes reused; "<<n+44<<" encrypted bytes. Retain exact base and key separately.\n";return 0;
    }
    if(!expandDelta(plainBase.n,plainOther.n,work.n,baseHash,stop))return refuse();
    TreeStage stage(*dp);TreeState tree{work.n,bs.st_dev,0,0,{},stop,ks,{}};
    if(!stage.make()||!unpackTree(tree,stage.fd.n)||!unchanged()||!stage.publishTree())return refuse();
    out<<"Authenticated delta directory restored: "<<tree.entries<<" entries, "<<tree.total<<" logical bytes.\n";return 0;
#else
    (void)create;(void)base;(void)other;(void)key;(void)dest;(void)in;(void)stop;out<<"Delta recovery unavailable on this OS.\n";return 4;
#endif
}
