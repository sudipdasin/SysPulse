// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/ext_summary_recovery.hpp"
#include <cstring>
#include <algorithm>
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#ifdef SYSPULSE_EXT_SUMMARY
#include <ext2fs/ext2fs.h>
#endif
namespace syspulse::native {
namespace {
#ifdef SYSPULSE_EXT_SUMMARY
constexpr std::uint64_t maxImage=4ULL*1024*1024*1024;
bool identity(int fd,struct stat& s){return !fstat(fd,&s)&&S_ISREG(s.st_mode)&&s.st_nlink==1&&s.st_size>=2048&&static_cast<std::uint64_t>(s.st_size)<=maxImage;}
bool same(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_size==b.st_size&&a.st_ctim.tv_sec==b.st_ctim.tv_sec&&a.st_ctim.tv_nsec==b.st_ctim.tv_nsec&&a.st_mtim.tv_sec==b.st_mtim.tv_sec&&a.st_mtim.tv_nsec==b.st_mtim.tv_nsec;}
struct Handle { ext2_filsys fs{}; ~Handle(){if(fs)ext2fs_free(fs);} };
#endif
}
ExtSummaryPlan inspectExtSummary(int fd){
    ExtSummaryPlan p;
#ifndef SYSPULSE_EXT_SUMMARY
    (void)fd;p.state=ExtSummaryState::unavailable;p.detail="EXT metadata library unavailable";return p;
#else
    auto refuse=[&](const char* why){p.detail=why;return p;};
    struct stat start{},end{};
    const std::uint16_t endian=1;
    if(*reinterpret_cast<const unsigned char*>(&endian)!=1||!identity(fd,start))return refuse("unsupported image identity, size or byte order");
    if(pread(fd,p.before.data(),p.before.size(),1024)!=static_cast<ssize_t>(p.before.size()))return refuse("primary superblock unreadable");
    static_assert(sizeof(ext2_super_block)==1024,"Unexpected EXT superblock layout");
    ext2_super_block raw{};std::memcpy(&raw,p.before.data(),sizeof raw);
    if(raw.s_magic!=EXT2_SUPER_MAGIC||!ext2fs_has_feature_metadata_csum(&raw)||raw.s_state!=EXT2_VALID_FS||raw.s_error_count||raw.s_last_orphan||raw.s_journal_dev||std::any_of(std::begin(raw.s_journal_uuid),std::end(raw.s_journal_uuid),[](unsigned char c){return c!=0;})||ext2fs_has_feature_journal_needs_recovery(&raw)||ext2fs_has_feature_bigalloc(&raw)||ext2fs_has_feature_mmp(&raw)||ext2fs_has_feature_readonly(&raw)||ext2fs_has_feature_orphan_present(&raw)||raw.s_log_block_size>2||raw.s_inodes_count>2000000||!raw.s_inodes_count)return refuse("requires clean-marked, checksummed, fully initialized supported EXT metadata; no journal replay or known filesystem errors");
    const auto rawTotal=ext2fs_blocks_count(&raw);
    const auto blockSize=1024ULL<<raw.s_log_block_size;
    if(!raw.s_blocks_per_group||raw.s_blocks_per_group>blockSize*8||!raw.s_inodes_per_group||raw.s_inodes_per_group>blockSize*8||rawTotal<=raw.s_first_data_block||rawTotal>4194304||rawTotal>static_cast<std::uint64_t>(start.st_size)/blockSize||(rawTotal-raw.s_first_data_block+raw.s_blocks_per_group-1)/raw.s_blocks_per_group>4096)return refuse("unsupported raw filesystem geometry");
    // No force, ignored checksums, journal replay or writable library handle.
    Handle h;const auto path="/proc/self/fd/"+std::to_string(fd);
    if(ext2fs_open(path.c_str(),EXT2_FLAG_64BITS,0,0,unix_io_manager,&h.fs))return refuse("EXT metadata open/checksum failed");
    auto fs=h.fs;
    if(!ext2fs_superblock_csum_verify(fs,&raw)||!ext2fs_verify_csum_type(fs,&raw)||ext2fs_check_desc(fs))return refuse("superblock or descriptor validation failed");
    const auto total=ext2fs_blocks_count(&raw);
    if(total==0||total>static_cast<std::uint64_t>(start.st_size)/fs->blocksize||total>4194304||!fs->group_desc_count||fs->group_desc_count>4096||!raw.s_inodes_per_group||raw.s_inodes_per_group>fs->blocksize*8||raw.s_blocks_per_group>fs->blocksize*8)return refuse("invalid or out-of-scope filesystem geometry");
    for(dgrp_t g=0;g<fs->group_desc_count;++g)if(!ext2fs_group_desc_csum_verify(fs,g)||ext2fs_bg_flags_test(fs,g,EXT2_BG_BLOCK_UNINIT)||ext2fs_bg_flags_test(fs,g,EXT2_BG_INODE_UNINIT))return refuse("group checksum failure or uninitialized bitmap");
    if(ext2fs_read_bitmaps(fs)||(fs->flags&(EXT2_FLAG_BBITMAP_TAIL_PROBLEM|EXT2_FLAG_IBITMAP_TAIL_PROBLEM)))return refuse("allocation bitmap read/checksum/tail validation failed");
    for(dgrp_t g=0;g<fs->group_desc_count;++g){
        const auto first=ext2fs_group_first_block2(fs,g),last=ext2fs_group_last_block2(fs,g);
        if(first>last||last>=total)return refuse("group block geometry invalid");
        std::uint64_t freeBlocks=0,freeInodes=0;
        for(auto b=first;b<=last;++b)if(!ext2fs_test_block_bitmap2(fs->block_map,b))++freeBlocks;
        const auto firstInode=std::uint64_t(g)*raw.s_inodes_per_group+1;
        if(firstInode>raw.s_inodes_count)return refuse("group inode geometry invalid");
        const auto lastInode=std::min<std::uint64_t>(firstInode+raw.s_inodes_per_group-1,raw.s_inodes_count);
        for(auto i=firstInode;i<=lastInode;++i)if(!ext2fs_test_inode_bitmap2(fs->inode_map,static_cast<ext2_ino_t>(i)))++freeInodes;
        if(freeBlocks!=ext2fs_bg_free_blocks_count(fs,g)||freeInodes!=ext2fs_bg_free_inodes_count(fs,g))return refuse("group free counts do not match allocation bitmaps; full checker required");
        p.newBlocks+=freeBlocks;p.newInodes+=freeInodes;
    }
    if(!identity(fd,end)||!same(start,end))return refuse("image changed during inspection");
    p.oldBlocks=ext2fs_free_blocks_count(&raw);p.oldInodes=raw.s_free_inodes_count;
    p.state=(p.oldBlocks==p.newBlocks&&p.oldInodes==p.newInodes)?ExtSummaryState::consistent:ExtSummaryState::mismatch;
    if(p.state==ExtSummaryState::consistent){p.after=p.before;p.detail="primary summary agrees with checksummed descriptors and bitmaps; not a full filesystem check";return p;}
    ext2fs_free_blocks_count_set(&raw,p.newBlocks);raw.s_free_inodes_count=static_cast<__u32>(p.newInodes);
    if(ext2fs_superblock_csum_set(fs,&raw)){p.state=ExtSummaryState::unsupported;return refuse("cannot calculate updated superblock checksum");}
    std::memcpy(p.after.data(),&raw,sizeof raw);
    p.detail="primary free-block/inode summary mismatch only within inspected metadata; full checker still required";return p;
#endif
}
bool repairExtSummaryCopy(int fd,const ExtSummaryPlan& reviewed){
#ifndef SYSPULSE_EXT_SUMMARY
    (void)fd;(void)reviewed;return false;
#else
    struct stat s{};const int flags=fcntl(fd,F_GETFL);
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||!identity(fd,s)||s.st_uid!=getuid()||(s.st_mode&0777)!=0600||flags<0||(flags&O_ACCMODE)!=O_RDWR||(flags&O_APPEND)||reviewed.state!=ExtSummaryState::mismatch)return false;
    if(flock(fd,LOCK_EX|LOCK_NB))return false;
    struct Unlock {int fd;~Unlock(){(void)flock(fd,LOCK_UN);}} unlock{fd};
    const auto now=inspectExtSummary(fd);
    std::array<unsigned char,1024> current{};
    if(now.state!=ExtSummaryState::mismatch||now.before!=reviewed.before||now.after!=reviewed.after||pread(fd,current.data(),current.size(),1024)!=static_cast<ssize_t>(current.size())||current!=reviewed.before)return false;
    // Exactly one primary superblock write. No backup-superblock rewrite, no
    // allocation changes, no clean-state changes; caller preserves both copies.
    if(pwrite(fd,now.after.data(),now.after.size(),1024)!=static_cast<ssize_t>(now.after.size())||fsync(fd))return false;
    const auto post=inspectExtSummary(fd);
    return post.state==ExtSummaryState::consistent&&post.before==now.after;
#endif
}
}
