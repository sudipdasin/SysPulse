// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/device_rates.hpp"
#include <cstdlib>
#include <iostream>
#include <thread>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <sys/stat.h>
using namespace syspulse::native;
int count=0;void check(bool ok,const char* name){++count;if(!ok){std::cerr<<name<<'\n';std::exit(1);}}
int main(){DeviceSample a,b;a.time=Sample::Clock::now();b.time=a.time+std::chrono::seconds(2);a.counters={{DeviceKind::Disk,"sda","9",10,20},{DeviceKind::Network,"eth0","2:2",100,200}};b.counters={{DeviceKind::Disk,"sda","9",14,28},{DeviceKind::Network,"eth0","2:2",120,260}};
    auto r=deviceRates(a,b);check(r&&r->size()==2,"two devices");check((*r)[0].readBytesPerSecond==1024&&(*r)[0].writeBytesPerSecond==2048,"512-byte sectors");check((*r)[1].readBytesPerSecond==10&&(*r)[1].writeBytesPerSecond==30,"network bytes");
    b.counters[0].identity="10";r=deviceRates(a,b);check(r&&r->size()==1,"disk replacement");b.counters[1].identity="";check(deviceRates(a,b)->empty(),"missing identity");b.counters=a.counters;b.counters[0].read=0;check(deviceRates(a,b)->size()==1,"counter reset");b.counters=a.counters;b.counters.push_back(b.counters[0]);check(!deviceRates(a,b),"duplicate device");b.counters=a.counters;b.counters[0].name="..";check(!deviceRates(a,b),"invalid name");check(!deviceRates(a,a),"zero interval");b.counters=a.counters;b.counters[0].name=std::string("a\0b",3);check(!deviceRates(a,b),"NUL name");b.counters=a.counters;b.counters[0].name="bad\x01name";check(!deviceRates(a,b),"control-character device name");b.counters=a.counters;b.counters[0].kind=static_cast<DeviceKind>(42);check(!deviceRates(a,b),"invalid kind");b.time=a.time+std::chrono::seconds(31);check(!deviceRates(a,b),"stale interval");
#if defined(__linux__)
    namespace fs=std::filesystem;char tmp[]="/tmp/sp-device-fixture-XXXXXX";check(mkdtemp(tmp)!=nullptr,"fixture root");fs::path root(tmp);struct Guard{fs::path path;~Guard(){fs::remove_all(path);}} guard{root};
    auto block=root/"block",net=root/"net";fs::create_directories(block);fs::create_directories(net);
    auto put=[](const fs::path& path,const std::string& data){std::ofstream(path)<<data;};
    auto disk=[&](const std::string& name,const std::string& stats){auto dir=block/name;fs::create_directories(dir);put(dir/"diskseq","1\n");put(dir/"stat",stats);};
    auto network=[&](const std::string& name,const std::string& rx){auto dir=net/name;fs::create_directories(dir/"statistics");put(dir/"ifindex","2\n");put(dir/"iflink","2\n");put(dir/"statistics/rx_bytes",rx);put(dir/"statistics/tx_bytes","5\n");};
    const auto stat="0 0 12 0 0 0 14 0 0 0 0\n";disk("sda",stat);disk("malformed","0 0 18446744073709551616 0 0 0 1 0 0 0 0\n");network("eth0","10\n");network("bad","10 junk\n");
    auto capture=[&]{return detail::captureDevicesAt(block.string()+"/",net.string()+"/");};auto fixture=capture();check(fixture.counters.size()==2&&fixture.truncated,"strict numeric parsing and incomplete inventory");check(fixture.counters[0].read==12&&fixture.counters[0].write==14&&fixture.counters[1].read==10,"exact fields");
    fs::remove_all(block/"malformed");fs::remove_all(net/"bad");fixture=capture();check(!fixture.truncated&&fixture.counters.size()==2,"complete inventory");
    auto noSlash=detail::captureDevicesAt(block.string(),net.string());check(!noSlash.truncated&&noSlash.counters.size()==2,"class root without trailing slash");
    disk("extra-valid",std::string(stat)+" 1 2 3 4 5 6\n");fixture=capture();check(!fixture.truncated&&fixture.counters.size()==3,"valid appended kernel counters");
    disk("extra-bad",std::string(stat)+" junk\n");fixture=capture();check(fixture.truncated&&fixture.counters.size()==3,"malformed appended fields are incomplete");
    fs::remove_all(block/"extra-valid");fs::remove_all(block/"extra-bad");fs::remove(net/"eth0"/"statistics"/"rx_bytes");fixture=capture();check(fixture.truncated&&fixture.counters.size()==1,"unreadable device marked incomplete");network("eth0","10\n");
    auto badPath=net/"eth0"/"statistics"/"rx_bytes";
    fs::remove(badPath);put(root/"other","42\n");fs::create_symlink(root/"other",badPath);
    fixture=capture();check(fixture.truncated&&fixture.counters.size()==1,"final attribute symlink refused");
    fs::remove(badPath);check(mkfifo(badPath.c_str(),0600)==0,"FIFO fixture");
    fixture=capture();check(fixture.truncated&&fixture.counters.size()==1,"FIFO refused without blocking");
    fs::remove(badPath);network("eth0",std::string(1024,'1'));
    fixture=capture();check(fixture.truncated&&fixture.counters.size()==1,"oversized attribute refused");
    network("eth0","10\n");
    fs::rename(block/"sda",root/"physical");fs::create_directory_symlink(root/"physical",block/"sda");
    fixture=capture();check(!fixture.truncated&&fixture.counters.size()==2,"sysfs class directory symlink supported");
    auto unavailable=detail::captureDevicesAt((root/"missing").string()+"/",net.string()+"/");check(unavailable.truncated&&unavailable.counters.size()==1,"missing class preserves remaining class");
    for(int i=0;i<260;++i)disk("disk"+std::to_string(i),stat);
    fixture=capture();check(fixture.truncated&&fixture.counters.size()==256,"bounded disk pressure");check(fixture.counters.back().kind==DeviceKind::Network,"network survives disk pressure");
    for(int i=0;i<260;++i)network("net"+std::to_string(i),"10\n");
    fixture=capture();check(fixture.truncated&&fixture.counters.size()==256,"both classes bounded");check(fixture.counters[127].kind==DeviceKind::Disk&&fixture.counters[128].kind==DeviceKind::Network,"balanced capacity");
    auto first=captureDevices();std::this_thread::sleep_for(std::chrono::milliseconds(100));auto second=captureDevices();check(first.counters.size()<=256&&second.counters.size()<=256,"live cap");check(deviceRates(first,second).has_value(),"live rate calculation or unavailable rows");
#endif
    std::cout<<count<<" device rate checks passed\n";
}
