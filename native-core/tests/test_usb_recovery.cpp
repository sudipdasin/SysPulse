// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/usb_recovery.hpp"
#include "syspulse/native/admin_request.hpp"
#include <iostream>
#include <sstream>
#include <cstdlib>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool v){++n;if(!v){std::cerr<<"failed "<<n<<'\n';std::exit(1);}};
 for(auto p:{"1-2","255-255","1-2.3.4.5.6.7.8"})check(validUsbPort(p));
 for(auto p:{"","usb1","1-0","0-1","01-1","1-01","1-","1-2.","1-2..3","1-2:1.0","1-2/../foo","256-1","1-256","1-2.3.4.5.6.7.8.9","-1-2","1-+2","1-2\n"})check(!validUsbPort(p));
 check(usbHidOnly("00",1,2,{"03","03"},true));check(usbHidOnly("03",1,1,{"03"},true));
 for(unsigned i=0;i<256;++i){auto cls=std::string("00");cls[0]="0123456789abcdef"[i>>4];cls[1]="0123456789abcdef"[i&15];check(usbHidOnly("00",1,1,{cls},true)==(i==3));}
 check(!usbHidOnly("09",1,1,{"03"},true));check(!usbHidOnly("00",2,1,{"03"},true));check(!usbHidOnly("00",1,2,{"03"},true));check(!usbHidOnly("00",1,2,{"03","08"},true));check(!usbHidOnly("00",1,0,{},true));check(!usbHidOnly("00",1,1,{"03"},false));
 UsbPowerState before{"1-2",std::string(64,'a'),"auto"};auto on=usbPowerToken(before,"on");check(on&&validUsbPowerToken(*on));check(!usbPowerToken(before,"auto"));check(!validUsbPowerToken("1-2:abc:on"));check(!validUsbPowerToken("../../dev:abc:on"));check(!validUsbPowerToken(*on+":auto"));check(!validUsbPowerToken(*on+"\n"));check(!validUsbPowerToken("1-2:"+std::string(64,'a')+":off"));
 check(storageSensitive(Operation::RecoverUsbPower));check(encodeAdminRequest({Operation::RecoverUsbPower,*on})==std::optional<std::string>("recover-usb-power "+*on));check(!parseAdminRequest("recover-usb-power ../sys"));check(recoverUsbPower("invalid").code==125);
 for(unsigned mask=0;mask<128;++mask){bool safe=!(mask&1),stale=mask&2,deny=mask&4,staleAfterIntent=mask&8,applyFail=mask&16,afterFail=mask&32,cancel=mask&64;unsigned writes=0,intents=0;auto state=before;if(stale)state.identity=std::string(64,'b');std::istringstream in(cancel?"NO\n":"TRIAL\n");std::ostringstream out;
  auto r=executeUsbPowerTrial(before,"on",in,out,{[&]{return safe;},[&]{return std::optional<UsbPowerState>(state);},[&]{++intents;if(staleAfterIntent)state.identity=std::string(64,'c');return !deny;},[&](const std::string& token){check(token==*on);++writes;if(applyFail)return false;state.mode="on";if(afterFail)state.identity=std::string(64,'d');return true;},[]{}});
  check((r==0)==(mask==0));check(writes<=1);check(intents<=1);check(writes==unsigned(safe&&!stale&&!cancel&&!deny&&!staleAfterIntent));
 }
 auto active=before;active.mode="on";auto state=active;unsigned writes=0;std::istringstream in("RESTORE\n");std::ostringstream out;check(executeUsbPowerTrial(active,"auto",in,out,{[]{return true;},[&]{return std::optional<UsbPowerState>(state);},[]{return true;},[&](const std::string& token){check(token==*usbPowerToken(active,"auto"));++writes;state.mode="auto";return true;},[]{}})==0&&writes==1);
 std::cout<<n<<" USB identity, class, authority and transaction assertions passed\n";
}
