// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/knowledge.hpp"
#include <iostream>
#include <json-c/json.h>
#include <libxml/parser.h>
using namespace syspulse::native;
int main(){unsigned count=0;auto ck=[&](bool b){++count;if(!b){std::cerr<<"FAIL "<<count<<'\n';std::exit(1);}};
 auto all=knowledgeSearch("*","json");auto* j=json_tokener_parse(all.c_str());ck(j!=nullptr);json_object* a=nullptr;ck(json_object_object_get_ex(j,"articles",&a)&&json_object_array_length(a)==12);json_object_put(j);
 auto xml=knowledgeSearch("*","xml");auto* doc=xmlReadMemory(xml.data(),static_cast<int>(xml.size()),"memory.xml",nullptr,XML_PARSE_NONET);ck(doc!=nullptr);xmlFreeDoc(doc);
 ck(knowledgeSearch("oom memory").find("Memory and CPU pressure")!=std::string::npos);ck(knowledgeSearch("ext4").find("Storage errors")!=std::string::npos);ck(knowledgeSearch("' OR 1=1; DROP TABLE kb;","json").find("\"articles\"")!=std::string::npos);ck(knowledgeSearch("", "json").empty());ck(knowledgeSearch(std::string(257,'a')).empty());ck(knowledgeSearch("*","invalid").empty());for(unsigned i=0;i<7;++i)ck(!knowledgeForCheck(i).empty());ck(knowledgeForCheck(7).empty());std::cout<<count<<" knowledge assertions passed\n";}
