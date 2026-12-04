// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/admin_request.hpp"
#include <cstdlib>
#include <iostream>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool ok){++n;if(!ok){std::cerr<<"failed "<<n<<'\n';std::exit(1);}};
 for(const auto& route:adminRoutes){std::string frame(route.id);if(route.argument)frame+=' '+(route.id=="recover-usb-power"?std::string("1-2:")+std::string(64,'a')+":on":route.id=="recover-dns-cache"?std::string(32,'a')+":example.org":route.id=="recover-stock-service"?std::string("4:")+std::string(64,'a'):route.id.find("service-")==0?std::string("example.service"):std::string(64,'a'));auto r=parseAdminRequest(frame);check(r&&r->operation==route.operation);check(encodeAdminRequest(*r)==frame);check(!parseAdminRequest(frame+"\n"));check(!parseAdminRequest(frame+" x"));}
 for(auto s:{"","/bin/sh","apt-clean ","apt-clean;id","apt-clean\t","service-stop dbus.service","service-restart systemd-logind.service","service-stop --help.service","service-start ../foo.service","service-start foo.service;id","apt-apply-upgrade a","apt-refresh --allow-unauthenticated","update-install alpha 3.0.0","offline-repair /dev/sda","protected-root-scan /etc","protected-root-scan --all"})check(!parseAdminRequest(s));
 check(!parseAdminRequest(std::string(257,'a')));check(!parseAdminRequest(std::string("apt-clean\0",10)));check(!encodeAdminRequest({Operation::Audit,{}}));
 for(unsigned c=0;c<256;++c){std::string frame="apt-clean";frame+=static_cast<char>(c);check(!parseAdminRequest(frame));}
 AdminLifecycle s;using S=AdminLifecycle::State;const AdminRequest r{Operation::Clean,{}};
 check(s.state()==S::Locked);check(!s.authenticated());check(!s.dispatch(r));check(s.beginAuthentication());check(!s.beginAuthentication());s.disconnected();check(s.state()==S::Locked);check(s.beginAuthentication());check(s.authenticated());check(!s.dispatch({Operation::Audit,{}}));check(s.dispatch(r));check(!s.dispatch(r));check(!s.lock());check(s.reply());check(s.dispatch(r));s.disconnected();check(s.state()==S::Uncertain);s.disconnected();check(!s.beginAuthentication());check(!s.dispatch(r));check(!s.reply());check(!s.lock());check(s.acknowledgeUncertain());check(s.beginAuthentication());check(s.authenticated());check(s.lock());check(!s.dispatch(r));
 std::cout<<n<<" typed admin request and lifecycle assertions passed\n";
}
