// SPDX-License-Identifier: GPL-3.0-or-later
// Include the exact corresponding implementation, so this benchmarks its internal numeric parser.
#include DEVICE_SOURCE
#include <chrono>
#include <iostream>
#include <locale>
#include <random>
#include <vector>
int main(int argc,char** argv){
 std::locale::global(std::locale::classic());std::mt19937_64 rng(104);std::vector<std::string> inputs={""," ","0","0001","-1","+1","18446744073709551615","18446744073709551616","12 trailing","12\t\n","\v\f12\r",std::string("1\0x",3)};
 for(int i=0;i<16384;++i){auto s=std::to_string(rng());switch(i%8){case 0:s=" \t"+s+"\r\n";break;case 1:s+='x';break;case 2:s+='0';break;case 3:s="-"+s;break;case 4:s+=" 1";break;case 5:s="\n"+s;break;case 6:s=std::string("\0",1)+s;break;default:break;}inputs.push_back(std::move(s));}
 if(argc==2&&std::string(argv[1])=="--vectors"){for(const auto& x:inputs){auto r=syspulse::native::number(x);std::cout<<(r?std::to_string(*r):"invalid")<<'\n';}return 0;}
 std::vector<double> times;std::uint64_t result=0;for(int trial=0;trial<5;++trial){auto begin=std::chrono::steady_clock::now();for(int repeat=0;repeat<16;++repeat)for(const auto& x:inputs){auto r=syspulse::native::number(x);if(r)result+=*r;}auto end=std::chrono::steady_clock::now();times.push_back(std::chrono::duration<double,std::milli>(end-begin).count());}
 std::sort(times.begin(),times.end());std::cout<<"vectors="<<inputs.size()<<" calls/trial="<<inputs.size()*16<<" median_ms="<<times[2]<<" checksum="<<result<<"\n";
}
