// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/intelligent_diagnosis.hpp"
#include <iostream>
#include <string>
int main(){std::string line;while(std::getline(std::cin,line))std::cout<<(syspulse::native::validSynthesisEnvelope(line)?'1':'0')<<'\n';return std::cin.bad()?1:0;}
