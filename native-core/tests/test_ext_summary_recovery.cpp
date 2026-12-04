// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/ext_summary_recovery.hpp"
#include <algorithm>
#include <iterator>
#include <ext2fs/ext2fs.h>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>
#include <fcntl.h>
#include <unistd.h>
namespace syspulse::native {bool storageFixtureCompareSummary(int,int,std::uint64_t,const ExtSummaryPlan&);}
using namespace syspulse::native;
namespace fs=std::filesystem;
namespace {
unsigned checks=0;
void check(bool b,const char* label){++checks;if(!b){std::cerr<<"FAIL "<<checks<<": "<<label<<'\n';std::exit(1);}}
std::vector<char> bytes(const fs::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
void makeImage(const std::string& path){
    int fd=open(path.c_str(),O_CREAT|O_EXCL|O_RDWR,0600);check(fd>=0&&ftruncate(fd,32*1024*1024)==0,"create image");close(fd);
    ext2_super_block sb{};sb.s_blocks_count=32768;sb.s_inodes_count=4096;sb.s_rev_level=EXT2_DYNAMIC_REV;sb.s_inode_size=256;sb.s_first_ino=11;sb.s_feature_ro_compat=EXT4_FEATURE_RO_COMPAT_METADATA_CSUM;sb.s_feature_incompat=EXT3_FEATURE_INCOMPAT_EXTENTS|EXT2_FEATURE_INCOMPAT_FILETYPE;sb.s_state=EXT2_VALID_FS;
    ext2_filsys f=nullptr;check(!ext2fs_initialize(path.c_str(),EXT2_FLAG_RW|EXT2_FLAG_64BITS,&sb,unix_io_manager,&f),"initialize real EXT image");check(!ext2fs_allocate_tables(f),"allocate real tables");
    f->super->s_state=EXT2_VALID_FS;f->super->s_checksum_type=1;for(int i=0;i<16;++i)f->super->s_uuid[i]=static_cast<unsigned char>(i+1);ext2fs_init_csum_seed(f);
    for(unsigned i=1;i<11;++i)if(i!=EXT2_ROOT_INO)ext2fs_inode_alloc_stats2(f,i,1,0);
    check(!ext2fs_mkdir(f,EXT2_ROOT_INO,EXT2_ROOT_INO,nullptr),"create root directory");
    for(dgrp_t g=0;g<f->group_desc_count;++g){ext2fs_bg_flags_clear(f,g,EXT2_BG_INODE_UNINIT|EXT2_BG_BLOCK_UNINIT);ext2fs_group_desc_csum_set(f,g);}
    check(!ext2fs_calculate_summary_stats(f,0),"calculate fixture counts");
    for(dgrp_t g=0;g<f->group_desc_count;++g){ext2fs_bg_flags_clear(f,g,EXT2_BG_INODE_UNINIT|EXT2_BG_BLOCK_UNINIT);ext2fs_group_desc_csum_set(f,g);}
    ext2fs_mark_ib_dirty(f);ext2fs_mark_bb_dirty(f);ext2fs_mark_super_dirty(f);check(!ext2fs_close_free(&f),"write fixture metadata");
}
void corrupt(const std::string& path,int fd,bool badChecksum=false){ext2_filsys f=nullptr;check(!ext2fs_open(path.c_str(),EXT2_FLAG_64BITS,0,0,unix_io_manager,&f),"open fixture for fault injection");ext2_super_block sb=*f->super;ext2fs_free_blocks_count_set(&sb,1);sb.s_free_inodes_count=2;if(!badChecksum)check(!ext2fs_superblock_csum_set(f,&sb),"recalculate injected summary checksum");ext2fs_free(f);check(pwrite(fd,&sb,sizeof sb,1024)==sizeof sb&&!fsync(fd),"write deliberate primary summary fault");}
}
int main(){
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()){std::cout<<"SKIP: ordinary account required\n";return 77;}
    char name[]="/tmp/sp66-ext-XXXXXX";check(mkdtemp(name)!=nullptr,"private workspace");struct Clean{fs::path p;~Clean(){std::error_code e;fs::remove_all(p,e);}}clean{name};
    auto original=clean.p/"original.img",preserved=clean.p/"preserved.img",work=clean.p/"work.img";
    makeImage(original.string());int fd=open(original.c_str(),O_RDWR|O_CLOEXEC);check(fd>=0,"open original fixture");auto good=inspectExtSummary(fd);check(good.state==ExtSummaryState::consistent,"consistent real metadata");check(!repairExtSummaryCopy(fd,good),"no mutation of consistent image");
    corrupt(original.string(),fd);close(fd);auto originalBytes=bytes(original);check(fs::copy_file(original,preserved)&&fs::copy_file(original,work),"preserve independent fixture copies");
    fd=open(work.c_str(),O_RDWR|O_CLOEXEC);check(fd>=0,"open working copy");auto plan=inspectExtSummary(fd);check(plan.state==ExtSummaryState::mismatch&&plan.oldBlocks==1&&plan.oldInodes==2&&plan.newBlocks==good.oldBlocks&&plan.newInodes==good.oldInodes,"detect actual allocation summary mismatch");
    auto stale=plan;stale.before[0]^=1;check(!repairExtSummaryCopy(fd,stale)&&bytes(work)==originalBytes,"reject stale authorization");int ro=open(work.c_str(),O_RDONLY);check(ro>=0&&!repairExtSummaryCopy(ro,plan),"reject readonly fd");close(ro);
    check(!link(work.c_str(),(clean.p/"alias").c_str()),"make hardlink fixture");check(!repairExtSummaryCopy(fd,plan),"reject linked work image");check(!unlink((clean.p/"alias").c_str()),"remove fixture alias");
    check(repairExtSummaryCopy(fd,plan),"actual primary summary correction");auto post=inspectExtSummary(fd);check(post.state==ExtSummaryState::consistent&&post.oldBlocks==good.oldBlocks&&post.oldInodes==good.oldInodes,"independent reopened metadata verification");check(!repairExtSummaryCopy(fd,plan),"reject replay");close(fd);
    auto after=bytes(work);check(after.size()==originalBytes.size(),"unchanged image length");check(std::equal(after.begin(),after.begin()+1024,originalBytes.begin())&&std::equal(after.begin()+2048,after.end(),originalBytes.begin()+2048),"only primary superblock bytes changed");check(bytes(original)==originalBytes&&bytes(preserved)==originalBytes,"original and preserved image bytes unchanged");
    int backupFd=open(preserved.c_str(),O_RDONLY),workFd=open(work.c_str(),O_RDWR);check(backupFd>=0&&workFd>=0,"open candidate for whole-image verification");check(storageFixtureCompareSummary(backupFd,workFd,originalBytes.size(),plan),"production exact whole-image candidate verification");check(pwrite(workFd,"X",1,4096)==1,"inject unrelated working-image write");check(!storageFixtureCompareSummary(backupFd,workFd,originalBytes.size(),plan),"reject unrelated byte mutation");check(pwrite(workFd,after.data()+4096,1,4096)==1,"restore fixture byte");check(storageFixtureCompareSummary(backupFd,workFd,originalBytes.size(),plan),"reverify exact candidate");close(backupFd);close(workFd);
    auto bad=clean.p/"bad.img";check(fs::copy_file(work,bad),"create checksum fault fixture");fd=open(bad.c_str(),O_RDWR);check(fd>=0,"open checksum fixture");corrupt(bad.string(),fd,true);check(inspectExtSummary(fd).state==ExtSummaryState::unsupported,"reject damaged checksum");close(fd);
    auto bitmap=clean.p/"bitmap.img";check(fs::copy_file(work,bitmap),"create bitmap fault fixture");ext2_filsys f=nullptr;check(!ext2fs_open(bitmap.c_str(),EXT2_FLAG_64BITS,0,0,unix_io_manager,&f),"locate bitmap");auto off=ext2fs_block_bitmap_loc(f,0)*f->blocksize;ext2fs_free(f);fd=open(bitmap.c_str(),O_RDWR);unsigned char b{};check(fd>=0&&pread(fd,&b,1,off)==1,"read bitmap fault byte");b^=0x80;check(pwrite(fd,&b,1,off)==1&&!fsync(fd),"inject bitmap checksum corruption");check(inspectExtSummary(fd).state==ExtSummaryState::unsupported,"reject damaged bitmap");close(fd);
    std::cout<<checks<<" real EXT metadata recovery checks passed; full e2fsck qualification remains REQUIRED.\n";
}
