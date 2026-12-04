// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/gui_utf8.hpp"
#include <algorithm>
namespace syspulse::native {
// Pango supplies Unicode grapheme boundaries; scalar fallback is explicit on minimal hosts.
std::vector<std::size_t> guiGraphemes(std::string_view);
std::string guiCasefold(std::string_view);
enum class EditKey { Left,Right,Home,End,Backspace,Delete,SelectAll,Insert,Undo,Redo };
struct GuiEditor {
    std::size_t cursor{},anchor{};
    struct Snapshot {std::string value;std::size_t cursor,anchor;};
    std::vector<Snapshot> undo,redo;
    static void remember(std::vector<Snapshot>& stack,const std::string& s,std::size_t c,std::size_t a){if(stack.size()>=32)stack.erase(stack.begin());stack.push_back({s,c,a});}
    void reset(std::string_view s){cursor=anchor=s.size();undo.clear();redo.clear();}
    std::pair<std::size_t,std::size_t> selection()const{return std::minmax(cursor,anchor);}
    bool apply(std::string& s,EditKey key,bool extend=false,std::string_view input={},std::size_t limit=240){
        if(!visibleUtf8(s)||s.size()>limit)return false;
        auto b=guiGraphemes(s);auto snap=[&](std::size_t p){auto it=std::lower_bound(b.begin(),b.end(),std::min(p,s.size()));return *it;};
        cursor=snap(cursor);anchor=snap(anchor);const auto [lo,hi]=selection();
        if(key==EditKey::Undo||key==EditKey::Redo){auto& from=key==EditKey::Undo?undo:redo;auto& to=key==EditKey::Undo?redo:undo;if(from.empty())return false;auto prior=from.back();if(prior.value.size()>limit||!visibleUtf8(prior.value))return false;remember(to,s,cursor,anchor);from.pop_back();s=std::move(prior.value);cursor=prior.cursor;anchor=prior.anchor;return true;}
        auto at=std::lower_bound(b.begin(),b.end(),cursor);auto prev=at==b.begin()?cursor:*(at-1);auto next=at+1==b.end()?cursor:*(at+1);
        if(key==EditKey::SelectAll){anchor=0;cursor=s.size();return true;}
        if(key==EditKey::Left||key==EditKey::Right||key==EditKey::Home||key==EditKey::End){
            cursor=key==EditKey::Home?0:key==EditKey::End?s.size():key==EditKey::Left?(!extend&&lo!=hi?lo:prev):(!extend&&lo!=hi?hi:next);
            if(!extend)anchor=cursor;
            return true;
        }
        auto start=lo,end=hi;
        if(key==EditKey::Backspace&&lo==hi)start=prev;
        if(key==EditKey::Delete&&lo==hi)end=next;
        if(key==EditKey::Insert){if(input.empty()||!visibleUtf8(input)||input.size()>limit-(s.size()-(end-start)))return false;}
        else input={};
        if(start==end&&input.empty())return false;
        remember(undo,s,cursor,anchor);redo.clear();s.replace(start,end-start,input);b=guiGraphemes(s);cursor=anchor=snap(start+input.size());return true;
    }
};
}
