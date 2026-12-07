// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/cloud_adapter.hpp"
#include <iostream>
#include <string>
int main(int argc,char** argv){
    if(argc!=4)return 2;
    using namespace syspulse::native::adapter;
    auto output=[](const unsigned char*p,std::size_t n){std::cout.write(reinterpret_cast<const char*>(p),static_cast<std::streamsize>(n));return bool(std::cout);};
    const std::string mode=argv[3];
    std::vector<std::string> args{"--syspulse-adapter",mode};
    if(mode=="transport-version")args={"--config",std::string(argv[1])+"/unused", "--ask-password=false","version"};
    else if(mode=="unit-create")args={"fixture-unit","fixture\n"};
    else if(mode=="unit-conflict")args={"fixture-unit","different\n"};
    return fixture(args,output,[]{return false;},argv[1],argv[2])?0:4;
}
