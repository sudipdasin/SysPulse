// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/gui_clipboard.hpp"
#include <cstdlib>
#include <iostream>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool v){++n;if(!v){std::cerr<<"failed "<<n<<'\n';std::exit(1);}};
 Display* d=XOpenDisplay(nullptr);check(d!=nullptr);Display* other=XOpenDisplay(nullptr);check(other!=nullptr);
 auto w=XCreateSimpleWindow(d,DefaultRootWindow(d),0,0,1,1,0,0,0);auto peer=XCreateSimpleWindow(other,DefaultRootWindow(other),0,0,1,1,0,0,0);
 GuiClipboard c(d,w);auto clip=XInternAtom(d,"CLIPBOARD",False),utf8=XInternAtom(d,"UTF8_STRING",False),prop=XInternAtom(d,"TEST_PASTE",False);std::optional<std::string> result;
 check(!c.copy("\n",CurrentTime));check(c.copy(u8"café",CurrentTime));check(XGetSelectionOwner(other,clip)==w);
 XConvertSelection(other,clip,utf8,prop,peer,CurrentTime);XFlush(other);XEvent e{};XNextEvent(d,&e);check(e.type==SelectionRequest&&c.handle(e,result));XNextEvent(other,&e);check(e.type==SelectionNotify&&e.xselection.property==prop);
 Atom type{};int format{};unsigned long count{},left{};unsigned char* data=nullptr;check(XGetWindowProperty(other,peer,prop,0,64,True,AnyPropertyType,&type,&format,&count,&left,&data)==Success);check(type==utf8&&format==8&&std::string(reinterpret_cast<char*>(data),count)==u8"café");XFree(data);
 const std::string report=std::string(8192,'r')+"\nProvider: HTTP 429\n";check(c.copyReport(report,CurrentTime));check(!c.copyReport(std::string(192*1024+1,'x'),CurrentTime));check(!c.copy(report,CurrentTime));
 XConvertSelection(other,clip,utf8,prop,peer,CurrentTime);XFlush(other);XNextEvent(d,&e);check(e.type==SelectionRequest&&c.handle(e,result));XNextEvent(other,&e);check(e.type==SelectionNotify&&e.xselection.property==prop);data=nullptr;check(XGetWindowProperty(other,peer,prop,0,4096,True,AnyPropertyType,&type,&format,&count,&left,&data)==Success);check(!left&&std::string(reinterpret_cast<char*>(data),count)==report);XFree(data);
 XSetSelectionOwner(other,clip,peer,CurrentTime);XSync(other,False);XNextEvent(d,&e);check(e.type==SelectionClear&&c.handle(e,result));
 auto transfer=[&](std::string text,Atom actual,std::size_t limit,bool accepted){check(c.request(limit,CurrentTime));XEvent req{};XNextEvent(other,&req);check(req.type==SelectionRequest);auto r=req.xselectionrequest;XChangeProperty(other,r.requestor,r.property,actual,8,PropModeReplace,reinterpret_cast<const unsigned char*>(text.data()),static_cast<int>(text.size()));XEvent reply{};reply.xselection.type=SelectionNotify;reply.xselection.display=other;reply.xselection.requestor=r.requestor;reply.xselection.selection=r.selection;reply.xselection.target=r.target;reply.xselection.property=r.property;reply.xselection.time=r.time;XSendEvent(other,r.requestor,False,0,&reply);XFlush(other);XNextEvent(d,&e);check(c.handle(e,result));check(result.has_value()==accepted);if(accepted)check(*result==text);};
 transfer(u8"/tmp/café",utf8,240,true);transfer("a\nb",utf8,240,false);transfer("\x80",utf8,240,false);transfer(std::string(241,'x'),utf8,240,false);transfer(std::string(129,'x'),utf8,128,false);transfer("abc",XA_STRING,240,false);transfer("",utf8,240,false);transfer(std::string(240,'x'),utf8,240,true);
 check(c.request(240,CurrentTime));XEvent req{};XNextEvent(other,&req);c.cancel();XEvent stale{};stale.xselection.type=SelectionNotify;stale.xselection.requestor=req.xselectionrequest.requestor;stale.xselection.selection=clip;stale.xselection.target=utf8;stale.xselection.property=req.xselectionrequest.property;check(c.handle(stale,result)&&!result);check(!c.request(241,CurrentTime));
 XDestroyWindow(other,peer);XCloseDisplay(other);XDestroyWindow(d,w);XCloseDisplay(d);std::cout<<n<<" clipboard protocol assertions passed\n";
}
