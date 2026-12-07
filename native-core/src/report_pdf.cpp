// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/report_pdf.hpp"
#include "syspulse/native/gui_utf8.hpp"
#include "syspulse/native/gui_report_navigation.hpp"
#if defined(SYSPULSE_REPORT_PDF)
// Stable Cairo/Pango C ABI, usable on runtime-only build hosts.
#define SYSPULSE_GUI_PANGO 1
#include "syspulse/native/gui_pango.hpp"
extern "C" {
struct _cairo_surface; using cairo_surface_t=_cairo_surface;
cairo_surface_t* cairo_pdf_surface_create_for_stream(int(*)(void*,const unsigned char*,unsigned),void*,double,double);
void cairo_surface_finish(cairo_surface_t*);
int cairo_surface_status(cairo_surface_t*);
void cairo_surface_destroy(cairo_surface_t*);
cairo_t* cairo_create(cairo_surface_t*);
void cairo_destroy(cairo_t*);
int cairo_status(cairo_t*);
void cairo_set_source_rgb(cairo_t*,double,double,double);
void cairo_move_to(cairo_t*,double,double);
void cairo_rectangle(cairo_t*,double,double,double,double);
void cairo_fill(cairo_t*);
void cairo_show_page(cairo_t*);
struct _PangoLayoutIter; using PangoLayoutIter=_PangoLayoutIter;
struct _PangoLayoutLine; using PangoLayoutLine=_PangoLayoutLine;
void pango_layout_set_width(PangoLayout*,int);
void pango_layout_set_wrap(PangoLayout*,int);
int pango_layout_get_unknown_glyphs_count(PangoLayout*);
PangoLayoutIter* pango_layout_get_iter(PangoLayout*);
int pango_layout_iter_next_line(PangoLayoutIter*);
void pango_layout_iter_get_line_extents(PangoLayoutIter*,PangoRectangle*,PangoRectangle*);
int pango_layout_iter_get_baseline(PangoLayoutIter*);
PangoLayoutLine* pango_layout_iter_get_line_readonly(PangoLayoutIter*);
void pango_layout_iter_free(PangoLayoutIter*);
void pango_cairo_show_layout_line(cairo_t*,PangoLayoutLine*);
}
#endif
namespace syspulse::native {
bool pdfReportAvailable() noexcept {
#if defined(SYSPULSE_REPORT_PDF)
    return true;
#else
    return false;
#endif
}
#if defined(SYSPULSE_REPORT_PDF)
namespace {
constexpr double W=595.28,H=841.89,margin=42,bottom=790;
constexpr std::size_t maxPdf=8u*1024u*1024u;
int appendPdf(void* closure,const unsigned char* bytes,unsigned n) noexcept {
    auto& out=*static_cast<std::string*>(closure);
    if(n>maxPdf-out.size())return 11;
    try{out.append(reinterpret_cast<const char*>(bytes),n);}catch(...){return 11;}
    return 0;
}
// Preserve printable UTF-8; visibly escape unsafe bytes rather than omit them.
std::string printableLine(std::string_view s){
    std::string result;const char* hex="0123456789ABCDEF";
    while(!s.empty()){const auto p=utf8Scalar(s);if(p.bytes&&visibleScalar(p.value)){result.append(s.substr(0,p.bytes));s.remove_prefix(p.bytes);}else{const auto b=static_cast<unsigned char>(s.front());result+="\\x";result+=hex[b>>4];result+=hex[b&15];s.remove_prefix(1);}}
    return result;
}
struct Document {
    std::string bytes;
    cairo_surface_t* surface=cairo_pdf_surface_create_for_stream(appendPdf,&bytes,W,H);
    cairo_t* cr=cairo_create(surface);
    PangoLayout* layout=pango_cairo_create_layout(cr);
    PangoFontDescription* regular=pango_font_description_from_string("Sans");
    PangoFontDescription* strong=pango_font_description_from_string("Sans Bold");
    unsigned page=0;double y=0;
    ~Document(){g_object_unref(layout);pango_font_description_free(regular);pango_font_description_free(strong);cairo_destroy(cr);cairo_surface_destroy(surface);}
    void font(bool bold,double size){auto* f=bold?strong:regular;pango_font_description_set_absolute_size(f,size*1024);pango_layout_set_font_description(layout,f);}
    void color(double r,double g,double b){cairo_set_source_rgb(cr,r,g,b);}
    void label(double x,double at,const std::string& text,bool bold,double size){font(bold,size);pango_layout_set_width(layout,-1);pango_layout_set_text(layout,text.c_str(),static_cast<int>(text.size()));cairo_move_to(cr,x,at);pango_cairo_show_layout(cr,layout);}
    bool startPage(){if(page)cairo_show_page(cr);if(++page>4096)return false;
        color(.78,.063,.18);cairo_rectangle(cr,margin,32,4,26);cairo_fill(cr);
        color(.08,.14,.22);label(margin+12,31,"SysPulse | Diagnostic report",true,17);
        color(.31,.37,.44);label(margin+12,54,"Local evidence snapshot - review before sharing",false,9);
        color(.83,.86,.89);cairo_rectangle(cr,margin,74,W-2*margin,0.8);cairo_fill(cr);cairo_rectangle(cr,margin,802,W-2*margin,0.8);cairo_fill(cr);
        color(.31,.37,.44);label(margin,810,"Read-only evidence | Not a repair or health certificate",false,8);label(W-margin-58,810,"Page "+std::to_string(page),false,8);y=86;return true;
    }
};
}
#endif
std::optional<std::string> renderReportPdf(std::string_view report){
#if defined(SYSPULSE_REPORT_PDF)
    if(report.empty()||report.size()>192u*1024u||report.find('\0')!=report.npos)return {};
    try{
        Document doc;if(cairo_status(doc.cr)||cairo_surface_status(doc.surface)||!doc.startPage())return {};
        while(!report.empty()){
            auto end=report.find('\n');auto raw=report.substr(0,end);report.remove_prefix(end==report.npos?report.size():end+1);
            if(raw.empty()){doc.y=std::min(bottom,doc.y+5);continue;}
            const auto text=printableLine(raw);const auto tone=reportTone(raw);const bool bold=tone!=ReportTone::Normal;
            auto* body=pango_cairo_create_layout(doc.cr);struct LayoutGuard{PangoLayout* p;~LayoutGuard(){g_object_unref(p);}} guard{body};
            auto* f=bold?doc.strong:doc.regular;pango_font_description_set_absolute_size(f,(tone==ReportTone::Heading?11.5:10.0)*1024);pango_layout_set_font_description(body,f);
            pango_layout_set_width(body,static_cast<int>((W-2*margin)*1024));pango_layout_set_wrap(body,2);
            pango_layout_set_text(body,text.c_str(),static_cast<int>(text.size()));if(pango_layout_get_unknown_glyphs_count(body))return {};
            auto* iter=pango_layout_get_iter(body);struct IterGuard{PangoLayoutIter* p;~IterGuard(){pango_layout_iter_free(p);}} lines{iter};
            if(tone==ReportTone::Heading){
                // Reserve room for the heading and a following ordinary line.
                if(doc.y+40>bottom&&!doc.startPage())return {};
                doc.y+=5;
            }
            do{
                PangoRectangle logical{};pango_layout_iter_get_line_extents(iter,nullptr,&logical);
                const double height=logical.height/1024.0,baseline=(pango_layout_iter_get_baseline(iter)-logical.y)/1024.0;
                if(height<=0||height>bottom-86)return {};
                if(doc.y+height>bottom&&!doc.startPage())return {};
                if(tone==ReportTone::Critical)doc.color(.65,.05,.14);else if(tone==ReportTone::Warning)doc.color(.48,.28,.04);else if(tone==ReportTone::Heading)doc.color(.14,.29,.48);else doc.color(.10,.15,.21);
                cairo_move_to(doc.cr,margin+logical.x/1024.0,doc.y+baseline);pango_cairo_show_layout_line(doc.cr,pango_layout_iter_get_line_readonly(iter));doc.y+=height+2;
            }while(pango_layout_iter_next_line(iter));
        }
        cairo_show_page(doc.cr);cairo_surface_finish(doc.surface);
        if(cairo_status(doc.cr)||cairo_surface_status(doc.surface)||doc.bytes.rfind("%PDF-",0)!=0)return {};
        return std::move(doc.bytes);
    }catch(...){return {};}
#else
    (void)report;return {};
#endif
}
}
