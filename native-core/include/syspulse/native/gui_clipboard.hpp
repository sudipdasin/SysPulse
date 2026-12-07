// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/gui_utf8.hpp"
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <chrono>
#include <optional>
namespace syspulse::native {
// Explicit clipboard gestures only. Per-request window prevents stale replies crossing fields.
class GuiClipboard {
    Display* d_; Window owner_,request_{}; Atom clip_,utf8_,targets_,property_;
    std::string owned_; std::size_t limit_{}; Time time_{};
    std::chrono::steady_clock::time_point deadline_{};
    static int ignoreXError(Display*,XErrorEvent*){return 0;}
public:
    GuiClipboard(Display* d,Window w):d_(d),owner_(w),clip_(XInternAtom(d,"CLIPBOARD",False)),utf8_(XInternAtom(d,"UTF8_STRING",False)),targets_(XInternAtom(d,"TARGETS",False)),property_(XInternAtom(d,"SYSPULSE_PASTE",False)){}
    GuiClipboard(const GuiClipboard&)=delete; GuiClipboard& operator=(const GuiClipboard&)=delete;
    bool copy(std::string_view s,Time t){
        if(s.empty()||s.size()>240||!visibleUtf8(s))return false;
        XSetSelectionOwner(d_,clip_,owner_,t);
        if(XGetSelectionOwner(d_,clip_)!=owner_)return false;
        owned_=s;return true;
    }
    // Reports are distinct from short editable fields. Bound the X11 request and sanitize controls.
    bool copyReport(std::string_view s,Time t){
        constexpr std::size_t cap=192*1024;
        if(s.empty()||s.size()>cap)return false;
        std::string text;text.reserve(s.size());
        while(!s.empty()){const auto p=utf8Scalar(s);if(p.bytes&&(visibleScalar(p.value)||p.value==10||p.value==9))text.append(s.substr(0,p.bytes));else text+='?';s.remove_prefix(p.bytes?p.bytes:1);}
        if(text.size()+128>static_cast<std::size_t>(XMaxRequestSize(d_))*4)return false;
        XSetSelectionOwner(d_,clip_,owner_,t);if(XGetSelectionOwner(d_,clip_)!=owner_)return false;owned_=std::move(text);return true;
    }
    void cancel(){if(request_){XDestroyWindow(d_,request_);request_=0;}}
    void expire(){if(request_&&std::chrono::steady_clock::now()>=deadline_)cancel();}
    bool request(std::size_t limit,Time t){
        cancel();if(!limit||limit>240||XGetSelectionOwner(d_,clip_)==None)return false;
        request_=XCreateSimpleWindow(d_,DefaultRootWindow(d_),0,0,1,1,0,0,0);limit_=limit;time_=t;
        deadline_=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        XConvertSelection(d_,clip_,utf8_,property_,request_,t);XFlush(d_);return true;
    }
    bool handle(const XEvent& e,std::optional<std::string>& received){
        received.reset();
        if(e.type==SelectionClear&&e.xselectionclear.selection==clip_){owned_.clear();return true;}
        if(e.type==SelectionRequest&&e.xselectionrequest.selection==clip_){
            const auto& r=e.xselectionrequest;XEvent reply{};reply.xselection.type=SelectionNotify;reply.xselection.display=d_;reply.xselection.requestor=r.requestor;reply.xselection.selection=r.selection;reply.xselection.target=r.target;reply.xselection.time=r.time;reply.xselection.property=None;
            // The foreign requestor may disappear. Trap errors only during this reply.
            XSync(d_,False);auto previous=XSetErrorHandler(ignoreXError);
            const Atom prop=r.property==None?r.target:r.property;
            if(!owned_.empty()&&XGetSelectionOwner(d_,clip_)==owner_){
                if(r.target==targets_){const Atom supported[]={targets_,utf8_};XChangeProperty(d_,r.requestor,prop,XA_ATOM,32,PropModeReplace,reinterpret_cast<const unsigned char*>(supported),2);reply.xselection.property=prop;}
                else if(r.target==utf8_){XChangeProperty(d_,r.requestor,prop,utf8_,8,PropModeReplace,reinterpret_cast<const unsigned char*>(owned_.data()),static_cast<int>(owned_.size()));reply.xselection.property=prop;}
            }
            XSendEvent(d_,r.requestor,False,0,&reply);XSync(d_,False);XSetErrorHandler(previous);return true;
        }
        if(e.type!=SelectionNotify)return false;
        const auto& r=e.xselection;
        if(!request_||r.requestor!=request_)return true;
        if(r.selection==clip_&&r.target==utf8_&&r.property==property_&&(time_==CurrentTime||r.time==time_)&&std::chrono::steady_clock::now()<deadline_){
            Atom type{};int format{};unsigned long count{},left{};unsigned char* data=nullptr;
            const int status=XGetWindowProperty(d_,request_,property_,0,static_cast<long>((limit_+3)/4),False,AnyPropertyType,&type,&format,&count,&left,&data);
            // No INCR, malformed, control, oversized or truncated transfers.
            if(status==Success&&type==utf8_&&format==8&&!left&&count>0&&count<=limit_&&data){std::string s(reinterpret_cast<char*>(data),count);if(visibleUtf8(s))received=std::move(s);}
            if(data)XFree(data);
        }
        cancel();return true;
    }
};
}
