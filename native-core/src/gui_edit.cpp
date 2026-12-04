// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/gui_edit.hpp"
#if defined(SYSPULSE_TEXT_PANGO)
// Public PangoLogAttr ABI (32-bit bitfields on supported Linux amd64).
struct _PangoLanguage;
struct _PangoLogAttr { unsigned is_line_break:1,is_mandatory_break:1,is_char_break:1,is_white:1,is_cursor_position:1,is_word_start:1,is_word_end:1,is_sentence_boundary:1,is_sentence_start:1,is_sentence_end:1,backspace_deletes_character:1,is_expandable_space:1,is_word_boundary:1,break_inserts_hyphen:1,break_removes_preceding:1,reserved:17; };
static_assert(sizeof(_PangoLogAttr)==4);
extern "C" { void pango_get_log_attrs(const char*,int,int,_PangoLanguage*,_PangoLogAttr*,int); _PangoLanguage* pango_language_get_default(); }
#endif
#if defined(SYSPULSE_TEXT_GLIB)
extern "C" { char* g_utf8_casefold(const char*,long); void g_free(void*); }
#endif
namespace syspulse::native {
std::vector<std::size_t> guiGraphemes(std::string_view s){
    auto b=utf8Boundaries(s);
#if defined(SYSPULSE_TEXT_PANGO)
    if(!s.empty()&&s.size()<=4096&&visibleUtf8(s)){
        std::vector<_PangoLogAttr> attrs(b.size());pango_get_log_attrs(s.data(),static_cast<int>(s.size()),-1,pango_language_get_default(),attrs.data(),static_cast<int>(attrs.size()));
        std::vector<std::size_t> result{0};for(std::size_t i=1;i+1<b.size();++i)if(attrs[i].is_cursor_position)result.push_back(b[i]);result.push_back(s.size());return result;
    }
#endif
    return b;
}
std::string guiCasefold(std::string_view s){
    auto r=displayUtf8(s);
#if defined(SYSPULSE_TEXT_GLIB)
    if(r.size()<=4096){if(auto* p=g_utf8_casefold(r.c_str(),static_cast<long>(r.size()))){std::string folded(p);g_free(p);return folded;}}
#endif
    for(auto& c:r)if(c>='A'&&c<='Z')c=static_cast<char>(c+32);
    return r;
}
}
