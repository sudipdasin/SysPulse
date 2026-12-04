// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/gui_edit.hpp"
#include "syspulse/native/gui_pango.hpp"
#include <climits>
#if defined(SYSPULSE_GUI_PANGO)
namespace syspulse::native {
// Pango visual movement returns a byte index plus a character (not byte)
// trailing count. Preserve the exact logical string and grapheme boundaries.
inline bool visualArrow(PangoLayout* layout, std::string_view text, GuiEditor& editor, int direction, bool extend) {
    if(!layout||text.size()>4096||!visibleUtf8(text)||(direction!=-1&&direction!=1))return false;
    const auto boundaries=guiGraphemes(text);
    auto valid=[&](std::size_t i){return std::binary_search(boundaries.begin(),boundaries.end(),i);};
    if(!valid(editor.cursor)||!valid(editor.anchor))return false;
    pango_layout_set_text(layout,text.data(),static_cast<int>(text.size()));
    if(!extend&&editor.cursor!=editor.anchor){
        PangoRectangle a{},b{};pango_layout_get_cursor_pos(layout,static_cast<int>(editor.cursor),&a,nullptr);pango_layout_get_cursor_pos(layout,static_cast<int>(editor.anchor),&b,nullptr);
        if((direction<0&&b.x<a.x)||(direction>0&&b.x>a.x))editor.cursor=editor.anchor;
        editor.anchor=editor.cursor;return true;
    }
    int index=0,trailing=0;pango_layout_move_cursor_visually(layout,1,static_cast<int>(editor.cursor),0,direction,&index,&trailing);
    if(index<0||index==INT_MAX)return true; // at a visual edge
    if(static_cast<std::size_t>(index)>text.size()||trailing<0||trailing>4096)return false;
    auto pos=static_cast<std::size_t>(index);
    for(int i=0;i<trailing;++i){const auto cp=utf8Scalar(text.substr(pos));if(!cp.bytes)return false;pos+=cp.bytes;}
    if(!valid(pos))return false;
    editor.cursor=pos;if(!extend)editor.anchor=pos;return true;
}
}
#endif
