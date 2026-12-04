// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/initramfs_recovery.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
using namespace syspulse::native;
namespace fs=std::filesystem;
int main(int argc,char** argv){
 if(argc==2){std::error_code ec;auto size=fs::file_size(argv[1],ec);if(ec||!size||size>64*1024*1024)return 2;std::ifstream f(argv[1],std::ios::binary);std::string bytes(static_cast<std::size_t>(size),'\0');if(!f.read(bytes.data(),static_cast<std::streamsize>(bytes.size())))return 2;const bool ok=validX64EfiApplication(bytes);std::cout<<(ok?"EFI structural admission passed":"EFI structural admission refused")<<'\n';return ok?0:1;}
 if(argc!=1)return 2;
 unsigned n=0;auto check=[&](bool ok){++n;if(!ok){std::cerr<<"GRUB rescue assertion "<<n<<" failed\n";std::exit(1);}};
 const std::string a="11111111-2222-3333-4444-555555555555",b="aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee",r="6.8.0-test";
 auto x=grubRescueConfig(r,a,a,"root-boot");check(x.has_value());check(x->find("set default=0\nset timeout=10\n")!=x->npos);check(x->find("/boot/SysPulse-rescue-6.8.0-test/vmlinuz-6.8.0-test root=UUID="+a+" ro\n")!=x->npos);
 auto y=grubRescueConfig(r,a,b,"separate-boot");check(y.has_value());check(y->find("linux /SysPulse-rescue-6.8.0-test/vmlinuz-6.8.0-test root=UUID="+b+" ro\n")!=y->npos);check(y->find("--set=root "+a+"\n")!=y->npos);
 check(!grubRescueConfig(r,a,b,"root-boot"));check(!grubRescueConfig(r,a,a,"separate-boot"));check(!grubRescueConfig(r,a,a,"auto"));
 for(const std::string bad:{"", "0", "00000000-0000-0000-0000-000000000000", "11111111-2222-3333-4444-55555555555g", "11111111-2222-3333-4444-555555555555;", "11111111-2222-3333-4444-55555555555\n", "AAAAAAAA-BBBB-CCCC-DDDD-EEEEEEEEEEEE"}){check(!grubRescueConfig(r,bad,a,"separate-boot"));check(!grubRescueConfig(r,a,bad,"separate-boot"));}
 for(const std::string bad:{"", "../6.8", "6.8;halt", "6.8\nreboot", "6.8'", "6.8$foo", "6.8/xx", "6..8"})check(!grubRescueConfig(bad,a,a,"root-boot"));
 std::string h(2048,'\0');h[0x1fe]=0x55;h[0x1ff]=static_cast<char>(0xaa);h.replace(0x202,4,"HdrS");h[0x206]=0x0b;h[0x207]=2;h[0x20e]=0x00;h[0x20f]=0x02;h.replace(0x400,r.size()+5,r+" test");check(validX86KernelHeader(h,r));check(!validX86KernelHeader(h,"6.8.0"));check(!validX86KernelHeader(h,"6.8.0-other"));check(!validX86KernelHeader(h.substr(0,512),r));
 auto bad=h;bad[0x1fe]=0;check(!validX86KernelHeader(bad,r));bad=h;bad[0x202]='X';check(!validX86KernelHeader(bad,r));bad=h;bad[0x207]=1;check(!validX86KernelHeader(bad,r));bad=h;bad[0x20f]=0x7f;check(!validX86KernelHeader(bad,r));bad=h;bad[0x20e]=0;bad[0x20f]=0;check(!validX86KernelHeader(bad,r));bad=h;bad.replace(0x400,512,512,'x');check(!validX86KernelHeader(bad,r));
 // Minimal PE32+ EFI application envelope with one backed executable section.
 std::string e(1024,'\0');auto put=[&](std::string& z,std::size_t off,unsigned val,unsigned len){for(unsigned j=0;j<len;j++)z[off+j]=static_cast<char>((val>>(8*j))&255);};
 e.replace(0,2,"MZ");put(e,0x3c,0x80,4);e.replace(0x80,4,std::string("PE\0\0",4));put(e,0x84,0x8664,2);put(e,0x86,1,2);put(e,0x94,112,2);put(e,0x96,2,2);
 constexpr unsigned opt=0x98,sec=opt+112;put(e,opt,0x20b,2);put(e,opt+16,4096,4);put(e,opt+56,8192,4);put(e,opt+60,512,4);put(e,opt+68,10,2);put(e,sec+8,512,4);put(e,sec+12,4096,4);put(e,sec+16,512,4);put(e,sec+20,512,4);put(e,sec+36,0x60000020,4);
 check(validX64EfiApplication(e));
 for(auto off:{0u,0x3cu,0x80u,0x84u,0x86u,0x94u,0x96u,opt,opt+17,opt+57,opt+61,opt+68,sec+13,sec+17,sec+21,sec+39}){auto z=e;z[off]=0;check(!validX64EfiApplication(z));}
 for(auto size:{0u,63u,511u,512u,1023u})check(!validX64EfiApplication(e.substr(0,size)));
 for(auto off:{0x3cu,opt+16,opt+60,sec+8,sec+12,sec+16,sec+20}){auto z=e;put(z,off,0xffffffff,4);check(!validX64EfiApplication(z));}
 auto overlap=e;put(overlap,0x86,2,2);overlap.replace(sec+40,40,e.substr(sec,40));check(!validX64EfiApplication(overlap));
 char tmp[]="/tmp/sp63-grub-XXXXXX";check(mkdtemp(tmp)!=nullptr);struct Clean{fs::path p;~Clean(){std::error_code e;fs::remove_all(p,e);}}clean{tmp};auto w=clean.p/"SysPulse-boot-recovery-test";fs::create_directory(w);chmod(w.c_str(),0700);const std::string hash="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
 auto run=[&](const std::string& workspace,const std::string& k,const std::string& i,const std::string& consent){std::istringstream in(consent);std::ostringstream out;return buildGrubRescueBundle(r,workspace,a,a,"root-boot",k,i,in,out);};
 check(run(w,hash,hash,"BUILD GRUB RESCUE\n")==2);std::ofstream(w/("vmlinuz-"+r))<<"abc";std::ofstream(w/("initrd.img-"+r))<<"abc";
 check(run(w,hash,hash,"CANCEL\n")==2);check(run(w,hash,hash,"BUILD GRUB RESCUE\r\n")==2);check(run(w,std::string(64,'0'),hash,"BUILD GRUB RESCUE\n")==2);check(run(w,hash,std::string(64,'0'),"BUILD GRUB RESCUE\n")==2);
 check(run(w,hash,hash,"BUILD GRUB RESCUE\n")==2);check(!fs::exists(w/("SysPulse-rescue-"+r)));check(std::distance(fs::directory_iterator(w),fs::directory_iterator{})==2);
 chmod(w.c_str(),0755);check(run(w,hash,hash,"BUILD GRUB RESCUE\n")==2);chmod(w.c_str(),0700);auto link=clean.p/"SysPulse-boot-recovery-link";fs::create_directory_symlink(w,link);check(run(link,hash,hash,"BUILD GRUB RESCUE\n")==2);
 auto dest=w/("SysPulse-rescue-"+r);fs::create_directory(dest);std::ofstream(dest/"sentinel")<<"keep";check(run(w,hash,hash,"BUILD GRUB RESCUE\n")==2&&fs::exists(dest/"sentinel"));fs::remove_all(dest);
 auto orig=w/("vmlinuz-"+r);fs::create_hard_link(orig,w/"alias");check(run(w,hash,hash,"BUILD GRUB RESCUE\n")==2);fs::remove(w/"alias");fs::rename(orig,w/"saved");fs::create_symlink(w/"saved",orig);check(run(w,hash,hash,"BUILD GRUB RESCUE\n")==2);check(!fs::exists(dest));
 std::cout<<n<<" GRUB rescue checks passed (synthetic negative paths, no boot qualification).\n";
}
