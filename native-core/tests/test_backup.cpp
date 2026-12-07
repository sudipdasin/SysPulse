// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/backup.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unistd.h>
#include <sys/stat.h>
using namespace syspulse::native;
namespace fs=std::filesystem;
int main(){char dir[]="/tmp/syspulse-copy-test-XXXXXX";if(!mkdtemp(dir))return 1;struct Cleanup{fs::path p;~Cleanup(){std::error_code e;fs::remove_all(p,e);}} cleanup{dir};auto s=cleanup.p/"source",d=cleanup.p/"backup",r=cleanup.p/"restored";std::ofstream(s)<<"abc";BackupReview review;
 if(getuid()==0){if(review.prepare(s,d)||review.apply().published)return 2;std::cout<<"Root refusal passed; ordinary-user action tests require non-root.\n";return 0;}
 if(review.prepare("relative",d)||review.prepare(s,s)||review.apply().published)return 3;
 if(!review.prepare(s,d))return 4;
 review.cancel();if(review.apply().published||fs::exists(d))return 5;
 if(!review.prepare(s,d))return 6;
 std::ofstream(s,std::ios::app)<<"x";if(review.apply().published||fs::exists(d))return 7;
 std::ofstream(s)<<"abc";if(!review.prepare(s,d))return 8;
 std::ofstream(d)<<"existing";if(review.apply().published)return 9;fs::remove(d);
 if(!review.prepare(s,d))return 10;
 auto out=review.apply();if(!out.published||!out.durable||out.bytes!=3||out.sha256!="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")return 11;
 if(review.apply().published||review.prepare(s,d))return 12;
 if(!review.prepare(d,r)||!review.apply().published)return 13;
 std::ifstream restored(r);std::string data;restored>>data;if(data!="abc"||!fs::exists(s))return 14;
 fs::create_symlink(s,cleanup.p/"link");if(review.prepare(cleanup.p/"link",cleanup.p/"another"))return 15;
 fs::create_directory_symlink(cleanup.p,cleanup.p/"alias");if(review.prepare(s,cleanup.p/"alias/new"))return 16;
 fs::create_hard_link(s,cleanup.p/"hard");if(review.prepare(s,cleanup.p/"new"))return 17;
 fs::remove(cleanup.p/"hard");if(!review.prepare(s,cleanup.p/"new"))return 18;
 fs::rename(s,cleanup.p/"old");std::ofstream(s)<<"abc";if(review.apply().published)return 19;
 std::ofstream(s)<<"abc";if(!review.prepareImage(s,cleanup.p/"cancelled"))return 20;unsigned calls=0;if(review.apply([&]{return ++calls>=3;}).published||fs::exists(cleanup.p/"cancelled"))return 21;
 // The sixth callback for a three-byte file occurs after the copy readback.
 auto tampered=cleanup.p/"tampered";if(!review.prepare(s,tampered))return 22;
 unsigned checks=0;bool changed=false;
 auto tamper=review.apply([&]{if(++checks==6){for(const auto& e:fs::directory_iterator(cleanup.p)){if(e.path().filename().string().rfind(".syspulse-copy-",0)==0){std::ofstream(e.path(),std::ios::binary|std::ios::trunc)<<"bad";changed=true;}}}return false;});
 if(!changed||tamper.published||fs::exists(tampered))return 23;
 // A replaced staging name must never be deleted by cancellation cleanup.
 auto swapped=cleanup.p/"swapped";if(!review.prepare(s,swapped))return 24;
 fs::path replacement;checks=0;
 auto swap=review.apply([&]{if(++checks==2){for(const auto& e:fs::directory_iterator(cleanup.p)){if(e.path().filename().string().rfind(".syspulse-copy-",0)==0){replacement=e.path();fs::rename(replacement,cleanup.p/"detached");std::ofstream(replacement)<<"unrelated";break;}}return true;}return false;});
 if(swap.published||fs::exists(swapped)||replacement.empty()||!fs::exists(replacement))return 25;
 std::ifstream preserved(replacement);std::string content;preserved>>content;if(content!="unrelated")return 26;
 auto fifo=cleanup.p/"fifo";if(mkfifo(fifo.c_str(),0600))return 27;
 if(review.prepare(fifo,cleanup.p/"fifo-copy")||review.prepareVerified(fifo,cleanup.p/"fifo-verified",out.sha256)||review.prepareImage(fifo,cleanup.p/"fifo-image"))return 28;
 if(review.prepare("/dev/null",cleanup.p/"device-copy")||review.prepare("/proc/self/status",cleanup.p/"proc-copy"))return 29;
 std::cout<<"Actual verified backup and restore, no overwrite, cancel, replay, symlink, hardlink and changed identity passed.\n";
}
