#include "syspulse/native/application_manager.hpp"
// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/health.hpp"
#include "syspulse/native/repair_review.hpp"
#include "syspulse/native/recovery_form.hpp"
#include "syspulse/native/autonomous_repair.hpp"
#include "syspulse/native/usb_recovery.hpp"
#include "syspulse/native/whole_system.hpp"
#include "syspulse/native/maintenance_cycle.hpp"
#include "syspulse/native/smart_live.hpp"
#include "syspulse/native/intelligent_diagnosis.hpp"
#include "syspulse/native/adaptive_ai.hpp"
#include "syspulse/native/storage_recovery.hpp"
#include "syspulse/native/technology_packages.hpp"
#include "syspulse/native/diagnostics.hpp"
#include "syspulse/native/learning.hpp"
#include "syspulse/native/storage_scan.hpp"
#include "syspulse/native/task_view.hpp"
#include "syspulse/native/maintenance_insights.hpp"
#include "syspulse/native/desktop.hpp"
#include "syspulse/native/report_pdf.hpp"
#include "syspulse/native/maintenance.hpp"
#include "syspulse/native/system_tools.hpp"
#include "syspulse/native/technology.hpp"
#include "syspulse/native/technology_qualification.hpp"
#include "syspulse/native/technology_operations.hpp"
#include "syspulse/native/admin_session.hpp"
#include "syspulse/native/apt_plan.hpp"
#include "syspulse/native/offline_storage.hpp"
#include <unistd.h>
#include "syspulse/native/backup.hpp"
#include "syspulse/native/backup_policy.hpp"
#include <future>
#include <thread>
#include <cmath>
#include <map>
#include <sstream>
#include "syspulse/native/startup.hpp"
#include "syspulse/native/actions.hpp"
#include "syspulse/native/device_rates.hpp"
#include <X11/Xlib.h>
#include "syspulse/native/gui_layout.hpp"
#include "syspulse/native/gui_report_navigation.hpp"
#include "syspulse/native/gui_palette.hpp"
#include "syspulse/native/update_check.hpp"
#include "syspulse/native/update_schedule.hpp"
#include "syspulse/native/gui_cairo.hpp"
#include "syspulse/native/gui_pango.hpp"
#include "syspulse/native/appearance.hpp"
#include "syspulse/native/legacy_preferences.hpp"
#include "syspulse/native/performance_detail.hpp"
#include <X11/Xutil.h>
#include <X11/Xresource.h>
#include "syspulse/native/gui_scale.hpp"
#include "syspulse/native/gui_utf8.hpp"
#include "syspulse/native/gui_edit.hpp"
#include "syspulse/native/gui_visual_edit.hpp"
#include "syspulse/native/gui_clipboard.hpp"
#include "syspulse/native/gui_monitor.hpp"
#include "syspulse/native/gui_randr.hpp"
#include <X11/Xatom.h>
#include <clocale>
#include <X11/keysym.h>
#include <poll.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cctype>
#include <iostream>
#include <string>
using namespace syspulse::native;
namespace triage=syspulse::triage;
namespace {
struct Canvas {
    Display* d; Drawable w; GC gc; int screen; XFontStruct* normal; XFontStruct* heading; XFontStruct* titleFont=nullptr;
    unsigned long background{},card{},ink{},muted{},accent{},line{},green{},soft{},selected{},blue{},purple{},disabledInk{},white{},shadow{},hover{},backdropEnd{},heroEnd{},sidebarTone{},accentHover{},danger{},warning{},focusFill{};
    std::array<unsigned long,11> iconInk{},iconFill{};
    using Theme=AppearanceTheme; Theme theme=Theme::System; bool dark=false,artwork=true;
    int mouseX=-1,mouseY=-1; std::string hoverLabel;
    bool hot(int x,int y,int width,int height)const{return !blocked&&GuiRect{x+origin,y,width,height}.contains(mouseX,mouseY);}
    int origin=0,focus=-1,scale=100,scalePreference=0,modalScope=0; std::vector<std::string> targetLabels; std::string focusLabel()const{return focus>=0&&static_cast<std::size_t>(focus)<targetLabels.size()?targetLabels[static_cast<std::size_t>(focus)]:std::string{};} bool blocked=false,frameReady=false; std::vector<GuiRect> targets,disabled;
#if defined(SYSPULSE_GUI_CAIRO)
    cairo_surface_t* surface=nullptr; cairo_t* context=nullptr;
#if defined(SYSPULSE_GUI_PANGO)
    PangoLayout* layout=nullptr; std::array<PangoFontDescription*,3> fonts{};
    void shaped(const std::string& value,double size,bool bold)const{const auto i=size>=26?2u:bold?1u:0u;pango_layout_set_font_description(layout,fonts[i]);auto str=printable(value);pango_layout_set_text(layout,str.c_str(),static_cast<int>(str.size()));}
    void shapedText(int x,int y,const std::string& value,double size,bool bold){shaped(value,size,bold);cairo_move_to(context,x+origin,y-pango_layout_get_baseline(layout)/1024.0);pango_cairo_show_layout(context,layout);}
#endif
    std::map<unsigned long,std::array<double,3>> colors;
    void font(double size,bool bold)const {cairo_select_font_face(context,"sans-serif",CAIRO_FONT_SLANT_NORMAL,bold?CAIRO_FONT_WEIGHT_BOLD:CAIRO_FONT_WEIGHT_NORMAL);cairo_set_font_size(context,size);}
    void source(unsigned long pixel){const auto it=colors.find(pixel);const auto rgb=it==colors.end()?std::array<double,3>{0,0,0}:it->second;cairo_set_source_rgb(context,rgb[0],rgb[1],rgb[2]);}
    // Never feed malformed UTF-8 or invisible control characters to text shaping.
    static std::string printable(const std::string& v){return displayUtf8(v);}
#endif
    Canvas(Display* display,Window win,GC context_,int scr,XFontStruct* font_,XFontStruct* bold):d(display),w(win),gc(context_),screen(scr),normal(font_),heading(bold){}
    void endFrame(){
#if defined(SYSPULSE_GUI_CAIRO)
        #if defined(SYSPULSE_GUI_PANGO)
        if(layout){g_object_unref(layout);layout=nullptr;}for(auto*& f:fonts)if(f){pango_font_description_free(f);f=nullptr;}
#endif
        if(context){cairo_destroy(context);context=nullptr;}if(surface){cairo_surface_flush(surface);cairo_surface_destroy(surface);surface=nullptr;}
#endif
    }
    void flushFrame(){
#if defined(SYSPULSE_GUI_CAIRO)
        if(surface)cairo_surface_flush(surface);
#endif
    }
    void beginFrame(Drawable target,int width,int height,int requestedScale){
#if defined(SYSPULSE_GUI_CAIRO)
        if(context&&w==target&&scale==requestedScale&&cairo_status(context)==CAIRO_STATUS_SUCCESS)return;
#endif
        endFrame();w=target;scale=requestedScale;
#if defined(SYSPULSE_GUI_CAIRO)
        surface=cairo_xlib_surface_create(d,target,DefaultVisual(d,screen),width,height);
        if(surface&&cairo_surface_status(surface)==CAIRO_STATUS_SUCCESS){context=cairo_create(surface);if(cairo_status(context)!=CAIRO_STATUS_SUCCESS)endFrame();else cairo_scale(context,scale/100.0,scale/100.0);}else endFrame();
#if defined(SYSPULSE_GUI_PANGO)
        if(context){layout=pango_cairo_create_layout(context);for(unsigned i=0;i<fonts.size();++i){fonts[i]=pango_font_description_from_string(i?"Sans Semi-Bold":"Sans");pango_font_description_set_absolute_size(fonts[i],(i==2?26:i==1?18:14)*1024.0);}}
#endif
#else
        (void)width;(void)height;
#endif
    }
    unsigned long color(const char* hex){XColor actual{},exact{};if(!XAllocNamedColor(d,DefaultColormap(d,screen),hex,&actual,&exact))return BlackPixel(d,screen);
#if defined(SYSPULSE_GUI_CAIRO)
        colors[actual.pixel]={actual.red/65535.0,actual.green/65535.0,actual.blue/65535.0};
#endif
        return actual.pixel;}
    void applyTheme(){
        const char* gtk=std::getenv("GTK_THEME");std::string system=gtk?gtk:"";
        std::transform(system.begin(),system.end(),system.begin(),[](unsigned char ch){return static_cast<char>(std::tolower(ch));});
        dark=theme==Theme::Dark||(theme==Theme::System&&system.find("dark")!=std::string::npos);
        background=color(dark?"#101b2c":"#f6f8fb");backdropEnd=color(dark?"#21364d":"#eef2f7");
        card=color(dark?"#1d2a3d":"#ffffff");ink=color(dark?"#edf3fc":"#142336");muted=color(dark?"#aabbd0":"#506079");
        accent=color("#c8102e");accentHover=color("#a8112f");white=color("#ffffff");line=color(dark?"#3a5069":"#dce3eb");
        green=color(dark?"#6be1b0":"#147d43");soft=color(dark?"#24364b":"#edf3fa");selected=color(dark?"#492c40":"#fbe9ed");
        blue=color(dark?"#8bbcff":"#2469bf");purple=color(dark?"#c5a3ff":"#8244ba");disabledInk=color(dark?"#a0adc0":"#687789");
        danger=color(dark?"#ff9bae":"#a91030");warning=color(dark?"#f6cc86":"#805315");focusFill=color(dark?"#2a465f":"#e4efff");
        shadow=color(dark?"#142033":"#cfdeed");hover=color(dark?"#314761":"#e8f1fa");heroEnd=color(dark?"#293d56":"#f5f8fc");sidebarTone=color(dark?"#162437":"#f8fafc");
        // Semantic icon colors, independent of status; preserve crimson selection.
        const char* lightInk[]={"#315fa8","#0e7490","#6d43a4","#98601b","#93601a","#285c9d","#475569","#08796d","#a03b63","#405d85","#6941a5"};
        const char* lightFill[]={"#e5edfc","#ddf4fa","#efe8fc","#fff2dc","#fff3dc","#e4edfa","#e9eef5","#dcf3ed","#fae7ef","#e7eef8","#eee7fa"};
        const char* darkInk[]={"#a5c5ff","#87d9e9","#c9afff","#f2c583","#f5c87f","#a1c8ff","#c7d5e6","#86dec8","#f6aecb","#b7cbea","#d2baff"};
        const char* darkFill[]={"#2a4163","#204552","#40365e","#4c3e2b","#4d3f2a","#2a4261","#354357","#244b44","#52364a","#35465f","#40365e"};
        for(std::size_t i=0;i<iconInk.size();++i){iconInk[i]=color(dark?darkInk[i]:lightInk[i]);iconFill[i]=color(dark?darkFill[i]:lightFill[i]);}
    }
    void cycleTheme(){theme=theme==Theme::System?Theme::Light:theme==Theme::Light?Theme::Dark:Theme::System;applyTheme();}
    std::string themeLabel()const{return theme==Theme::System?"Auto":theme==Theme::Light?"Light":"Dark";}
    int textWidth(const std::string& value,bool large=false)const{
#if defined(SYSPULSE_GUI_CAIRO)
        #if defined(SYSPULSE_GUI_PANGO)
        if(layout){shaped(value,large?18:14,large);int w0=0;pango_layout_get_pixel_size(layout,&w0,nullptr);return w0;}
#endif
        if(context){font(large?18:14,large);cairo_text_extents_t ext{};cairo_text_extents(context,printable(value).c_str(),&ext);return static_cast<int>(std::ceil(std::max(ext.x_advance,ext.x_bearing+ext.width)));}
#endif
        auto* f=large&&heading?heading:normal;return f?XTextWidth(f,value.c_str(),static_cast<int>(value.size())):static_cast<int>(value.size())*6;
    }
    void rect(int x,int y,int width,int height,unsigned long pixel){if(width<=0||height<=0)return;
#if defined(SYSPULSE_GUI_CAIRO)
        if(context){source(pixel);cairo_rectangle(context,x+origin,y,width,height);cairo_fill(context);return;}
#endif
        XSetForeground(d,gc,pixel);XFillRectangle(d,w,gc,x+origin,y,width,height);}
    void stroke(int x,int y,int width,int height,unsigned long pixel){if(width<=0||height<=0)return;
#if defined(SYSPULSE_GUI_CAIRO)
        if(context){source(pixel);cairo_set_line_width(context,1.5);cairo_rectangle(context,x+origin+0.5,y+0.5,width-1,height-1);cairo_stroke(context);return;}
#endif
        XSetForeground(d,gc,pixel);XDrawRectangle(d,w,gc,x+origin,y,width-1,height-1);}
    void rounded(int x,int y,int width,int height,unsigned long pixel,int radius=8){if(width<=0||height<=0)return;const int r=std::min({radius,width/2,height/2});if(r<2){rect(x,y,width,height,pixel);return;}
#if defined(SYSPULSE_GUI_CAIRO)
        if(context){const double pi=3.14159265358979323846;const double left=x+origin,right=left+width,bottom=y+height;source(pixel);cairo_new_path(context);cairo_arc(context,right-r,y+r,r,-pi/2,0);cairo_arc(context,right-r,bottom-r,r,0,pi/2);cairo_arc(context,left+r,bottom-r,r,pi/2,pi);cairo_arc(context,left+r,y+r,r,pi,3*pi/2);cairo_close_path(context);cairo_fill(context);return;}
#endif
        XSetForeground(d,gc,pixel);x+=origin;XFillRectangle(d,w,gc,x+r,y,width-2*r,height);XFillRectangle(d,w,gc,x,y+r,width,height-2*r);for(int i=0;i<4;++i)XFillArc(d,w,gc,x+(i%2)*(width-2*r),y+(i/2)*(height-2*r),2*r,2*r,0,360*64);}
    void gradient(int x,int y,int width,int height,unsigned long first,unsigned long last,int radius=0){
        if(width<=0||height<=0)return;
#if defined(SYSPULSE_GUI_CAIRO)
        if(context){cairo_save(context);if(radius>0){const double pi=3.14159265358979323846;const double l=x+origin,r=l+width,b=y+height;const int a=std::min({radius,width/2,height/2});cairo_new_path(context);cairo_arc(context,r-a,y+a,a,-pi/2,0);cairo_arc(context,r-a,b-a,a,0,pi/2);cairo_arc(context,l+a,b-a,a,pi/2,pi);cairo_arc(context,l+a,y+a,a,pi,3*pi/2);cairo_close_path(context);cairo_clip(context);}
            auto* pat=cairo_pattern_create_linear(x+origin,y,x+origin+width,y+height);const auto a=colors.at(first),b=colors.at(last);cairo_pattern_add_color_stop_rgba(pat,0,a[0],a[1],a[2],1);cairo_pattern_add_color_stop_rgba(pat,1,b[0],b[1],b[2],1);cairo_set_source(context,pat);cairo_rectangle(context,x+origin,y,width,height);cairo_fill(context);cairo_pattern_destroy(pat);cairo_restore(context);return;}
#endif
        (void)last;rounded(x,y,width,height,first,radius);
    }
    void backdrop(int width,int height){
        if(!artwork){rect(0,0,width,height,background);return;}
        gradient(0,0,width,height,background,backdropEnd);
#if defined(SYSPULSE_GUI_CAIRO)
        if(context){const double w0=width,h0=height;auto* glow=cairo_pattern_create_radial(.88*w0,.11*h0,0,.88*w0,.11*h0,.72*w0);cairo_pattern_add_color_stop_rgba(glow,0,.59,.74,.92,dark?.13:.16);cairo_pattern_add_color_stop_rgba(glow,1,.59,.74,.92,0);cairo_set_source(context,glow);cairo_rectangle(context,0,0,w0,h0);cairo_fill(context);cairo_pattern_destroy(glow);
            // Native translation of the preserved Fluent Backdrop ribbon (640x360).
            cairo_new_path(context);cairo_move_to(context,w0,h0*.011);cairo_curve_to(context,w0*.75,h0*.014,w0*.867,h0*.611,w0*.5,h0*.681);cairo_curve_to(context,w0*.281,h0*.722,w0*.195,h0*.931,0,h0);cairo_line_to(context,w0,h0);cairo_close_path(context);cairo_set_source_rgba(context,.61,.76,.91,dark?.10:.10);cairo_fill(context);
            cairo_new_path(context);cairo_move_to(context,w0,h0*.417);cairo_curve_to(context,w0*.789,h0*.333,w0*.797,h0*.833,w0*.445,h0*.931);cairo_line_to(context,w0*.289,h0);cairo_line_to(context,w0,h0);cairo_close_path(context);cairo_set_source_rgba(context,1,1,1,dark?.035:.15);cairo_fill(context);}
#endif
    }
    void panel(int x,int y,int width,int height){if(width<=0||height<=0)return;rounded(x,y,width,height,line,9);rounded(x+1,y+1,width-2,height-2,card,8);}
    void hero(int x,int y,int width,int height){panel(x,y,width,height);gradient(x+1,y+1,width-2,height-2,card,heroEnd,11);}
    void badge(int x,int y,int width,int height,unsigned long tone){rounded(x,y,width,height,soft,7);rounded(x+4,y+4,3,height-8,tone,2);}
    void graphArea(int x0,int y0,int x1,int y1,int bottom,unsigned long tone){
#if defined(SYSPULSE_GUI_CAIRO)
        if(context){const auto a=colors.at(tone);cairo_new_path(context);cairo_move_to(context,x0+origin,bottom);cairo_line_to(context,x0+origin,y0);cairo_line_to(context,x1+origin,y1);cairo_line_to(context,x1+origin,bottom);cairo_close_path(context);cairo_set_source_rgba(context,a[0],a[1],a[2],dark?.16:.11);cairo_fill(context);}
#else
        (void)x0;(void)y0;(void)x1;(void)y1;(void)bottom;(void)tone;
#endif
    }
    void drawLine(int x,int y,int x2,int y2,unsigned long pixel){
#if defined(SYSPULSE_GUI_CAIRO)
        if(context){source(pixel);cairo_set_line_width(context,1.0);cairo_move_to(context,x+origin+0.5,y+0.5);cairo_line_to(context,x2+origin+0.5,y2+0.5);cairo_stroke(context);return;}
#endif
        XSetForeground(d,gc,pixel);XDrawLine(d,w,gc,x+origin,y,x2+origin,y2);}
    void text(int x,int y,const std::string& value,unsigned long pixel,bool large=false){
#if defined(SYSPULSE_GUI_CAIRO)
        #if defined(SYSPULSE_GUI_PANGO)
        if(layout){source(pixel);shapedText(x,y,value,large?18:14,large);return;}
#endif
        if(context){font(large?18:14,large);source(pixel);cairo_move_to(context,x+origin,y);cairo_show_text(context,printable(value).c_str());return;}
#endif
        auto* f=large&&heading?heading:normal;if(f)XSetFont(d,gc,f->fid);XSetForeground(d,gc,pixel);XDrawString(d,w,gc,x+origin,y,value.c_str(),static_cast<int>(value.size()));}
    // Native shaped caret and selection, clipped to the field; no display markers enter the actual value.
    bool editorText(int x,int y,int width,const std::string& value,const GuiEditor& editor){
#if defined(SYSPULSE_GUI_CAIRO) && defined(SYSPULSE_GUI_PANGO)
        if(context&&layout&&width>4&&visibleUtf8(value)){
            shaped(value,14,false);const auto pos=std::min(editor.cursor,value.size());PangoRectangle cursor{},weak{};
            pango_layout_get_cursor_pos(layout,static_cast<int>(pos),&cursor,&weak);
            int textW=0;pango_layout_get_pixel_size(layout,&textW,nullptr);const double cx=cursor.x/1024.0;
            const double scroll=std::clamp(cx-width+4.,0.,std::max(0.,static_cast<double>(textW-width+4)));
            const auto [lo,hi]=editor.selection();
            if(lo<hi&&hi<=value.size()){
                auto* attrs=pango_attr_list_new();auto* bg=pango_attr_background_new(0x2469,0x69bf,0xbfff);auto* fg=pango_attr_foreground_new(0xffff,0xffff,0xffff);
                for(auto* attr:{bg,fg}){attr->start_index=static_cast<unsigned>(lo);attr->end_index=static_cast<unsigned>(hi);pango_attr_list_insert(attrs,attr);}
                pango_layout_set_attributes(layout,attrs);pango_attr_list_unref(attrs);
            }
            cairo_save(context);cairo_rectangle(context,x+origin,y-20,width,25);cairo_clip(context);
            source(ink);cairo_move_to(context,x+origin-scroll,y-pango_layout_get_baseline(layout)/1024.0);pango_cairo_show_layout(context,layout);
            pango_layout_set_attributes(layout,nullptr);
            source(blue);cairo_rectangle(context,x+origin+cx-scroll,y-17,1.8,20);cairo_fill(context);
            if(weak.x!=cursor.x){source(muted);cairo_rectangle(context,x+origin+weak.x/1024.0-scroll,y-7,1.2,10);cairo_fill(context);}
            cairo_restore(context);return true;
        }
#else
        (void)x;(void)y;(void)width;(void)value;(void)editor;
#endif
        return false;
    }
    void title(int x,int y,const std::string& value){
#if defined(SYSPULSE_GUI_CAIRO)
        #if defined(SYSPULSE_GUI_PANGO)
        if(layout){source(ink);shapedText(x,y,value,26,true);return;}
#endif
        if(context){font(26,true);source(ink);cairo_move_to(context,x+origin,y);cairo_show_text(context,printable(value).c_str());return;}
#endif
        if(titleFont){XSetFont(d,gc,titleFont->fid);XSetForeground(d,gc,ink);XDrawString(d,w,gc,x+origin,y,value.c_str(),static_cast<int>(value.size()));}else text(x,y,value,ink,true);}
    void registerButton(int x,int y,int width,int height,bool enabled,const std::string& label){GuiRect r{x+origin,y,width,height};if(enabled){targets.push_back(r);targetLabels.push_back(label);}else disabled.push_back(r);}
    void clearTargets(){targets.clear();targetLabels.clear();disabled.clear();}
    void restoreFocus(const std::string& previous,bool review){focus=-1;const auto it=std::find(targetLabels.begin(),targetLabels.end(),previous);if(!previous.empty()&&it!=targetLabels.end()&&std::count(targetLabels.begin(),targetLabels.end(),previous)==1)focus=static_cast<int>(it-targetLabels.begin());else if(review&&!targets.empty())focus=static_cast<int>(targets.size()-1);}
    std::string beginModal(int scope){const auto previous=modalScope==scope?focusLabel():std::string{};modalScope=scope;origin=0;clearTargets();focus=-1;blocked=false;return previous;}
    void endModal(const std::string& previous,const std::string& fallback){restoreFocus(previous,false);if(focus<0)restoreFocus(fallback,false);focusRing();frameReady=true;XFlush(d);}
    bool modalField()const{return focusLabel().rfind("Input: ",0)==0;}
    void focusRing(){if(focus>=0&&static_cast<std::size_t>(focus)<targets.size()){const auto& r=targets[static_cast<std::size_t>(focus)];stroke(r.x-3,r.y-3,r.w+6,r.h+6,blue);stroke(r.x-1,r.y-1,r.w+2,r.h+2,blue);}}
};
std::string percent(const std::optional<double>& v){if(!v)return "Unavailable";char b[32];std::snprintf(b,sizeof b,"%.1f%%",*v);return b;}
std::string capacity(const std::optional<triage::Counters>& v){if(!v||!triage::valid(v))return "Unavailable";char b[64];std::snprintf(b,sizeof b,"%.1f GiB free",static_cast<double>(v->available)/1073741824.0);return b;}
const char* severity(triage::Severity s){switch(s){case triage::Severity::Unknown:return "UNKNOWN";case triage::Severity::Ok:return "OK";case triage::Severity::Info:return "INFO";case triage::Severity::Warning:return "REVIEW";case triage::Severity::Critical:return "CRITICAL";}return "UNKNOWN";}
struct UI {
    bool settingsPage=false; std::optional<LegacyPreferences> legacy;
    bool revokeAdminAfterJob=false,samplingPaused=false; int sampleSeconds=2,toolGroup=0,desktopGroup=0;
    std::optional<Operation> routineVerification;
    std::future<std::string> maintenanceChecking, serviceReading; std::string mutationUnit;
    std::future<bool> desktopKeeping;bool keepingTheme=false;
    std::future<PointerRepairExecution> pointerRestoring; std::optional<PointerRepair> pointerRestore;
    bool themeReversing=false; std::optional<ThemeRepair> themeInFlight;
    bool healthReading=false;
    std::future<DesktopRepairReview<ThemeRepair>> themeReviewing; std::future<ThemeRepairExecution> themeApplying;
    std::optional<ThemeRepair> themePlan,themeRestore; bool themeReviewCancelled=false;
    PerformanceView performanceView=PerformanceView::Summary; TransferHistory transferHistory;
    std::future<UpdateCheck> updateChecking; UpdateCheck updateCandidate;
    UpdateSchedule updateSchedule{UpdateSchedule::Clock::now()};
    bool autoWebResearch=automaticPublicResearchEnabled();
    bool autoUpdates=automaticUpdateEnabled(),automaticCheck=false,discardAutomatic=false;
    std::string updateStatus="Automatic checks are opt-in; no automatic installs."; std::string lastAdminStatus="Admin: locked";
    GuiPalette palette; GuiEditor taskEditor; std::array<GuiEditor,2> backupEditors;
    GuiEditor& backupEditor(){return backupEditors[static_cast<std::size_t>(backupField)];}
    LearningAction cacheAction=LearningAction::Thumbnails; LearningContext cacheContext=LearningContext::Unknown;
    bool hubPage=false,aiPage=false,reportFocus=false,reportSearchEditing=false; std::string reportSearch; GuiEditor reportEditor; DesktopLauncher desktop; std::string report,sharedReport,aiRequest,aiEvidence; ReportFormat sharedFormat=ReportFormat::Text; std::array<bool,12> available{};
    bool backupPage=false,backupEditing=false; int backupField=0; std::string backupSource,backupDestination,backupDigest; BackupReview backup; std::optional<CopyPlan> backupPlan; std::future<CopyOutcome> copying; History history{120};
    TaskView taskModel; std::vector<TaskRow> taskRows; TaskSort taskSort=TaskSort::Pid; std::string taskQuery; bool taskSearch=false,taskFrozen=false;
    std::future<StorageScan> scanning; bool scanPage=false,performancePage=false; std::optional<DeviceSample> deviceBaseline;std::vector<DeviceRate> deviceRows; std::vector<std::string> scanRows;
    std::future<std::string> smartReading;
    std::future<std::string> deepReading; std::future<std::string> aiLabWorker; bool adaptiveAiEnabled=true,aiLabAuto=false; std::chrono::steady_clock::time_point aiLabNext{},aiLabExpires{}; std::future<GuidedPointerTrial> pointerApplying; std::future<SymptomAcceptance> pointerRecording; std::optional<GuidedPointerTrial> completedPointerTrial; std::chrono::steady_clock::time_point symptomExpires; bool publicResearchReading=false,storagePreflightReading=false,aiReading=false;
    std::future<DesktopRepairReview<PointerRepair>> pointerReviewing;
    std::optional<PointerRepair> pointerPlan; bool pointerReviewCancelled=false;
    RepairReviewSession repairReview; RepairReviewSnapshot reviewView;
    bool reviewVisible=false,repairCatalog=false; std::size_t reviewPage=0,reviewSeen=0,reviewPages=1;
    std::string reviewAnswer;
    std::string repairHost;
    bool technologyFormVisible=false,applicationForm=false,technologyManager=false; unsigned technologyChoice=0; std::string technologyPath; GuiEditor technologyEditor;
    void closeTechnologyForm(){technologyFormVisible=false;applicationForm=false;technologyManager=false;technologyPath.clear();technologyEditor.reset(technologyPath);}
    bool recoveryFormVisible=false; RecoveryForm recoveryForm;
    void closeRecoveryForm(){recoveryFormVisible=false;recoveryForm.reset(RecoveryRoute::Initramfs);}
    bool openRecoveryFormReview(){
        if(!recoveryForm.valid())return false;
        const auto form=recoveryForm;
        if(!repairReview.start([this,form](std::istream& in,std::ostream& out){return runRecoveryForm(form,in,out,[this]{return repairReview.snapshot().cancelled;});}))return false;
        closeRecoveryForm();repairCatalog=false;repairHost.clear();reviewView=repairReview.snapshot();reviewVisible=true;reviewPage=reviewSeen=0;reviewPages=1;reviewAnswer.clear();return true;
    }
    bool openBackupReview(unsigned route){
        auto source=backupSource,workspace=backupDestination;
        if(!repairReview.start([route,source,workspace](std::istream& in,std::ostream& out){
            if(route==0||route==1)return runDirectoryBackup(source,workspace,route==1,in,out);
            if(route==2){out<<"Back up native preferences and recovery records? Type BACKUP APP: "<<std::flush;for(char c:std::string_view("BACKUP APP\n"))if(in.get()!=c)return 2;std::string receipt;bool ok=backupApplicationState(receipt);out<<(ok?"Verified app backup: "+receipt:"Application state backup failed.")<<'\n';return ok?0:4;}
            if(route==4||route==5)return runAppPreferenceRestore(source,route==5,in,out);
            return runSystemSnapshot(in,out);
        }))return false;
        reviewView=repairReview.snapshot();reviewVisible=true;reviewPage=reviewSeen=0;reviewPages=1;reviewAnswer.clear();return true;
    }
    bool openRepairRoute(unsigned route){
        if(route>11||(route==9&&!validDnsHost(repairHost))||(route==10&&!validUsbPort(repairHost)))return false;
        const auto host=repairHost;
        if(!repairReview.start([route,host](std::istream& in,std::ostream& out){
            switch(route){case 0:return runSystemMaintenanceCycle(in,out);case 1:return runAutonomousPackageRepair(in,out);case 2:return runAutonomousRepair(in,out);case 9:return runDnsRecovery(host,in,out);case 10:return runUsbPowerRecovery(host,in,out);case 11:out<<usbPowerInventory();return out?0:1;default:{constexpr std::array<const char*,6> symptoms{"graphics-compositor","pointer","theme","keyboard-slow","keyboard-bounce","keyboard-sticky"};return runMaintenanceCycle(symptoms[route-3],in,out);}}
        }))return false;
        repairCatalog=false;repairHost.clear();reviewView=repairReview.snapshot();reviewVisible=true;reviewPage=reviewSeen=0;reviewPages=1;reviewAnswer.clear();return true;
    }
    bool openRepairReview(bool graphics){return openRepairRoute(graphics?3:0);}
    bool submitReview(){if(!reviewVisible||!reviewView.waiting||reviewView.cancelled||reviewView.overflow||reviewSeen<reviewPages)return false;const bool ok=repairReview.submit(reviewView.request,reviewAnswer);reviewAnswer.clear();reviewSeen=0;return ok;}
    bool busy()const{return repairReview.active()||desktop.repairPassActive()||desktopKeeping.valid()||serviceReading.valid()||pointerRestoring.valid()||themeReviewing.valid()||themeApplying.valid()||maintenanceChecking.valid()||cacheApplying.valid()||pointerRecording.valid()||pointerReviewing.valid()||pointerApplying.valid()||deepReading.valid()||smartReading.valid()||job.active()||copying.valid()||scanning.valid()||(updateChecking.valid()&&!automaticCheck);}
    CacheReview cache; std::future<CleanResult> cacheApplying; ProcessReview process; CleanSummary summary; std::string message="Choose an action. Nothing runs automatically.";
    StartupReview startup; StartupInventory startupList; PackageAudit packages; std::optional<StartupEntry> startupSelected;
    bool failedServicesOnly=false;
    Operation serviceInventory()const{return failedServicesOnly?(systemServices?Operation::ListFailedSystemServices:Operation::ListFailedUserServices):(systemServices?Operation::ListSystemServices:Operation::ListServices);}
    bool tasks=false, startupPage=false, maintenancePage=false, toolsPage=false, advancedPage=false, systemServices=false, storagePage=false; std::vector<OfflineDevice> offlineList; std::optional<OfflineDevice> offlineSelected,offlineChecked,offlineTarget; bool offlineRevalidate=false, offlineFix=false; std::chrono::steady_clock::time_point offlineCheckedAt,serviceExpires; CompressionEvidence compression; bool trimPreview=false; int packagePreview=0; std::string packageToken; std::chrono::steady_clock::time_point packageExpires; std::chrono::steady_clock::time_point trimExpires; Job job; Operation operation=Operation::Audit; std::optional<Command> planned; std::chrono::steady_clock::time_point expires; std::vector<Service> services; std::optional<Service> selectedService; std::vector<std::string> output; bool serviceListFresh=false, cleanPreview=false; std::chrono::steady_clock::time_point previewExpires; std::size_t outputPage=0; int pending=0; std::size_t page=0; std::optional<Process> selected;
    bool closeAllowed()const{return !busy()&&!updateChecking.valid();}
    void requestAdminLock(){palette.close();if(repairReview.active()){repairReview.cancel();message="Repair approvals revoked; an in-flight operation may finish.";return;}if(desktop.repairPassActive()){message="Close the separate repair terminal to end its administrator session.";return;}if(themeReviewing.valid())themeReviewCancelled=true;if(pointerReviewing.valid())pointerReviewCancelled=true;if(pending){cancel();packagePreview=0;trimPreview=false;cleanPreview=false;offlineTarget.reset();offlineChecked.reset();}if(job.adminStatus().find("inspect outcome")!=std::string::npos){message="Inspect system state; close and reopen SysPulse before retrying.";return;}if(job.lockAdmin()){revokeAdminAfterJob=false;message="Administrator session locked.";}else if(job.active()){revokeAdminAfterJob=true;message="Administrator lock queued until the current operation finishes.";}}
    void cancel(){if(themeReviewing.valid())themeReviewCancelled=true;themePlan.reset();sharedReport.clear();sharedFormat=ReportFormat::Text;aiRequest.clear();aiEvidence.clear();if(pointerReviewing.valid())pointerReviewCancelled=true;pointerPlan.reset();backup.cancel();backupPlan.reset();pending=0;planned.reset();cache.cancel();process.cancel();startup.cancel();}
};
LearningContext contextFor(const HealthEvidence& h){if(h.rootBytes&&h.rootBytes->total&&h.rootBytes->available<=h.rootBytes->total&&static_cast<double>(h.rootBytes->available)/h.rootBytes->total<0.15)return LearningContext::Disk;if(h.memory&&h.memory->totalKiB&&h.memory->availableKiB<=h.memory->totalKiB&&static_cast<double>(h.memory->availableKiB)/h.memory->totalKiB<0.15)return LearningContext::Memory;if(!h.memory||!h.rootBytes||!h.memory->totalKiB||h.memory->availableKiB>h.memory->totalKiB||!h.rootBytes->total||h.rootBytes->available>h.rootBytes->total)return LearningContext::Unknown;return LearningContext::Normal;}
std::string learnedAdvice(LearningContext context,LearningAction action){const auto h=readLearningHistory();return h&&actionHistory(*h,context,action).demoted()?" History: repeated poor outcomes; manual review preferred.":"";}
std::string fitText(const Canvas& c,std::string text,int pixels,bool large=false){if(pixels<=0)return {};text=displayUtf8(text);if(c.textWidth(text,large)<=pixels)return text;if(c.textWidth("...",large)>pixels)return {};const auto bounds=guiGraphemes(text);std::size_t low=0,high=bounds.size()-1;while(low<high){const auto mid=low+(high-low+1)/2;if(c.textWidth(text.substr(0,bounds[mid])+"...",large)<=pixels)low=mid;else high=mid-1;}return text.substr(0,bounds[low])+"...";}
// Wrap display-only report text at grapheme boundaries; export retains exact original text.
constexpr int aiReportRows(int height,bool expanded){return DiagnosisLayout{0,height,expanded}.rows();}
std::vector<std::string> reportRows(const Canvas& c,const std::string& report,int pixels){
    std::vector<std::string> rows;std::istringstream in(report);std::string line;
    while(std::getline(in,line)){line=displayUtf8(line);if(line.empty()){rows.emplace_back();continue;}
        const auto bounds=guiGraphemes(line);std::size_t start=0;
        while(start+1<bounds.size()){
            std::size_t lo=start+1,hi=bounds.size()-1;
            while(lo<hi){const auto mid=lo+(hi-lo+1)/2;if(c.textWidth(line.substr(bounds[start],bounds[mid]-bounds[start]))<=pixels)lo=mid;else hi=mid-1;}
            if(lo+1<bounds.size()){for(std::size_t j=lo;j>start+1;--j)if(line[bounds[j]-1]==' '){lo=j;break;}}
            rows.push_back(line.substr(bounds[start],bounds[lo]-bounds[start]));start=lo;
        }
    }return rows;
}
std::vector<std::string> commandDisplayRows(const Canvas& c,const std::vector<std::string>& lines,int pixels){
    std::string text;for(const auto& line:lines){text+=line;text+='\n';}return reportRows(c,text,pixels);
}
// Logical-order editing indicator is never part of the exact byte review.
std::string editPreview(const Canvas& c,const std::string& value,const GuiEditor& editor,int pixels){
    const auto pos=std::min(editor.cursor,value.size());const auto bounds=guiGraphemes(value);
    const auto [lo,hi]=editor.selection();auto prefix=value.substr(0,pos),suffix=value.substr(pos);const std::string marker=lo==hi?"|":"[selection] |";
    bool clipped=false;for(auto b:bounds){if(c.textWidth(prefix+marker)<=std::max(0,pixels/2)||b>pos)break;prefix=value.substr(b,pos-b);clipped=b>0;}
    return fitText(c,(clipped?"...":"")+prefix+marker+suffix,pixels);
}
std::vector<std::string> reviewLines(const Canvas& c,const std::string& message,int width){for(unsigned char ch:message)if(ch<32||ch>=127)return {};std::vector<std::string> result;std::string line;for(char ch:message){if(c.textWidth(line+ch)>width){if(line.empty())return {};result.push_back(line);line.clear();}line+=ch;}if(!line.empty())result.push_back(line);for(const auto& row:result)if(c.textWidth(row)>width)return {};return result;}
void navIcon(Canvas&,GuiPage,int,int,unsigned long);
void iconBadge(Canvas& c,GuiPage page,int x,int y,int size,bool active=false,bool enabled=true){
    const auto i=static_cast<std::size_t>(page);
    c.rounded(x,y,size,size,!enabled?c.soft:active?c.accent:c.iconFill.at(i),7);
    navIcon(c,page,x+(size-19)/2,y+(size-19)/2,!enabled?c.disabledInk:active?c.white:c.iconInk.at(i));
}
GuiPage actionIcon(const std::string& label){
    std::string l=label;std::transform(l.begin(),l.end(),l.begin(),[](unsigned char ch){return static_cast<char>(std::tolower(ch));});
    if(l.find("network")!=l.npos||l.find("wi-fi")!=l.npos||l.find("power")!=l.npos||l.find("routing")!=l.npos||l.find("socket")!=l.npos)return GuiPage::Network;
    if(l.find("disk")!=l.npos||l.find("trim")!=l.npos||l.find("cache")!=l.npos||l.find("storage")!=l.npos||l.find("filesystem")!=l.npos)return GuiPage::Storage;
    if(l.find("package")!=l.npos||l.find("apt")!=l.npos||l.find("service")!=l.npos||l.find("repair")!=l.npos||l.find("dependenc")!=l.npos)return GuiPage::Services;
    if(l.find("task")!=l.npos||l.find("process")!=l.npos||l.find("sort")!=l.npos)return GuiPage::Processes;
    if(l.find("backup")!=l.npos||l.find("restore")!=l.npos||l.find("copy")!=l.npos)return GuiPage::Recovery;
    if(l.find("memory")!=l.npos||l.find("zswap")!=l.npos||l.find("ram")!=l.npos||l.find("performance")!=l.npos)return GuiPage::Performance;
    if(l.find("startup")!=l.npos||l.find("boot")!=l.npos)return GuiPage::Startup;
    if(l.find("report")!=l.npos||l.find("status")!=l.npos||l.find("audit")!=l.npos||l.find("health")!=l.npos||l.find("evidence")!=l.npos)return GuiPage::Reports;
    return GuiPage::SystemTools;
}
void button(Canvas& c,int x,int y,int w,const std::string& label,bool primary=false,bool enabled=true){
    if(w<=0)return;
    enabled=enabled&&!c.blocked;
    const bool over=enabled&&c.hot(x,y,w,30);if(over)c.hoverLabel=label;
    const auto fg=!enabled?c.disabledInk:primary?c.white:c.ink;
    const bool check=label.rfind("[x] ",0)==0||label.rfind("[ ] ",0)==0;
    c.rounded(x,y,w,30,enabled&&primary&&!check?(over?c.accentHover:c.accent):over?c.blue:c.line,7);
    if(!primary||!enabled||check)c.rounded(x+1,y+1,w-2,28,enabled?(over?c.hover:c.card):c.soft,6);
    if(check){const bool on=label[1]=='x';c.rounded(x+8,y+7,16,16,on&&enabled?c.accent:c.line,4);if(!on||!enabled)c.rounded(x+9,y+8,14,14,c.card,3);if(on){const auto tick=enabled?c.white:c.disabledInk;c.drawLine(x+12,y+15,x+15,y+18,tick);c.drawLine(x+15,y+18,x+21,y+11,tick);}c.text(x+32,y+20,fitText(c,label.substr(4),w-40),enabled?c.ink:c.disabledInk);}
    else{const auto shown=fitText(c,label,w-16);c.text(x+(w-c.textWidth(shown))/2,y+20,shown,fg);}
    c.registerButton(x,y,w,30,enabled,label);
}
void fieldFrame(Canvas& c,const GuiRect& r,bool active){c.rounded(r.x,r.y,r.w,r.h,active?c.blue:c.line,6);c.rounded(r.x+1,r.y+1,r.w-2,r.h-2,active?c.focusFill:c.card,5);}
void tile(Canvas& c,const GuiRect& r,const std::string& label,const std::string& description,GuiPage icon,bool primary=false,bool enabled=true){
    enabled=enabled&&!c.blocked;const bool over=enabled&&c.hot(r.x,r.y,r.w,r.h);if(over)c.hoverLabel=label+" | "+description;
    c.rounded(r.x,r.y,r.w,r.h,over?c.blue:primary?c.accent:c.line,10);c.rounded(r.x+1,r.y+1,r.w-2,r.h-2,over?c.hover:enabled?c.card:c.soft,9);
    iconBadge(c,icon,r.x+9,r.y+(r.h-32)/2,32,primary,enabled);
    c.text(r.x+50,r.y+19,fitText(c,label,r.w-60),enabled?c.ink:c.disabledInk);c.text(r.x+50,r.y+36,fitText(c,description,r.w-60),c.muted);
    c.registerButton(r.x,r.y,r.w,r.h,enabled,label);
}
std::string safeName(const std::string& s){return s.size()<=64?escapedPath(s):escapedPath(std::string_view(s).substr(0,64))+"...";}
GuiPage pageOf(const UI& ui){if(ui.performancePage)return GuiPage::Performance;if(ui.scanPage)return GuiPage::Storage;if(ui.hubPage)return ui.aiPage?GuiPage::AiRecovery:GuiPage::Reports;if(ui.backupPage)return GuiPage::Recovery;if(ui.storagePage)return GuiPage::Storage;if(ui.advancedPage)return GuiPage::Network;if(ui.toolsPage)return GuiPage::SystemTools;if(ui.maintenancePage)return GuiPage::Services;if(ui.startupPage)return GuiPage::Startup;if(ui.tasks)return GuiPage::Processes;return GuiPage::Overview;}
void navIcon(Canvas& c,GuiPage page,int x,int y,unsigned long color){
    const auto line=[&](int a,int b,int d,int e){c.drawLine(x+a,y+b,x+d,y+e,color);};
    const auto box=[&](int a,int b,int w,int h){c.stroke(x+a,y+b,w,h,color);};
    switch(page){
    case GuiPage::Overview:box(1,1,7,7);box(11,1,7,7);box(1,11,7,7);box(11,11,7,7);break;
    case GuiPage::Performance:line(0,10,4,10);line(4,10,7,2);line(7,2,11,17);line(11,17,14,8);line(14,8,18,8);break;
    case GuiPage::Processes:box(0,1,18,16);for(int i=0;i<3;++i){line(3,5+i*4,5,5+i*4);line(8,5+i*4,15,5+i*4);}break;
    case GuiPage::Storage:box(0,4,18,12);line(0,12,17,12);c.rect(x+13,y+13,2,2,color);break;
    case GuiPage::Startup:line(10,0,3,10);line(3,10,10,10);line(10,10,8,19);line(8,19,16,7);line(16,7,9,7);line(9,7,10,0);break;
    case GuiPage::Services:for(int i=0;i<3;++i){line(0,3+i*6,18,3+i*6);box(3+5*(i%2),1+i*6,4,5);}break;
    case GuiPage::SystemTools:line(2,16,11,7);line(4,18,13,9);line(11,7,11,2);line(11,2,15,0);line(15,0,14,5);line(14,5,18,4);line(18,4,18,8);line(18,8,13,9);line(2,16,4,18);break;
    case GuiPage::Network:box(6,0,7,6);box(0,12,7,6);box(12,12,7,6);line(9,6,9,9);line(3,9,15,9);line(3,9,3,12);line(15,9,15,12);break;
    case GuiPage::Recovery:box(1,4,17,13);line(5,4,5,1);line(5,1,14,1);line(14,1,14,4);line(9,7,9,14);line(6,11,9,14);line(9,14,12,11);break;
    case GuiPage::AiRecovery:box(3,3,12,12);for(int i:{5,9,13}){line(i,0,i,3);line(i,15,i,18);line(0,i,3,i);line(15,i,18,i);}box(7,7,4,4);break;
    case GuiPage::Reports:box(2,0,14,18);for(int i=0;i<3;++i)line(5,5+i*4,13,5+i*4);break;
    }
}
void sidebar(Canvas& c,const GuiLayout& l,int height,const UI& ui){
    if(!l.sidebar)return;
    c.rect(0,0,l.sidebar,height,c.sidebarTone);c.rect(l.sidebar-1,0,1,height,c.line);
    c.rounded(9,16,34,34,c.accent,9);c.drawLine(14,33,20,33,c.white);c.drawLine(20,33,24,24,c.white);c.drawLine(24,24,29,42,c.white);c.drawLine(29,42,33,31,c.white);c.drawLine(33,31,38,31,c.white);
    if(l.expanded()){c.text(56,31,"SysPulse",c.ink,true);const std::string_view build=SYSPULSE_BUILD_VERSION;const auto start=build.find("~native.r");const auto end=build.find('+',start==build.npos?0:start);const auto label=start!=build.npos&&end!=build.npos&&end>start+9?"XFCE / R"+std::string(build.substr(start+9,end-start-9))+" CANDIDATE":std::string("XFCE / CANDIDATE");c.text(56,47,fitText(c,label,166),c.muted);}
    for(std::size_t i=0;i<guiPages.size();++i){const auto y=l.navY(i);const auto& item=guiPages[i];if(l.expanded()&&(i==0||i==4||i==8))c.text(15,y-8,i==0?"WORKSPACE":i==4?"SYSTEM":"TOOLS",c.muted);
        bool active=!ui.settingsPage&&pageOf(ui)==item.page;const bool over=c.hot(8,y,l.sidebar-16,36)&&!ui.pending&&!ui.busy();if(over)c.hoverLabel=item.label;if(over&&!active)c.rounded(8,y,l.sidebar-16,36,c.hover,8);if(active){c.rounded(8,y,l.sidebar-16,36,c.selected,7);c.rect(8,y+7,3,22,c.accent);}
        iconBadge(c,item.page,12,y+4,28,active,!ui.busy()&&!ui.pending);if(l.expanded())c.text(50,y+23,item.label,active?(c.dark?c.white:c.accent):c.ink);
        c.registerButton(8,y,l.sidebar-16,36,!ui.busy()&&!ui.pending,item.label);
    }
    const int settingsY=height-62;const bool settingsHot=c.hot(8,settingsY,l.sidebar-16,34);if(ui.settingsPage||settingsHot)c.rounded(8,settingsY,l.sidebar-16,34,ui.settingsPage?c.selected:c.hover,7);iconBadge(c,GuiPage::SystemTools,12,settingsY+3,28,ui.settingsPage,!ui.pending&&!ui.busy());if(l.expanded()){c.text(50,settingsY+22,"Settings & help",c.ink);c.text(15,height-12,fitText(c,ui.job.adminStatus(),l.sidebar-30),c.muted);}c.registerButton(8,settingsY,l.sidebar-16,34,!ui.pending&&!ui.busy(),"Settings & help");if(settingsHot)c.hoverLabel="Settings & help";
}
std::string throughput(double rate){if(!std::isfinite(rate)||rate<0)return "Unavailable";char b[48];if(rate>=1048576.0)std::snprintf(b,sizeof b,"%.1f MiB/s",rate/1048576.0);else std::snprintf(b,sizeof b,"%.1f KiB/s",rate/1024.0);return b;}
const DeviceRate* displayDevice(const UI& ui,DeviceKind kind){for(const auto& r:ui.deviceRows)if(r.kind==kind){if(kind==DeviceKind::Disk&&(r.name.rfind("loop",0)==0||r.name.rfind("ram",0)==0||r.name.rfind("dm-",0)==0||r.name.rfind("zram",0)==0))continue;if(kind==DeviceKind::Network&&r.name=="lo")continue;return &r;}return nullptr;}
std::string memoryLabel(const HealthEvidence& health){if(!health.memory||!health.memory->totalKiB||health.memory->availableKiB>health.memory->totalKiB)return "Unavailable";const auto& m=*health.memory;char b[48];std::snprintf(b,sizeof b,"%.1f / %.1f GiB",static_cast<double>(m.totalKiB-m.availableKiB)/1048576.0,static_cast<double>(m.totalKiB)/1048576.0);return b;}
void historyCharts(Canvas& c,int width,int chartTop,int chartHeight,const History& history){
    if(chartHeight<48)return;
    const int half=(width-60)/2;c.panel(24,chartTop,half,chartHeight);c.panel(36+half,chartTop,half,chartHeight);
    auto graph=[&](int x,int w,const char* title,bool cpu){c.text(x+8,chartTop+15,fitText(c,std::string(title)+" | "+std::to_string(history.rows().size())+" samples",w-16),c.muted);if(chartHeight<48)return;const auto& rows=history.rows();const int y0=chartTop+28,h=chartHeight-42;for(int line=0;line<=4;++line){c.drawLine(x+44,y0+line*h/4,x+w-12,y0+line*h/4,c.line);if(chartHeight>=120)c.text(x+8,y0+line*h/4+4,std::to_string(100-25*line),c.muted);}int px=0,py=0;bool previous=false;for(std::size_t i=0;i<rows.size();++i){const auto v=cpu?rows[i].cpu:rows[i].memoryUsed;if(!v||!std::isfinite(*v)||*v<0||*v>100){previous=false;continue;}int xx=x+44+static_cast<int>(i)*std::max(1,w-56)/std::max(1,static_cast<int>(rows.size())-1),yy=y0+h-static_cast<int>(*v*h/100.0);if(previous){c.graphArea(px,py,xx,yy,y0+h,cpu?c.green:c.accent);c.drawLine(px,py,xx,yy,cpu?c.green:c.accent);}else c.rect(xx,yy,2,2,cpu?c.green:c.accent);px=xx;py=yy;previous=true;}};
    graph(24,half,"CPU history (0-100%)",true);graph(36+half,half,"Memory history (0-100%)",false);
}
std::vector<const DeviceRate*> detailDevices(const UI& ui,DeviceKind kind){
    std::vector<const DeviceRate*> result;for(const auto& r:ui.deviceRows){if(r.kind!=kind)continue;if(kind==DeviceKind::Disk&&(r.name.rfind("loop",0)==0||r.name.rfind("ram",0)==0||r.name.rfind("dm-",0)==0||r.name.rfind("zram",0)==0))continue;if(kind==DeviceKind::Network&&r.name=="lo")continue;result.push_back(&r);}return result;
}
std::size_t detailCount(const UI& ui,const std::optional<Rates>& rates,int width,int height){
    if(ui.performanceView==PerformanceView::Summary)return lastPage(std::max(rates?rates->cores.size():0,ui.deviceRows.size()),performanceRows(width,height))+1;
    if(ui.performanceView==PerformanceView::Cpu)return lastPage(rates?rates->cores.size():0,DetailLayout{width,height}.rows())+1;
    if(ui.performanceView==PerformanceView::Memory)return 1;
    return std::max<std::size_t>(1,detailDevices(ui,ui.performanceView==PerformanceView::Disk?DeviceKind::Disk:DeviceKind::Network).size());
}
void detailGraph(Canvas& c,int x,int y,int w,int h,const std::vector<std::optional<double>>& first,const std::vector<std::optional<double>>& second,double scale,unsigned long tone,unsigned long tone2){
    if(w<90||h<30)return;
    for(int i=0;i<=4;++i)c.drawLine(x,y+i*h/4,x+w,y+i*h/4,c.line);
    for(int i=0;i<=6;++i)c.drawLine(x+i*w/6,y,x+i*w/6,y+h,c.line);
    auto trace=[&](const std::vector<std::optional<double>>& points,unsigned long color,bool fill){bool prev=false;int px=0,py=0;for(std::size_t i=0;i<points.size();++i){if(!points[i]||!std::isfinite(*points[i])||*points[i]<0||*points[i]>scale){prev=false;continue;}const int xx=x+w-static_cast<int>((points.size()-1-i)*w/std::max<std::size_t>(29,points.size()-1)),yy=y+h-static_cast<int>(*points[i]/scale*h);if(prev){if(fill)c.graphArea(px,py,xx,yy,y+h,color);c.drawLine(px,py,xx,yy,color);}else c.rect(xx-1,yy-1,3,3,color);prev=true;px=xx;py=yy;}};
    trace(first,tone,true);trace(second,tone2,false);
}
void performanceDetail(Canvas& c,int width,int height,const std::optional<Rates>& rates,const HealthEvidence& health,const UI& ui){
    const DetailLayout l{width,height};const auto v=ui.performanceView;const bool cpu=v==PerformanceView::Cpu,mem=v==PerformanceView::Memory,disk=v==PerformanceView::Disk;const auto tone=cpu?c.green:mem?c.accent:disk?c.blue:c.purple;
    const int y=l.top(),x=38,gw=l.graphWidth(),sx=l.statX(),sw=l.statWidth();c.panel(24,y,width-48,l.panelHeight());
    const std::string name=cpu?"CPU utilization":mem?"Physical memory":disk?"Disk throughput":"Network throughput";c.text(x,y+24,name,c.ink,true);c.text(sx,y+24,fitText(c,ui.samplingPaused?"PAUSED":"LIVE DETAILS",sw),c.muted);
    std::vector<std::optional<double>> a,b;double scale=100;const DeviceRate* device=nullptr;std::string topLabel="100%",legend=cpu?"CPU usage": "Memory used";
    if(cpu||mem){for(const auto& r:ui.history.rows())a.push_back(cpu?r.cpu:r.memoryUsed);}else{const auto devices=detailDevices(ui,disk?DeviceKind::Disk:DeviceKind::Network);if(ui.page<devices.size())device=devices[ui.page];if(device){if(auto* points=ui.transferHistory.get(device->kind,device->name)){scale=transferScale(*points);for(const auto& p:*points){a.push_back(p.read);b.push_back(p.write);}}}topLabel=throughput(scale);legend=disk?"Read / Write":"Receive / Send";}
    c.text(x,y+43,fitText(c,topLabel+"  |  "+legend,gw),c.muted);const int graphY=y+50,graphH=l.graphHeight()-10;
    detailGraph(c,x+38,graphY,gw-38,graphH,a,b,scale,tone,c.green);
    for(int tick=0;tick<=4;++tick){const auto label=cpu||mem?std::to_string(100-tick*25):tick==4?"0":tick==2?"50%":tick==0?"100%":"";c.text(x,graphY+tick*graphH/4+4,label,c.muted);}

    c.text(x,y+l.graphHeight()+56,fitText(c,a.empty()?"Waiting for reliable samples":"Last "+std::to_string(a.size())+" samples | newest at right",gw),c.muted);
    if(cpu){const auto label=percent(rates?rates->cpu:std::nullopt);c.text(sx,y+48,fitText(c,label,sw,true),tone,true);if(rates){std::size_t n=0;for(const auto& r:rates->cores){if(n>=ui.page*static_cast<std::size_t>(l.rows())&&n<(ui.page+1)*static_cast<std::size_t>(l.rows())){const int yy=y+64+static_cast<int>(n-ui.page*l.rows())*24;const int bar=std::max(12,sw-110);c.text(sx,yy+10,fitText(c,r.first,45),c.muted);c.rounded(sx+48,yy+2,bar,8,c.soft,4);c.rounded(sx+48,yy+2,static_cast<int>(bar*std::clamp(r.second,0.,100.)/100),8,tone,4);c.text(sx+52+bar,yy+10,fitText(c,percent(r.second),sw-bar-52),c.ink);}++n;}}}
    else if(mem){c.text(sx,y+49,fitText(c,memoryLabel(health),sw,true),tone,true);if(health.memory){const auto& m=*health.memory;auto gib=[](std::uint64_t n){char buf[32];std::snprintf(buf,sizeof buf,"%.2f GiB",n/1048576.0);return std::string(buf);};c.text(sx,y+72,fitText(c,"Available: "+gib(m.availableKiB),sw),c.ink);c.text(sx,y+96,fitText(c,"Swap: "+(m.swapUsedKiB?gib(*m.swapUsedKiB):"Unknown"),sw),c.muted);if(l.panelHeight()>=190)c.text(sx,y+120,fitText(c,"Swap total: "+(m.swapTotalKiB?gib(*m.swapTotalKiB):"Unknown"),sw),c.muted);}else c.text(sx,y+73,"Memory unavailable",c.muted);}
    else if(device){c.text(sx,y+48,fitText(c,device->name,sw,true),tone,true);c.text(sx,y+72,fitText(c,(disk?"Read: ":"Receive: ")+throughput(device->readBytesPerSecond),sw),tone);c.text(sx,y+96,fitText(c,(disk?"Write: ":"Send: ")+throughput(device->writeBytesPerSecond),sw),c.green);}else c.text(sx,y+48,fitText(c,"No measured device",sw),c.muted);
    const auto count=detailCount(ui,rates,width,height);button(c,38,height-135,100,"Previous",false,ui.page>0);button(c,150,height-135,100,"Next",false,ui.page+1<count);c.text(262,height-115,fitText(c,"Page "+std::to_string(ui.page+1)+" / "+std::to_string(count)+"  |  Select same metric for summary",width-306),c.muted);
}
constexpr std::array<const char*,8> evidenceRoutes{"duplicate-verify","image-fingerprint","rescue-map","lynis-report","cleanerml-review","cleanerml-plan","ai-review-archive","filesystem-signature"};
constexpr std::array<const char*,8> evidenceLabels{"Find duplicates","SHA256 fingerprint","ddrescue map","Lynis report","CleanerML rule review","CleanerML digest review","AI qualification ZIP","Filesystem signature"};
void render(Canvas& c,int width,int height,const std::optional<Rates>& rates,const HealthEvidence& health,const Inspection& inventory,UI& ui){
    if(ui.technologyFormVisible){
        const auto previous=c.beginModal(ui.technologyManager?6:ui.applicationForm?1:2);c.backdrop(width,height);c.rect(0,0,width,4,c.accent);
        if(ui.technologyManager){
            const TechnologyManagerLayout m{width,height};const auto& ids=optionalTechnologyIds();
            c.title(28,42,"Open-source Technology Manager");c.text(28,68,fitText(c,"Select a tool. Preview, qualify, or open the separate reviewed maintenance wizard.",width-56),c.muted);
            c.panel(20,85,width-40,293);
            for(unsigned i=0;i<ids.size();++i){const auto r=m.choice(static_cast<int>(i));button(c,r.x,r.y,r.w,std::string(ids[i]),ui.technologyChoice==i);}
            const auto id=ids[ui.technologyChoice];const auto prerequisites=technologyQualificationPrerequisites(id);
            const auto detail=m.details();c.panel(detail.x,detail.y,detail.w,detail.h);
            const auto& catalog=technologyCatalog();const auto item=std::find_if(catalog.begin(),catalog.end(),[&](const auto& t){return id==t.id;});
            const auto package=technologyInstallPackage(id);
            c.text(34,detail.y+24,fitText(c,"Selected: "+std::string(id)+(item==catalog.end()?"":" | "+std::string(item->stage)),width-68,true),c.ink,true);
            if(item!=catalog.end())c.text(34,detail.y+46,fitText(c,item->purpose,width-68),c.muted);
            const auto present=std::count_if(prerequisites.begin(),prerequisites.end(),[](const auto& path){return adminTrustedExecutable(path);});
            const bool available=present==static_cast<std::ptrdiff_t>(prerequisites.size());
            const std::string presence=prerequisites.empty()?"No disposable fixture route for this tool.":"Trusted fixture prerequisites: "+std::to_string(present)+" / "+std::to_string(prerequisites.size())+(available?" present":" — missing or untrusted");
            c.text(34,detail.y+70,fitText(c,presence,width-68,true),prerequisites.empty()?c.muted:available?c.ink:c.warning,true);
            c.text(34,detail.y+92,fitText(c,package.empty()?"APT preview only; no managed installation handoff.":"Reviewed install package: "+std::string(package),width-68),c.ink);
            c.text(34,detail.y+114,fitText(c,"Presence is not qualification. Run a disposable fixture or review the private receipt in inventory.",width-68),c.muted);
            c.text(34,detail.y+136,fitText(c,"No device, user repository or cloud changes are made by a fixture.",width-68),c.muted);
            const char* actions[]={"Back","APT preview","Run fixture","Install review"};for(int i=0;i<4;++i){const auto r=m.action(i);button(c,r.x,r.y,r.w,actions[i],false,(i!=2||!prerequisites.empty())&&(i!=3||!technologyInstallPackage(id).empty()));}
            c.endModal(previous,"Back");return;
        }
        if(ui.applicationForm){c.title(28,42,"Application package review");c.text(28,68,fitText(c,"Exact Debian package name. Tab moves focus; Enter activates buttons; Escape goes back.",width-56),c.muted);c.panel(20,90,width-40,145);c.text(28,120,"Package name (example: vlc or firefox)",c.ink,true);fieldFrame(c,{28,138,width-56,36},previous.empty()||previous=="Input: package");c.registerButton(28,138,width-56,36,true,"Input: package");if(previous.empty()||previous=="Input: package"){if(!c.editorText(38,161,width-76,ui.technologyPath,ui.technologyEditor))c.text(38,161,editPreview(c,ui.technologyPath,ui.technologyEditor,width-76),c.ink);}else c.text(38,161,fitText(c,ui.technologyPath,width-76),c.ink);c.text(28,210,"Read-only APT simulation; possible user-data leftovers are not proof of ownership.",c.muted);button(c,28,height-40,160,"Back");button(c,200,height-40,190,"Review package",false,validApplicationPackage(ui.technologyPath));c.endModal(previous,"Input: package");return;}
        c.title(28,42,"Native technology evidence");c.text(28,68,"Read-only inspection. Tab moves focus; Enter activates buttons; Escape goes back.",c.muted);
        c.panel(20,83,width-40,170);c.panel(20,259,width-40,111);const int tw=(width-80)/2;for(unsigned i=0;i<evidenceLabels.size();++i)button(c,28+static_cast<int>(i%2)*(tw+24),90+42*static_cast<int>(i/2),tw,evidenceLabels[i],ui.technologyChoice==i);
        c.text(28,269,ui.technologyChoice==0?"Absolute directory path (nonrecursive)":"Absolute file path",c.ink,true);
        fieldFrame(c,{28,286,width-56,36},previous.empty()||previous=="Input: path");c.registerButton(28,286,width-56,36,true,"Input: path");
        if(previous.empty()||previous=="Input: path"){if(!c.editorText(38,309,width-76,ui.technologyPath,ui.technologyEditor))c.text(38,309,editPreview(c,ui.technologyPath,ui.technologyEditor,width-76),c.ink);}else c.text(38,309,fitText(c,ui.technologyPath,width-76),c.ink);
        const char* descriptions[]={"Up to 4096 entries; 64 MiB per file, 256 MiB total hashing.","SHA256 for a regular file up to 8 GiB; 60-second read budget.","Map coverage counters only; not image integrity or device identity.","Imported warning and suggestion counts; no security audit executed.","Restricted exact cache-file rule review; no deletion or path expansion.","Review exact cache-file SHA256 and size; no deletion or file content export.","Verify V2 qualification ZIP and show reported counts; no provider activation.","Native libblkid: identify a regular disk image; no mount or repair."};
        c.text(28,352,fitText(c,descriptions[ui.technologyChoice],width-56),c.muted);
        button(c,28,height-40,160,"Back");button(c,200,height-40,190,"Collect evidence",false,!ui.technologyPath.empty()&&ui.technologyPath.front()=='/');c.endModal(previous,"Input: path");return;
    }
    if(ui.recoveryFormVisible){
        const auto previous=c.beginModal(3);c.backdrop(width,height);c.rect(0,0,width,4,c.accent);
        const bool cloud=static_cast<unsigned>(ui.recoveryForm.route)>=static_cast<unsigned>(RecoveryRoute::CloudKey);
        c.title(28,42,cloud?"User-owned cloud backup (experimental)":"Boot and offline recovery");c.text(28,68,fitText(c,cloud?"Local authenticated encryption | direct Dropbox OAuth (experimental) | managed rclone adapter":"Offline recovery only. Private image transactions can replace a reviewed regular file; never a physical disk.",width-56),c.muted);
        static_assert(static_cast<int>(RecoveryRoute::CloudKey)==9&&static_cast<int>(RecoveryRoute::CloudAdapterMaintenance)==49);
        constexpr const char* names[]{"Initramfs","Driver indexes","GRUB rescue","Offline image","Stage boot file","Backup image","Restore image","Replace private image","Recover held image","Create key","Encrypt file","Restore file","Verify file","Upload","Fetch","Seal tree","Restore tree","Check account","New profile","Run due","Pause","Resume","Local timer","Restore local","Cloud grant","Cloud run","Revoke cloud","Cloud timer","Verify cloud","Connect Dropbox","Upload archive","Fetch archive","Enable schedule","Run schedule","Revoke schedule","Export timer","Verify remote","Reauthorize","Disconnect","Backup inventory","Verify snapshot","Restore snapshot","Export ticket","Restore ticket","Create delta","Restore delta","Upload delta","Fetch delta","Connect provider","Adapter maintenance"};
        const RecoverySelector selector{width,static_cast<int>(ui.recoveryForm.route)};
        c.panel(20,77,width-40,selector.field(0).y-85);
        if(cloud){constexpr const char* groups[]{"Encryption & files","Local / cloud schedules","Dropbox account","History & adapters"};for(int i=0;i<4;++i){const auto r=selector.tab(i);button(c,r.x,r.y,r.w,groups[i],selector.group()==i);}}
        for(int i=0;i<selector.count(selector.group());++i){const auto r=selector.button(i);const int route=selector.first(selector.group())+i;button(c,r.x,r.y,r.w,names[route],route==selector.route);}
        for(std::size_t i=0;i<ui.recoveryForm.count();++i){const auto r=selector.field(static_cast<int>(i));c.text(28,r.y+20,fitText(c,ui.recoveryForm.label(i),r.x-44),c.ink);const auto name="Input: "+std::to_string(i);const bool active=(previous.empty()&&ui.recoveryForm.selected==i)||previous==name;fieldFrame(c,r,active);c.registerButton(r.x,r.y,r.w,r.h,true,name);auto value=ui.recoveryForm.values[i];if(active)value+="|";c.text(r.x+8,r.y+20,fitText(c,value,r.w-16),c.ink);}
        c.text(28,height-86,fitText(c,cloud?"Tree limit 1 GiB; rclone 256 MiB. Delta requires exact full base; R137 Dropbox live qualified; newer features preview.":"Use absolute workspace paths and simple .img names for transactions. Tab selects fields and actions; Enter activates a focused button.",width-56),c.muted);
        button(c,28,height-40,160,"Back");button(c,200,height-40,190,cloud?"Review cloud action":"Review recovery",false,ui.recoveryForm.valid());c.endModal(previous,ui.recoveryForm.count()?"Input: "+std::to_string(ui.recoveryForm.selected):"Back");return;
    }
    if(ui.repairCatalog){
        const auto previous=c.beginModal(4);c.backdrop(width,height);c.rect(0,0,width,4,c.accent);
        c.title(28,42,"Repair catalog");c.text(28,68,"Choose a recovery route. Tab moves focus; Enter activates buttons; no action is authorized.",c.muted);
        constexpr std::array<const char*,9> names{"Coordinated system repair","Package recovery / pending record","Service recovery / pending record","Graphics compositor trial","Pointer configuration trial","GTK theme trial","Keyboard Slow Keys trial","Keyboard Bounce Keys trial","Keyboard Sticky Keys trial"};
        c.panel(20,90,width-40,274);c.panel(20,377,width-40,149);const int tileW=(width-80)/2;
        for(unsigned i=0;i<names.size();++i)button(c,28+static_cast<int>(i%2)*(tileW+24),100+static_cast<int>(i/2)*54,tileW,names[i]);
        c.text(28,394,"DNS hostname or USB topology port (e.g. 1-2.3); inspect USB inventory first",c.ink);
        fieldFrame(c,{28,409,width-56,32},previous.empty()||previous=="Input: host");c.registerButton(28,409,width-56,32,true,"Input: host");c.text(38,431,fitText(c,ui.repairHost.empty()?"Type hostname or USB port here":ui.repairHost+((previous.empty()||previous=="Input: host")?"|":""),width-80),c.ink);
        button(c,28,452,200,"Review DNS recovery",false,validDnsHost(ui.repairHost));
        button(c,240,452,200,"Review USB power",false,validUsbPort(ui.repairHost));
        button(c,452,452,160,"USB inventory");
        button(c,28,492,300,"Boot and offline recovery");c.text(340,512,fitText(c,"Experimental: incorrect offline targets can cause data loss.",width-368),c.dark?c.color("#ff9baf"):c.accent);
        button(c,28,height-40,160,"Back to diagnosis");c.endModal(previous,"Input: host");return;
    }
    if(ui.reviewVisible){
        const auto previous=c.beginModal(5);c.backdrop(width,height);c.rect(0,0,width,4,c.accent);
        c.title(28,42,"Maintenance and recovery review");
        c.text(28,68,fitText(c,"Native repair worker | explicit consent per operation | no AI execution authority",width-56),c.muted);
        c.panel(24,88,width-48,height-240);
        auto rows=reportRows(c,ui.reviewView.transcript,width-80);
        const auto per=static_cast<std::size_t>(std::max(1,(height-272)/19));
        ui.reviewPages=std::max<std::size_t>(1,(rows.size()+per-1)/per);
        ui.reviewPage=std::min(ui.reviewPage,ui.reviewPages-1);
        for(std::size_t i=0;i<per&&ui.reviewPage*per+i<rows.size();++i)c.text(40,111+static_cast<int>(i)*19,rows[ui.reviewPage*per+i],c.ink);
        if(ui.reviewView.waiting&&ui.reviewPage==ui.reviewSeen)++ui.reviewSeen;
        button(c,24,height-140,100,"Previous",false,ui.reviewPage>0);button(c,136,height-140,100,"Next page",false,ui.reviewPage+1<ui.reviewPages);
        c.text(250,height-120,"Page "+std::to_string(ui.reviewPage+1)+" / "+std::to_string(ui.reviewPages),c.muted);
        std::string status=ui.reviewView.overflow?"Review incomplete or unsafe output: further approvals blocked.":ui.reviewView.cancelled?"Cancelled: no further approvals; inspect any in-flight outcome.":ui.reviewView.waiting?"Read every page, type the exact response, then Tab to Submit and activate it.":ui.reviewView.running?"Collecting evidence or executing a reviewed operation. Keep open.":"Worker finished (exit "+std::to_string(ui.reviewView.result)+"). Read the actual evidence; no symptom success assumed.";
        c.text(28,height-94,fitText(c,status,width-56),c.ink);
        fieldFrame(c,{28,height-80,width-56,30},ui.reviewView.waiting&&(previous.empty()||previous=="Input: response"));if(ui.reviewView.waiting&&!ui.reviewView.cancelled&&!ui.reviewView.overflow)c.registerButton(28,height-80,width-56,30,true,"Input: response");
        c.text(38,height-60,fitText(c,ui.reviewView.waiting?(ui.reviewAnswer.empty()?"Type exact response here (keyboard)":ui.reviewAnswer+((previous.empty()||previous=="Input: response")?"|":"")):"No response requested",width-76),ui.reviewView.waiting?c.ink:c.muted);
        button(c,28,height-40,190,"Submit exact response",true,ui.reviewView.waiting&&ui.reviewSeen>=ui.reviewPages&&!ui.reviewView.cancelled&&!ui.reviewView.overflow);
        button(c,230,height-40,180,ui.reviewView.running?"Cancel further actions":"Close review");
        c.endModal(previous,ui.reviewView.waiting&&!ui.reviewView.cancelled&&!ui.reviewView.overflow?"Input: response":ui.reviewView.running?"Cancel further actions":"Close review");return;
    }

    if(c.modalScope)c.focus=-1;
    c.modalScope=0;
    if(ui.palette.active()&&!ui.pending&&!ui.busy()){
        c.origin=0;c.clearTargets();c.focus=-1;c.blocked=true;
        c.backdrop(width,height);c.rect(0,0,width,4,c.accent);
        const PaletteLayout l(width,height);const auto& p=l.panel;const auto& f=l.field;
        if(p.w>0){
            c.panel(p.x,p.y,p.w,p.h);c.title(p.x+20,p.y+34,"Find a workspace");
            c.text(p.x+p.w-64,p.y+32,"Esc",c.muted);
            fieldFrame(c,f,true);
            const auto& query=ui.palette.query();std::string shown=query;
            while(!shown.empty()&&c.textWidth(shown+"|")>f.w-28)shown.erase(0,1);
            c.text(f.x+12,f.y+25,query.empty()?"Search CPU, services, backup...":shown+"|",query.empty()?c.muted:c.ink);
            const auto& hits=ui.palette.hits();
            if(hits.empty())c.text(p.x+24,l.rowTop+25,"No matching workspace. Try another term.",c.muted);
            for(std::size_t i=0;i<hits.size();++i){const auto r=l.row(i);const auto page=hits[i].page;const bool selected=i==ui.palette.selected();
                if(selected)c.rounded(r.x,r.y,r.w,r.h,c.selected,6);
                navIcon(c,page,r.x+12,r.y+8,selected?c.accent:c.muted);
                c.text(r.x+44,r.y+22,guiPages[static_cast<std::size_t>(page)].label,selected?c.danger:c.ink);
                c.text(r.x+r.w-48,r.y+22,"F"+std::to_string(static_cast<std::size_t>(page)+1),c.muted);
            }
            c.text(p.x+20,p.y+p.h-20,"Up / Down  |  Enter to open  |  Esc to cancel",c.muted);
        }
        c.frameReady=true;XFlush(c.d);return;
    }
    const GuiLayout layout(width);c.origin=0;c.hoverLabel.clear();const auto oldFocus=c.focusLabel();c.clearTargets();c.blocked=ui.pending||ui.busy();
    c.backdrop(width,height);c.rect(0,0,width,4,c.accent);sidebar(c,layout,height,ui);c.origin=layout.sidebar;width=layout.content;
    const int titleSpace=width-(width>=1020?456:width>=800?356:250);c.title(24,37,fitText(c,ui.settingsPage?"Settings & help":ui.scanPage?"Storage analysis":guiPages[static_cast<std::size_t>(pageOf(ui))].label,titleSpace*18/26,true));
    c.text(24,58,fitText(c,ui.pending?"Review the exact action before confirming.":"SysPulse / "+ui.job.adminStatus(),width-48),c.muted);
    if(!ui.scanPage){button(c,width-220,18,196,"Find tools   Ctrl+F",false,!ui.pending&&!ui.busy());if(width>=800)button(c,width-326,18,96,c.themeLabel()+"  F11",false,!ui.pending&&!ui.busy());if(width>=1020)button(c,width-426,18,90,c.artwork?"Art: On":"Art: Off",false,!ui.pending&&!ui.busy());}
    if(ui.settingsPage){
        c.panel(24,76,width-48,118);c.text(40,102,"SysPulse - Native XFCE Edition",c.ink,true);
        c.text(40,126,fitText(c,std::string("Build: ")+SYSPULSE_BUILD_VERSION,width-80),c.muted);
        c.text(40,149,fitText(c,"Package: syspulse-native-preview | Separate native update channel",width-80),c.muted);
        c.text(40,174,fitText(c,"Legacy installation stays available until authenticated migration is accepted.",width-80),c.muted);
        c.panel(24,206,width-48,111);c.text(40,232,"Appearance",c.ink,true);
        const int half=(width-96)/2;button(c,40,248,half,"Theme: "+c.themeLabel());button(c,56+half,248,half,c.artwork?"Background art: On":"Background art: Off");
        c.text(40,301,fitText(c,"Effective scale: "+std::to_string(c.scale)+"% (fits display)",half-8),c.muted);
#if defined(SYSPULSE_GUI_CAIRO)
        button(c,56+half,282,half,"UI scale: "+(c.scalePreference?std::to_string(c.scalePreference)+"%":"Auto"));
#else
        button(c,56+half,282,half,"UI scale: 100%",false,false);
#endif
        c.panel(24,321,width-48,169);c.text(40,347,"Legacy preferences",c.ink,true);
        const auto yesno=[](const std::optional<bool>& v){return !v?"Not set":*v?"On":"Off";};
        c.text(40,372,fitText(c,ui.legacy?std::string("Legacy artwork: ")+yesno(ui.legacy->artwork)+" | Signed auto-check: "+yesno(ui.legacy->automaticSignedCheck):"No readable legacy settings at the standard account location.",width-80),c.muted);
        c.text(40,394,fitText(c,ui.legacy?"Legacy channel: "+(ui.legacy->channel.empty()?std::string("Not set"):ui.legacy->channel):"Refresh after restoring your original settings.",width-80),c.muted);
        button(c,40,406,half,"Refresh legacy settings");button(c,56+half,406,half,ui.legacy&&ui.legacy->artwork?std::string("Import artwork: ")+(*ui.legacy->artwork?"On":"Off"):"Import artwork",true,ui.legacy&&ui.legacy->artwork.has_value());
        c.text(40,461,fitText(c,"No automatic transfer of update consent, keys, receipts or channels.",width-80),c.muted);
        button(c,40,502,half,"Open signed update controls");button(c,56+half,502,half,"Return to overview");
        c.panel(24,height-68,width-48,60);c.text(36,height-46,fitText(c,ui.message,width-72),c.ink);c.text(36,height-20,fitText(c,oldFocus.empty()?"Ctrl+F: find | Ctrl+L: lock admin | F11: theme | F12: artwork":"Keyboard: "+oldFocus+" | Enter to select",width-72),c.muted);
        c.origin=0;c.restoreFocus(oldFocus,false);c.focusRing();c.frameReady=true;XFlush(c.d);return;
    }
    c.hero(24,76,width-48,69);c.rect(25,86,3,43,c.accent);
    c.text(40,99,ui.scanPage?"Scoped storage evidence":ui.performancePage?"Live resource observatory":ui.tasks?"Process controls":ui.startupPage?"Startup controls":ui.maintenancePage?"Maintenance workspace":ui.backupPage?"Recovery tools":ui.hubPage?(ui.aiPage?"Guided diagnosis and recovery":"Local desktop and reports"):ui.samplingPaused?"Monitoring paused - frozen values":"System care - low-impact monitoring (5s)",c.ink,true);const int bw=(width-80-30)/4;
    if(ui.scanPage)c.text(40,128,"Read-only inventory. Protected root scan returns aggregates only.",c.muted);else {
    const bool enabled=!ui.pending&&!ui.busy();
    if(pageOf(ui)==GuiPage::Overview){
        button(c,40,108,bw,width<780?"Analyze health":"Analyze system health",true,enabled);
        button(c,40+bw+10,108,bw,width<780?"Review cache":"Review cache cleanup",false,enabled);
        button(c,40+2*(bw+10),108,bw,"Task manager",false,enabled);
        button(c,40+3*(bw+10),108,bw,ui.samplingPaused?"Resume monitor":"Pause monitor",ui.samplingPaused,enabled);
    }else if(ui.performancePage){
        button(c,40,108,bw,ui.samplingPaused?"Resume sampling":"Pause sampling",true,enabled);button(c,40+bw+10,108,bw,"Sample: "+std::to_string(ui.sampleSeconds)+"s",false,enabled);button(c,40+2*(bw+10),108,bw,"Task manager",false,enabled);button(c,40+3*(bw+10),108,bw,ui.performanceView==PerformanceView::Summary?"Overview":"Resource summary",false,enabled);
    }else if(ui.hubPage&&ui.aiPage){
        button(c,40,108,bw,"Intelligent diagnosis",true,enabled);button(c,40+bw+10,108,bw,"Online opinions",false,enabled&&ui.adaptiveAiEnabled);button(c,40+2*(bw+10),108,bw,"Maintenance cycle",false,enabled);button(c,40+3*(bw+10),108,bw,"Repair catalog",false,enabled);
    }else if(ui.hubPage){
        button(c,40,108,bw,"Repair & optimize",false,enabled);button(c,40+bw+10,108,bw,"Diagnosis wizard",true,enabled);button(c,40+2*(bw+10),108,bw,"Web research",false,enabled);button(c,40+3*(bw+10),108,bw,ui.completedPointerTrial?"Record result":ui.pointerRestore?"Restore pointer":"Pointer repair",false,enabled);
    }else{
    button(c,40,108,bw,(ui.backupPage||ui.tasks||ui.startupPage||ui.maintenancePage||ui.hubPage||ui.performancePage)?"Overview":"Analyze cache",!ui.backupPage&&!ui.tasks&&!ui.startupPage&&!ui.maintenancePage&&!ui.hubPage&&!ui.performancePage,enabled);
    button(c,40+bw+10,108,bw,ui.backupPage?"Task manager":ui.storagePage?(width<780?"Services":"Package / services"):ui.advancedPage?(width<780?"Storage":"Storage / recovery"):ui.toolsPage?(width<780?"Network":"Network / power"):ui.maintenancePage?"System tools":ui.startupPage?"Review toggle":ui.tasks?"Review end task":"Task manager",false,enabled&&(!ui.tasks||taskReviewable(ui.taskRows,ui.selected,ui.taskFrozen))&&(!ui.startupPage||ui.startupSelected.has_value()));
    button(c,40+2*(bw+10),108,bw,"Startup / APT",false,enabled);
    button(c,40+3*(bw+10),108,bw,ui.maintenancePage&&!ui.toolsPage&&!ui.advancedPage&&!ui.storagePage?(width<780?"Refresh list":"Refresh services"):"Maintenance",false,enabled);}}
    if(ui.hubPage&&ui.aiPage){
        const DiagnosisLayout dl{width,height,ui.reportFocus};
        if(!ui.reportFocus){c.panel(24,153,width-48,222);
        const int stepW=(width-92)/2;
        const auto step=[&](int x,int y,const char* name,const char* detail,GuiPage icon){tile(c,{x,y,stepW,48},name,detail,icon);};
        step(38,167,"1  Intelligent diagnosis",width<800?"Local expert review":"Native expert review + opted-in web research",GuiPage::Overview);
        step(46+stepW,167,"2  Online opinions",width<800?"Optional AI; consent required":"Optional qualified AI; consent required",GuiPage::AiRecovery);
        step(38,223,"3  Review repairs","Choose a native recovery action",GuiPage::SystemTools);
        step(46+stepW,223,"4  Verify results",width<800?"Recheck current health":"Repeat diagnosis to check current health",GuiPage::Reports);
        c.text(38,294,fitText(c,"Public web queries send no machine details; optional, persistent consent.",width-76),c.muted);
        const int checkW=(width-92)/2;button(c,38,304,checkW,ui.adaptiveAiEnabled?"[x] Adaptive AI manager":"[ ] Adaptive AI manager",ui.adaptiveAiEnabled,!ui.busy()&&ui.aiRequest.empty());
        button(c,46+checkW,304,checkW,ui.autoWebResearch?"[x] Automatic web research":"[ ] Automatic web research",ui.autoWebResearch,!ui.busy()&&ui.aiRequest.empty());
        const int actionW=(width-108)/4;const bool ready=!ui.busy()&&ui.aiRequest.empty()&&!ui.report.empty();
        button(c,38,344,actionW,"Copy report",false,ready);button(c,46+actionW,344,actionW,"Copy AI log",false,ready&&ui.report.find("AI PROVIDER LOG (")!=std::string::npos);button(c,54+2*actionW,344,actionW,"Save report",false,ready);button(c,62+3*actionW,344,actionW,ui.aiLabAuto?"Stop AI lab":"Start AI lab",ui.aiLabAuto,ui.adaptiveAiEnabled&&!ui.busy()&&ui.aiRequest.empty());
        }
        c.panel(24,dl.top(),width-48,height-dl.top()-85);c.text(38,dl.top()+23,fitText(c,width<800?"Evidence":"Evidence and results",dl.search().x-50,true),c.ink,true);
        const auto search=dl.search();fieldFrame(c,search,ui.reportSearchEditing);const auto shown=ui.reportSearch.empty()?"Find text":ui.reportSearch;
        if(!ui.reportSearchEditing||!c.editorText(search.x+8,search.y+20,search.w-16,ui.reportSearch,ui.reportEditor))c.text(search.x+8,search.y+20,fitText(c,shown,search.w-16),ui.reportSearch.empty()?c.muted:c.ink);
        c.registerButton(search.x,search.y,search.w,search.h,!c.blocked,"Find report text");
        const auto next=dl.find();button(c,next.x,next.y,next.w,"Find next",false,!ui.reportSearch.empty()&&!ui.report.empty());
        const auto toggle=dl.toggle();button(c,toggle.x,toggle.y,toggle.w,ui.reportFocus?"Show actions":"Expand report");
        c.drawLine(38,dl.top()+41,width-38,dl.top()+41,c.line);
        const auto rows=reportRows(c,ui.report,width-76);const auto n=static_cast<std::size_t>(aiReportRows(height,ui.reportFocus));const auto pages=lastPage(rows.size(),n)+1;ui.outputPage=std::min(ui.outputPage,pages-1);
        for(std::size_t i=0;i<n&&ui.outputPage*n+i<rows.size();++i){const auto& row=rows[ui.outputPage*n+i];const auto y=dl.line()+static_cast<int>(i)*19;const auto tone=reportTone(row);if(tone!=ReportTone::Normal)c.rounded(32,y-14,width-64,18,tone==ReportTone::Critical?c.selected:c.soft,3);if(reportMatches(row,ui.reportSearch))c.rounded(32,y-14,width-64,18,c.focusFill,3);c.text(38,y,fitText(c,row,width-76),tone==ReportTone::Critical?c.danger:tone==ReportTone::Warning?c.warning:tone==ReportTone::Heading?c.blue:c.ink);}
        const auto prev=dl.previous(),nxt=dl.next();button(c,prev.x,prev.y,prev.w,"Previous",false,ui.outputPage>0);button(c,nxt.x,nxt.y,nxt.w,"Next",false,ui.outputPage+1<pages);
        c.text(278,height-100,"Page "+std::to_string(ui.outputPage+1)+" / "+std::to_string(pages),c.muted);
        const auto pdf=dl.pdf();button(c,pdf.x,pdf.y,pdf.w,"Export PDF",false,pdfReportAvailable()&&!ui.busy()&&ui.aiRequest.empty()&&!ui.report.empty());
    }else if(ui.hubPage){
        c.panel(24,153,width-48,282);button(c,38,154,188,ui.themeRestore?"Restore GTK theme":"GTK theme trial",false,!ui.busy());
        if(width>=680)button(c,234,154,std::min(180,width-580),"Repair pass",false,!ui.busy()&&!ui.desktop.repairPassActive());
        button(c,width-338,154,110,(ui.aiRequest.empty()||ui.report!=ui.aiEvidence)?"AI + web research":"Review & analyze",false,!ui.busy());
        button(c,width-220,154,182,ui.autoUpdates?"Auto-check: On":"Auto-check: Off",false);
        const ReportToolbar reports{width};
        const DesktopGrid grid{width,ui.desktopGroup};for(int i=0;i<2;++i){const auto r=grid.tab(i);button(c,r.x,r.y,r.w,i?"Power & system utilities":"Desktop configuration",i==ui.desktopGroup);}
        const GuiPage icons[]={GuiPage::SystemTools,GuiPage::Performance,GuiPage::SystemTools,GuiPage::SystemTools,GuiPage::Overview,GuiPage::Overview,GuiPage::Network,GuiPage::Startup,GuiPage::Storage,GuiPage::Recovery,GuiPage::Network,GuiPage::Storage};
        for(int i=0;i<6;++i){const int k=ui.desktopGroup*6+i;tile(c,grid.tile(i),desktopTools()[k].label,ui.available[k]?"Installed / open utility":"Utility not installed",icons[k],false,ui.available[k]);}
        const std::array<std::string,4> labels{{width<800?"Health report":"Refresh health report",width<800?"Save report":"Save to current folder","Boot timing","SMART report"}};for(int i=0;i<4;++i){const auto r=reports.button(i);button(c,r.x,r.y,r.w,labels[i],i==1,!ui.busy());}
        button(c,38,380,148,"Learning history");button(c,194,380,148,"Check updates",false,!ui.updateChecking.valid());button(c,350,380,148,"Review update",false,ui.updateCandidate.newer&&!ui.updateChecking.valid());button(c,506,380,96,"Lock admin",false,ui.job.adminStatus().find("session")!=std::string::npos);if(width>=810)button(c,610,380,162,"Graphics repair",false,!ui.busy()&&!ui.desktop.repairPassActive());if(width>=970)button(c,780,380,162,"Repair catalog",false,!ui.busy());
        c.text(38,425,fitText(c,ui.updateStatus+" | Ctrl+R: repair catalog",width-76),c.muted);
        c.panel(24,443,width-48,height-527);c.text(38,466,"Report",c.ink,true);const auto pdf=ReportToolbar{width}.pdf();button(c,pdf.x,pdf.y,pdf.w,"Export PDF",false,pdfReportAvailable()&&!ui.busy()&&ui.aiRequest.empty()&&!ui.report.empty());
        const auto rows=reportRows(c,ui.report,width-76);const auto nr=static_cast<std::size_t>(desktopReportRows(height));const auto pages=lastPage(rows.size(),nr)+1;ui.outputPage=std::min(ui.outputPage,pages-1);
        for(std::size_t i=0;i<nr&&ui.outputPage*nr+i<rows.size();++i)c.text(38,489+static_cast<int>(i)*19,rows[ui.outputPage*nr+i],c.ink);
        c.text(width-250,466,"Page "+std::to_string(ui.outputPage+1)+" / "+std::to_string(pages)+" | PgUp/PgDn",c.muted);
    }else if(ui.backupPage){
        c.panel(24,153,width-48,390);c.text(38,178,"Backup and restore protection",c.ink,true);
        c.text(38,202,fitText(c,"Critical package changes require app backup + fresh system restore point.",width-76),c.muted);
        c.text(38,224,fitText(c,"File copy: 64 MiB. User tree: regular files. Offline OS tree backup/rollback: root-only rescue CLI.",width-76),c.muted);c.text(38,535,fitText(c,"Experimental: verify backup and offline target before recovery.",width-76),c.dark?c.color("#ff9baf"):c.accent);
        auto field=[&](int y,const char* title,const std::string& value,int i){c.text(38,y,title,c.ink);fieldFrame(c,{38,y+10,width-76,31},ui.backupEditing&&ui.backupField==i);if(ui.backupEditing&&ui.backupField==i){if(!c.editorText(46,y+30,width-92,value,ui.backupEditor()))c.text(46,y+30,editPreview(c,value,ui.backupEditor(),width-92),c.ink);}else c.text(46,y+30,fitText(c,ui.pending==6?escapedPath(value):value,width-92),c.ink);c.registerButton(38,y+10,width-76,31,!c.blocked,title);};
        field(252,"Source absolute path",ui.backupSource,0);field(322,"New destination absolute path",ui.backupDestination,1);
        button(c,38,380,180,"Review copy",true);button(c,230,380,150,"Clear paths");
        constexpr const char* labels[]{"Backup tree","Restore tree","Disk image tools","Back up app state","OS restore point","Cloud backup","Open OS restore","Restore appearance","Restore UI scale"};
        const BackupGrid grid{width};for(int i=0;i<9;++i){const auto r=grid.button(i);button(c,r.x,r.y,r.w,labels[i],false,i==6?desktopAvailable(9):!ui.busy());}
        if(height>=760){c.panel(24,554,width-48,96);c.text(38,578,"Recovery safeguards",c.ink,true);c.text(38,604,fitText(c,"Verify backups independently; use separate healthy storage before recovery.",width-76),c.muted);}
        if(!ui.backupDigest.empty())c.text(38,height>=760?630:541,fitText(c,"SHA-256: "+ui.backupDigest,width-76),c.green);
    }else if(ui.scanPage){
        c.panel(24,153,width-48,height-238);c.text(38,176,"Read-only storage analysis",c.ink,true);
        button(c,38,188,160,"Scan home",true);button(c,208,188,160,"Back to storage");button(c,378,188,198,"Protected root scan");
        c.text(38,240,"Local report; hardlinks counted once, other mounts excluded.",c.muted);
        const auto n=static_cast<std::size_t>(homeScanRows(height));const auto last=lastPage(ui.scanRows.size(),n);ui.outputPage=std::min(ui.outputPage,last);
        for(std::size_t i=0;i<n&&ui.outputPage*n+i<ui.scanRows.size();++i){const int y=260+static_cast<int>(i)*19;if(i%2)c.rect(32,y-15,width-64,19,c.soft);c.text(38,y,fitText(c,ui.scanRows[ui.outputPage*n+i],width-76),c.ink);}
        button(c,38,height-116,100,"Previous",false,ui.outputPage>0);button(c,150,height-116,100,"Next",false,ui.outputPage<last);c.text(262,height-96,"Page "+std::to_string(ui.outputPage+1)+" / "+std::to_string(last+1),c.muted);
    }else if(ui.storagePage){
        c.panel(24,153,width-48,390);c.text(38,176,"Offline ext filesystem recovery",c.ink,true);
        const int mw=(width-100)/3;
        button(c,38,188,mw,"Refresh devices");button(c,46+mw,188,mw,"Check selected",false,ui.offlineSelected.has_value());button(c,54+2*mw,188,mw,"In-place repair held",false,false);
        c.text(38,239,"Only unmounted ext2/3/4 with unique UUID and device identity.",c.muted);
        if(ui.offlineList.empty())c.text(38,270,fitText(c,"No eligible offline volumes in current inventory.",width-76),c.muted);
        for(std::size_t i=0;i<5&&ui.page*5+i<ui.offlineList.size();++i){const auto& v=ui.offlineList[ui.page*5+i];int y=250+static_cast<int>(i)*25;if(i%2)c.rect(32,y,width-64,25,c.soft);if(ui.offlineSelected&&*ui.offlineSelected==v)c.rounded(32,y,width-64,25,c.selected,4);c.text(38,y+16,fitText(c,v.path+" | "+v.type+" | "+v.size+" B | "+v.majorMinor,width-76),c.ink);c.registerButton(32,y,width-64,25,!c.blocked,"Volume "+v.majorMinor+" "+v.path);}
        button(c,38,385,100,"Previous",false,ui.page>0);button(c,150,385,100,"Next",false,ui.page<lastPage(ui.offlineList.size(),5));c.text(262,404,"Page "+std::to_string(ui.page+1),c.muted);button(c,350,385,176,"Storage preflight");
        if(ui.offlineSelected)c.text(38,433,"UUID: "+ui.offlineSelected->uuid,c.ink);
        c.text(38,454,"In-place repair disabled: use a verified offline image copy.",c.accent);
        c.text(38,473,fitText(c,"Loop images: offline verified copy only; see Storage preflight.",width-76),c.muted);
        button(c,width-370,508,155,"Scan home storage");button(c,width-205,508,161,"Review failed cache");
        c.text(38,493,fitText(c,ui.offlineChecked?"Inconsistency reported. Review offline image-copy recovery.":"Read-only checking remains available.",width-76),c.muted);
    }else if(ui.advancedPage){
        c.panel(24,153,width-48,278);c.text(38,176,"Network, power and diagnostic evidence",c.ink,true);
        const int mw=(width-100)/3;
        const char* labels[]={"Network addresses","Routing table","Listening sockets","Wi-Fi status","Enable Wi-Fi","Disable Wi-Fi","Power profile","Balanced profile","Power saver","Performance profile","System errors","Analyze journal","Firewall status","Scheduled timers","Storage / recovery"};
        for(int i=0;i<15;++i)button(c,38+(i%3)*(mw+8),188+(i/3)*37,mw,labels[i]);
        c.text(38,385,"Wi-Fi and power changes require confirmation; system policy applies.",c.muted);
        c.text(38,402,"Logs and addresses remain local. Missing utilities are reported.",c.muted);
        c.text(38,419,"Firewall inspection only; no automatic security policy changes.",c.muted);
        c.panel(24,443,width-48,height-527);c.text(38,466,"Operation output",c.ink,true);
        const auto lines=commandDisplayRows(c,ui.output,width-76);const auto nr=static_cast<std::size_t>(networkOutputRows(height));const auto last=lastPage(lines.size(),nr);ui.outputPage=std::min(ui.outputPage,last);
        c.text(width-180,466,"Page "+std::to_string(ui.outputPage+1)+" / "+std::to_string(last+1),c.muted);
        for(std::size_t i=0;i<nr&&ui.outputPage*nr+i<lines.size();++i)c.text(38,489+static_cast<int>(i)*19,lines[ui.outputPage*nr+i],c.ink);
    }else if(ui.toolsPage){
        c.panel(24,153,width-48,ToolGrid{width,ui.toolGroup}.end()-153);c.text(38,176,"Routine repair and optimization",c.ink,true);
        const auto now=std::chrono::steady_clock::now();
        const bool trimReady=ui.trimPreview&&now<=ui.trimExpires,upgradeReady=ui.packagePreview==1&&now<=ui.packageExpires,repairReady=ui.packagePreview==2&&now<=ui.packageExpires;
        const char* labels[]={"Check dependencies","Configure pending","Preview upgrades","Disk inventory","Preview root TRIM",trimReady?"Apply root TRIM":"TRIM root filesystem...","Failed system services","Enable zswap","Disable zswap","Reclaim own RAM","Refresh evidence",upgradeReady?"Apply upgrades":"Upgrade packages...","Preview repair",repairReady?"Apply repair":"Repair packages...","Network / power","XFCE compositor status","Enable compositor","Disable compositor","TRIM timer status","Enable weekly TRIM","Disable weekly TRIM","Technology inventory","Performance evidence","Storage evidence","Security evidence","Cleanup evidence","Technology manager","Native file evidence","Run Lynis audit","Add/remove programs","Software manager","Application inventory","Unused dependencies","Review a package","SysPulse leftovers","Application cache cleaner"};
        const char* desc[]={"Audit APT consistency","Finish incomplete installs","Simulate before upgrading","Structured disk information","Dry-run discard check","Review SSD maintenance","Inspect failed units","Runtime compression","Stop new compression","Release SysPulse free heap","Refresh health and swap","Review exact package plan","Simulate dependency repair","Review broken dependencies","Open power and network","Inspect desktop setting","Restore desktop effects","Reduce desktop effects","Inspect scheduled maintenance","Use distribution timer","Stop scheduled discard","Open-source tool readiness","Sysstat, sensors, swap","UDisks, NVMe, mounts","Firmware and services","Read-only cleanup review","Individual plans and fixtures","Hashes, duplicates, recovery maps","Restricted local security audit","Synaptic: install, remove, purge","Mint software and Flatpak","Installed and residual packages","APT simulation and cache review","Exact files and purge plan","Retained personal and recovery data","Open BleachBit as ordinary user"};
        const ToolGrid grid{width,ui.toolGroup};const char* groups[]={"Packages","Storage & TRIM","Performance",width<800?"Open source":"Open-source tools","Applications"};
        for(int i=0;i<5;++i){const auto r=grid.tab(i);button(c,r.x,r.y,r.w,groups[i],i==ui.toolGroup);}
        for(int i=0;i<grid.count();++i){const auto k=toolGroups[ui.toolGroup][i];tile(c,grid.tile(i),labels[k],desc[k],actionIcon(labels[k]),(k==5&&trimReady)||(k==11&&upgradeReady)||(k==13&&repairReady));}
        const int top=grid.end()+3;c.panel(24,top,width-48,height-top-76);c.text(38,top+13,std::string("Runtime zswap: ")+(ui.compression.state==ZswapState::Enabled?"enabled":ui.compression.state==ZswapState::Disabled?"disabled":"unknown"),c.muted);
        c.drawLine(38,top+20,width-38,top+20,c.line);c.text(38,top+38,"Operation output",c.ink,true);if(ui.output.empty())c.text(38,top+56,"Select a tool above. Reviewed actions open a confirmation before execution.",c.muted);
        c.text(width-200,top+38,"Page "+std::to_string(ui.outputPage+1)+" / wheel or PgDn",c.muted);
        const int rows=toolOutputRows(width,height,ui.toolGroup);
        // Output pagination adapts to available vertical space.
        for(int i=0;i<rows&&ui.outputPage*rows+static_cast<std::size_t>(i)<ui.output.size();++i)c.text(38,top+56+i*19,fitText(c,ui.output[ui.outputPage*rows+i],width-76),c.ink);
    }else if(ui.maintenancePage){
        const MaintenanceLayout ml{width,height};const auto t=ml.services(),o=ml.output();
        c.panel(24,153,width-48,105);c.text(38,176,"Package maintenance",c.ink,true);
        const int mw=(width-100)/3;
        button(c,38,188,mw,"Package audit");button(c,46+mw,188,mw,"Preview autoclean");button(c,54+2*mw,188,mw,"Refresh APT lists");
        const bool serviceReady=ui.serviceListFresh&&ui.selectedService&&std::chrono::steady_clock::now()<=ui.serviceExpires;
        button(c,38,225,mw,ui.cleanPreview&&std::chrono::steady_clock::now()<=ui.previewExpires?"Apply cache cleanup":"Clean obsolete cache...",ui.cleanPreview&&std::chrono::steady_clock::now()<=ui.previewExpires);button(c,46+mw,225,mw,ui.systemServices?"Start system service":"Start user service",false,serviceReady);button(c,54+2*mw,225,mw,ui.systemServices?"Stop system service":"Stop user service",false,serviceReady);
        button(c,width-162,153,124,ui.failedServicesOnly?"Show all":"Failed only",ui.failedServicesOnly,!ui.busy());
        c.panel(t.x,t.y,t.w,t.h);c.text(t.x+14,t.y+22,fitText(c,ui.systemServices?"System services":"User services",t.w-160,true),c.ink,true);
        c.text(t.x+t.w-140,t.y+22,std::to_string(ui.services.size())+" units",c.muted);
        const int stateX=t.x+t.w-118; c.rounded(t.x+10,t.y+28,t.w-20,17,c.soft,4);c.text(t.x+14,t.y+41,"SERVICE",c.muted);c.text(stateX,t.y+41,"STATE",c.muted);
        const auto n=static_cast<std::size_t>(ml.rows());ui.page=std::min(ui.page,lastPage(ui.services.size(),n));if(ui.services.empty())c.text(t.x+15,t.y+64,fitText(c,"No services returned. Refresh to check availability.",t.w-30),c.muted);
        for(std::size_t i=0;i<n&&ui.page*n+i<ui.services.size();++i){const auto& v=ui.services[ui.page*n+i];const auto r=ml.row(static_cast<int>(i));const bool selected=ui.selectedService&&ui.selectedService->name==v.name;
            if(selected||c.hot(r.x,r.y,r.w,r.h)||i%2)c.rounded(r.x,r.y,r.w,r.h,selected?c.selected:c.hot(r.x,r.y,r.w,r.h)?c.hover:c.soft,5);
            c.text(r.x+5,r.y+19,fitText(c,v.name,stateX-r.x-15),c.ink);const auto tone=v.state=="failed"?c.danger:v.state=="active"?c.green:c.muted;c.rounded(stateX,r.y+10,8,8,tone,4);c.text(stateX+14,r.y+19,fitText(c,v.state,86),tone);c.registerButton(r.x,r.y,r.w,r.h,!c.blocked,"Service "+v.name);}
        const auto summary=ui.selectedService?"Selected: "+ui.selectedService->name:"Select a unit to inspect or review actions";
        c.text(t.x+14,t.y+t.h-45,fitText(c,summary,t.w-28),c.muted);
        const std::string labels[]={"Previous","Next",ui.systemServices?"User scope":"System scope","Restart","Evidence"};
        for(int i=0;i<5;++i){const auto r=ml.action(i);button(c,r.x,r.y,r.w,labels[i],false,i==0?ui.page>0:i==1?ui.page<lastPage(ui.services.size(),n):i>=3?serviceReady:true);}
        c.panel(o.x,o.y,o.w,o.h);c.text(o.x+14,o.y+22,"Operation output",c.ink,true);
        const auto lines=commandDisplayRows(c,ui.output,o.w-28);const auto nr=static_cast<std::size_t>(ml.outputRows());const auto last=lastPage(lines.size(),nr);ui.outputPage=std::min(ui.outputPage,last);
        c.text(o.x+o.w-120,o.y+22,"Page "+std::to_string(ui.outputPage+1)+" / "+std::to_string(last+1),c.muted);
        c.drawLine(o.x+14,o.y+30,o.x+o.w-14,o.y+30,c.line);
        if(lines.empty())c.text(o.x+14,o.y+48,fitText(c,"No output yet. Select a maintenance action.",o.w-28),c.muted);
        for(std::size_t i=0;i<nr&&ui.outputPage*nr+i<lines.size();++i)c.text(o.x+14,o.y+48+static_cast<int>(i)*19,lines[ui.outputPage*nr+i],c.ink);
        for(int i=0;i<3;++i){const auto r=ml.consoleAction(i);button(c,r.x,r.y,r.w,i==0?"Output back":i==1?"Output next":"Copy output",false,i==0?ui.outputPage>0:i==1?ui.outputPage<last:!lines.empty());}
    }else if(ui.startupPage){
        const WorkspaceTable list{height,232};const auto n=static_cast<std::size_t>(list.rows());ui.page=std::min(ui.page,lastPage(ui.startupList.entries.size(),n));
        c.panel(24,153,width-48,height-237);c.text(38,176,"Startup applications",c.ink,true);
        c.text(38,196,fitText(c,"Package database: "+(ui.packages.complete?std::to_string(ui.packages.installed)+" installed / "+std::to_string(ui.packages.incomplete)+" incomplete":"unavailable"),width-76),c.muted);
        c.rounded(30,204,width-60,26,c.soft,4);c.text(38,222,"APPLICATION",c.muted);c.text(width-180,222,"STATE",c.muted);
        if(ui.startupList.entries.empty())c.text(38,251,"No user startup files available.",c.muted);
        for(std::size_t i=0;i<n&&ui.page*n+i<ui.startupList.entries.size();++i){const auto& row=ui.startupList.entries[ui.page*n+i];const int y=list.top+static_cast<int>(i)*list.rowHeight;const bool selected=ui.startupSelected&&ui.startupSelected->name==row.name;if(selected||c.hot(30,y,width-60,list.rowHeight)||i%2)c.rounded(30,y,width-60,list.rowHeight,selected?c.selected:c.hot(30,y,width-60,list.rowHeight)?c.hover:c.soft,4);c.text(38,y+19,fitText(c,row.name,width-240),c.ink);c.text(width-180,y+19,row.disabled?"Moved aside":"Present",row.disabled?c.muted:c.green);c.registerButton(30,y,width-60,list.rowHeight,!c.blocked,"Startup "+row.name);}
        button(c,40,list.footer(),100,"Previous",false,ui.page>0);button(c,150,list.footer(),100,"Next",false,ui.page<lastPage(ui.startupList.entries.size(),n));c.text(270,list.footer()+20,fitText(c,"Page "+std::to_string(ui.page+1)+" / "+std::to_string(lastPage(ui.startupList.entries.size(),n)+1)+" | "+std::to_string(ui.startupList.entries.size())+" entries",width-310),c.muted);
        c.drawLine(38,list.footer()+37,width-38,list.footer()+37,c.line);c.text(38,list.footer()+57,fitText(c,ui.startupSelected?"Selected: "+ui.startupSelected->name+" | Review toggle to change":"Select a file, then Review toggle. System entries unchanged.",width-76),c.muted);
    }else if(ui.tasks){
        const WorkspaceTable list{height,226};const auto n=static_cast<std::size_t>(list.rows());const auto cursor=reconcileTaskCursor(ui.taskRows,ui.selected,ui.page,n);ui.page=cursor.page;ui.selected=cursor.selection;
        c.panel(24,153,width-48,height-237);
        const char* sorts[]={"PID","CPU","Memory","Name","Tree"};button(c,38,164,122,std::string("Sort: ")+sorts[static_cast<unsigned>(ui.taskSort)]);button(c,170,164,100,"Search",ui.taskSearch);fieldFrame(c,{276,164,width-398,30},ui.taskSearch);if(ui.taskSearch){if(!c.editorText(284,183,width-414,ui.taskQuery,ui.taskEditor))c.text(284,183,editPreview(c,ui.taskQuery,ui.taskEditor,width-414),c.ink);}else c.text(284,183,fitText(c,ui.taskQuery.empty()?"All processes":ui.taskQuery,width-414),ui.taskQuery.empty()?c.muted:c.ink);button(c,width-112,164,74,"Clear",false,!ui.taskQuery.empty());
        const TaskColumns tc{width};const int processWidth=tc.processWidth(),stateX=tc.stateX(),parentX=tc.parentX(),cpuX=tc.cpuX(),rssX=tc.rssX();
        c.rounded(30,199,width-60,25,c.soft,4);for(auto sort:{TaskSort::Pid,TaskSort::Name,TaskSort::Cpu,TaskSort::Memory}){const auto h=tc.header(sort);const bool current=sort==ui.taskSort,over=c.hot(h.x,h.y,h.w,h.h);const char* label=sort==TaskSort::Pid?"PID":sort==TaskSort::Name?"PROCESS":sort==TaskSort::Cpu?"CPU %*":"RSS MiB";if(current||over)c.rounded(h.x,h.y,h.w,h.h,current?c.selected:c.hover,4);c.text(h.x+4,h.y+18,fitText(c,std::string(label)+(current?(sort==TaskSort::Cpu||sort==TaskSort::Memory?" v":" ^"):""),h.w-8),current?c.danger:c.muted);if(over)c.hoverLabel=std::string("Sort processes by ")+label;c.registerButton(h.x,h.y,h.w,h.h,!c.blocked,std::string("Sort processes by ")+label);}c.text(stateX,217,"STATE",c.muted);if(tc.showParent())c.text(parentX,217,"PARENT",c.muted);
        for(std::size_t i=0;i<n&&ui.page*n+i<ui.taskRows.size();++i){const auto& entry=ui.taskRows[ui.page*n+i];const auto& row=entry.process;int y=226+static_cast<int>(i)*list.rowHeight;if(i%2)c.rect(30,y,width-60,list.rowHeight,c.soft);if(c.hot(30,y,width-60,list.rowHeight))c.rounded(30,y,width-60,list.rowHeight,c.hover,4);if(ui.selected&&ui.selected->pid==row.pid&&ui.selected->startTicks==row.startTicks)c.rounded(30,y,width-60,list.rowHeight,c.selected,4);c.text(38,y+19,std::to_string(row.pid),c.ink);c.text(105,y+19,fitText(c,std::string(std::min(entry.depth,6u)*2,' ')+(entry.depth?"> ":"")+(entry.contextOnly?"[parent] ":"")+displayUtf8(row.name),processWidth-12),entry.contextOnly?c.muted:c.ink);c.text(stateX,y+19,std::string(1,row.state),c.ink);if(tc.showParent())c.text(parentX,y+19,std::to_string(row.parent),c.ink);c.text(cpuX,y+19,fitText(c,percent(entry.cpuPercent),90),c.ink);if(entry.cpuPercent&&std::isfinite(*entry.cpuPercent)&&*entry.cpuPercent>=0){c.rounded(cpuX,y+23,78,2,c.line,1);c.rounded(cpuX,y+23,static_cast<int>(78*std::min(100.,*entry.cpuPercent)/100),2,c.green,1);}char rss[32];if(entry.rssBytes)std::snprintf(rss,sizeof rss,"%.1f",static_cast<double>(*entry.rssBytes)/1048576.0);else std::snprintf(rss,sizeof rss,"unknown");c.text(rssX,y+19,rss,c.ink);if(!entry.contextOnly&&row.startTicks)c.registerButton(30,y,width-60,list.rowHeight,!c.blocked,"PID "+std::to_string(row.pid)+" / "+std::to_string(row.startTicks)+" / "+safeName(row.name));}
        button(c,40,list.footer(),100,"Previous",false,ui.page>0);button(c,150,list.footer(),100,"Next",false,ui.page<lastPage(ui.taskRows.size(),n));c.text(270,list.footer()+20,fitText(c,"Page "+std::to_string(ui.page+1)+" / "+std::to_string(lastPage(ui.taskRows.size(),n)+1)+" | "+std::to_string(ui.taskRows.size())+" rows"+(ui.taskModel.partial?" (partial)":""),width-432),c.muted);button(c,width-152,list.footer(),114,ui.samplingPaused?"Resume monitor":ui.taskFrozen?"Resume list":"Pause list",ui.taskFrozen);
        c.drawLine(38,list.footer()+37,width-38,list.footer()+37,c.line);
        c.text(38,list.footer()+54,fitText(c,ui.selected?"Selected PID "+std::to_string(ui.selected->pid)+" | "+safeName(ui.selected->name)+" | Parent "+std::to_string(ui.selected->parent):"Select a process to inspect and review an action.",width-76),c.ink);
        c.text(38,list.footer()+69,fitText(c,ui.taskFrozen?"Paused snapshot: resume before reviewing a process.":"*CPU: one logical CPU. Arrows / PgUp / PgDn select rows.",width-76),c.muted);
    }else{
    const int gap=12,columns=metricColumns(width),cardWidth=(width-48-(columns-1)*gap)/columns;
    const auto* disk=displayDevice(ui,DeviceKind::Disk);const auto* net=displayDevice(ui,DeviceKind::Network);
    const std::string labels[]={"CPU usage","Memory used",disk?"Disk / "+disk->name:"Disk activity",net?"Network / "+net->name:"Network activity"};
    const std::string values[]={percent(rates?rates->cpu:std::nullopt),memoryLabel(health),disk?throughput(disk->readBytesPerSecond+disk->writeBytesPerSecond):"Unavailable",net?throughput(net->readBytesPerSecond+net->writeBytesPerSecond):"Unavailable"};
    for(int i=0;i<4;++i){const auto r=metricCard(width,i);const int x=r.x,y=r.y;const bool selectedMetric=ui.performancePage&&ui.performanceView==static_cast<PerformanceView>(i+1);c.panel(x,y,cardWidth,76);if(selectedMetric)c.rounded(x+1,y+1,cardWidth-2,74,c.selected,10);if(ui.performancePage){const bool over=c.hot(x,y,cardWidth,76);if(over)c.hoverLabel=selectedMetric?"Return to resource summary":"Open "+labels[i]+" detail";c.text(x+cardWidth-20,y+25,selectedMetric?"-":">",selectedMetric?c.accent:c.blue);c.registerButton(x,y,cardWidth,76,!c.blocked,"Resource: "+labels[i]);}const unsigned long tone=i==0?c.green:i==1?c.accent:i==2?c.blue:c.purple;c.rounded(x+10,y+8,29,28,c.soft,7);navIcon(c,i==0||i==1?GuiPage::Performance:i==2?GuiPage::Storage:GuiPage::Network,x+15,y+13,tone);c.text(x+47,y+25,fitText(c,labels[i],cardWidth-(ui.performancePage?78:55)),c.muted);c.text(x+12,y+55,fitText(c,values[i],cardWidth-24,true),tone,true);
        std::optional<double> v=i==0?(rates?rates->cpu:std::nullopt):i==1?(rates?rates->memoryUsed:std::nullopt):std::nullopt;
        if(v&&std::isfinite(*v)&&*v>=0&&*v<=100){c.rounded(x+12,y+64,cardWidth-24,5,c.soft,3);c.rounded(x+12,y+64,static_cast<int>((cardWidth-24)* *v/100),5,tone,3);}}
    const int top=metricsBottom(width);
    if(ui.performancePage&&ui.performanceView!=PerformanceView::Summary){performanceDetail(c,width,height,rates,health,ui);}
    else if(ui.performancePage){
        const int historyHeight=performanceHistoryHeight(width,height);
        if(historyHeight)historyCharts(c,width,top,historyHeight-8,ui.history);
        const int detailTop=top+historyHeight;
        c.panel(24,detailTop,width-48,height-detailTop-80);c.text(38,detailTop+26,ui.samplingPaused?"Paused - last recorded samples":"Live per-core CPU and device rates",c.ink,true);
        const int inner=width-76,half=(inner-24)/2,rx=38+half+24,rows=performanceRows(width,height);
        c.text(38,detailTop+50,"LOGICAL CORES",c.muted);c.text(rx,detailTop+50,fitText(c,ui.deviceBaseline&&ui.deviceBaseline->truncated?"DEVICE / PARTIAL INVENTORY":"DEVICE / READ + WRITE",half),c.muted);
        if(rates){std::size_t n=0;for(const auto& item:rates->cores){if(n>=ui.page*static_cast<std::size_t>(rows)&&n<(ui.page+1)*static_cast<std::size_t>(rows)){const int y=detailTop+64+static_cast<int>(n-ui.page*rows)*27;const int bar=std::max(20,half-125);c.text(38,y+15,fitText(c,item.first,48),c.ink);c.rounded(90,y+5,bar,10,c.soft,5);c.rounded(90,y+5,static_cast<int>(bar*std::clamp(item.second,0.0,100.0)/100.0),10,c.green,5);c.text(94+bar,y+15,percent(item.second),c.ink);}++n;}}else c.text(38,detailTop+79,"Waiting for valid samples",c.muted);
        for(int i=0;i<rows&&ui.page*static_cast<std::size_t>(rows)+static_cast<std::size_t>(i)<ui.deviceRows.size();++i){const auto& r=ui.deviceRows[ui.page*rows+i];const int y=detailTop+64+i*27;c.text(rx,y+15,fitText(c,r.name,half/2-8),c.ink);c.text(rx+half/2,y+15,fitText(c,throughput(r.readBytesPerSecond+r.writeBytesPerSecond),half/2-4),r.kind==DeviceKind::Disk?c.blue:c.purple);}
        if(ui.deviceRows.empty())c.text(rx,detailTop+79,fitText(c,"Waiting / unavailable",half),c.muted);
        button(c,38,height-135,100,"Previous",false,ui.page>0);const auto available=std::max(rates?rates->cores.size():0,ui.deviceRows.size());button(c,150,height-135,100,"Next",false,(ui.page+1)*static_cast<std::size_t>(rows)<available);c.text(262,height-115,"Page "+std::to_string(ui.page+1),c.muted);
        c.text(38,height-88,fitText(c,(ui.samplingPaused?"Frozen samples. ":"Sampling every "+std::to_string(ui.sampleSeconds)+"s (devices at least 2s). ")+std::string("Loop/RAM hidden; no stacked-disk total."),width-76),c.muted);
    }else{
    c.panel(24,top,width-48,150);c.text(40,top+24,"Health findings",c.ink,true);c.text(40,top+139,fitText(c,"Root: "+capacity(health.rootBytes)+"  |  "+std::to_string(inventory.processes.size())+" readable process records",width-80),c.muted);
    const char* names[]={"Memory","Root storage","Swap"};int i=0;
    for(auto f:assessHealth(health)){const int y=top+50+i*30;c.text(40,y,names[i],c.ink);c.badge(145,y-16,88,23,f.severity==triage::Severity::Ok?c.green:c.accent);c.text(158,y,severity(f.severity),f.severity==triage::Severity::Ok?c.green:c.dark?c.white:c.accent);c.text(252,y,fitText(c,f.advice,width-290),c.muted);++i;}
    int chartTop=top+158;
    if(showQuickTools(width,height)){const char* quick[]={"Startup apps","Services","Disk & cleanup","Desktop & reports"};const char* desc[]={"Review login items","Manage packages","Storage and repair","Local diagnostics"};for(int q=0;q<4;++q)tile(c,quickTile(width,q),quick[q],desc[q],quickPages[q]);chartTop+=58;}
    const int chartHeight=height-76-chartTop;
    historyCharts(c,width,chartTop,chartHeight,ui.history);
    button(c,width-204,top+4,160,"Backup / restore");
    }
    }
    c.panel(24,height-68,width-48,60);
    if(!ui.pending){c.text(36,height-46,fitText(c,ui.message,width-72),c.ink);c.text(36,height-20,ui.busy()?"Operation running. Keep this window open.":!oldFocus.empty()?fitText(c,"Keyboard: "+oldFocus+" | Enter to select",width-72):c.hoverLabel.empty()?"Ready | F11: theme   Ctrl+F: find   Tab: controls":fitText(c,c.hoverLabel,width-72),c.muted);}
    else {
        c.clearTargets();c.blocked=false;
        const int modalY=height-208;const auto lines=reviewLines(c,ui.message,width-72);
        c.rounded(24,modalY,width-48,200,c.accent,10);c.rounded(26,modalY+2,width-52,196,c.card,9);
        c.text(36,modalY+29,"Review required",c.danger,true);
        if(!lines.empty()&&lines.size()<=6){for(std::size_t i=0;i<lines.size();++i)c.text(36,modalY+52+static_cast<int>(i)*18,lines[i],c.ink);}
        else c.text(36,modalY+55,"Review does not fit. Widen the window or cancel.",c.danger);
        button(c,36,height-39,230,ui.pending==1?"Confirm cache cleanup":ui.pending==3?"Confirm startup toggle":ui.pending==4?(ui.operation==Operation::InstallNativeUpdate?"Confirm native update":"Confirm maintenance"):ui.pending==5?"Confirm filesystem action":ui.pending==6?"Confirm verified copy":ui.pending==7?"Confirm SMART read":ui.pending==8?"Search public trackers":ui.pending==9?"Apply setting trial":ui.pending==10?"Save shared report":ui.pending==11?"Confirm online diagnosis":ui.pending==12?"Symptom resolved":ui.pending==13?"Apply GTK theme":ui.pending==14?"Restore pointer setting":"Confirm SIGTERM",true,!lines.empty()&&lines.size()<=6);
        button(c,280,height-39,110,ui.pending==12?"Not fixed":"Cancel",false,ui.pending!=12||(!lines.empty()&&lines.size()<=6));
        if(ui.pending==12)button(c,402,height-39,170,"Leave unverified");
        else if(ui.pending==14||(ui.pending==13&&ui.themeRestore))button(c,402,height-39,170,"Keep current",false,!lines.empty()&&lines.size()<=6);
    }
    c.origin=0;
    c.restoreFocus(oldFocus,ui.pending!=0);c.focusRing();
    c.frameReady=true;
    XFlush(c.d);
}
}
#if defined(SYSPULSE_GUI_CAIRO)
static int currentDesktopScale(Display* d,int screen){
    Atom type{};int format=0;unsigned long count=0,remaining=0;unsigned char* data=nullptr;int scale=100;
    if(XGetWindowProperty(d,RootWindow(d,screen),XA_RESOURCE_MANAGER,0,16384,False,XA_STRING,&type,&format,&count,&remaining,&data)==Success&&type==XA_STRING&&format==8&&!remaining&&data&&count<=65536){
        XrmInitialize();std::string resources(reinterpret_cast<const char*>(data),count);if(!resources.empty()&&resources.back()=='\0')resources.pop_back();if(resources.find('\0')==std::string::npos)if(auto db=XrmGetStringDatabase(resources.c_str())){XrmValue val{};char* kind=nullptr;if(XrmGetResource(db,"Xft.dpi","Xft.Dpi",&kind,&val)&&val.addr&&val.size>0&&val.size<24){std::string v(val.addr,strnlen(val.addr,val.size));char* end=nullptr;double dpi=std::strtod(v.c_str(),&end);if(end!=v.c_str()&&*end=='\0'&&std::isfinite(dpi)&&dpi>=48&&dpi<=384)scale=guiScaleForDpi(static_cast<int>(dpi));}XrmDestroyDatabase(db);}
    }
    if(data)XFree(data);
    return scale;
}
#endif
// Dedicated manual symptom test: no global event selection, grabs, raw input or coordinates saved.
static int runPointerTest(){
    if(!getuid()||getuid()!=geteuid()){std::cerr<<"Use an ordinary desktop account.\n";return 2;}
    Display* d=XOpenDisplay(nullptr);if(!d){std::cerr<<"X11 display unavailable\n";return 1;}
    const auto screen=DefaultScreen(d);auto w=XCreateSimpleWindow(d,RootWindow(d,screen),30,30,620,400,1,BlackPixel(d,screen),WhitePixel(d,screen));
    XStoreName(d,w,"SysPulse pointer test - window-local");XSelectInput(d,w,ExposureMask|ButtonPressMask|ButtonReleaseMask|PointerMotionMask|KeyPressMask|StructureNotifyMask);
    Atom wmClose=XInternAtom(d,"WM_DELETE_WINDOW",False);XSetWMProtocols(d,w,&wmClose,1);GC gc=XCreateGC(d,w,0,nullptr);XSetForeground(d,gc,BlackPixel(d,screen));XMapWindow(d,w);
    PointerTrial trial;bool running=true;const auto end=std::chrono::steady_clock::now()+std::chrono::minutes(2);
    auto draw=[&]{XClearWindow(d,w);int y=26;auto text=[&](const std::string& s){XDrawString(d,w,gc,20,y,s.c_str(),static_cast<int>(s.size()));y+=23;};text("SysPulse pointer event trial - no input recorded outside this window");text("R: reset counters   Esc: finish   Auto finish after two minutes");text("Click 10 times slowly in the box; expect 10 presses and 10 releases.");text("Then hold left button for 3 seconds while dragging across the box.");text("Compare with another mouse or touchpad; rapid repeats are only clues.");text("Presses: "+std::to_string(trial.presses)+"   Releases: "+std::to_string(trial.releases)+"   Held: "+(trial.held?"yes":"no"));text("Extra presses: "+std::to_string(trial.duplicatePresses)+"   Unpaired releases: "+std::to_string(trial.unpairedReleases));text("Rapid repeats: "+std::to_string(trial.rapidRepeats)+"   Longest hold: "+std::to_string(trial.longestHoldMs)+" ms");text("Drag motion events: "+std::to_string(trial.dragMotions));XDrawRectangle(d,w,gc,20,242,578,130);y=270;text("CLICK AND DRAG TEST AREA");XFlush(d);};
    while(running&&std::chrono::steady_clock::now()<end){bool dirty=false;unsigned processed=0;while(XPending(d)&&processed++<256){XEvent e{};XNextEvent(d,&e);if(e.type==ClientMessage&&static_cast<Atom>(e.xclient.data.l[0])==wmClose)running=false;else if(e.type==DestroyNotify){running=false;w=0;}else if(e.type==KeyPress){auto key=XLookupKeysym(&e.xkey,0);if(key==XK_Escape)running=false;else if(key==XK_r||key==XK_R){trial={};dirty=true;}}else if(e.type==ButtonPress&&e.xbutton.button==Button1){trial.press(static_cast<std::uint32_t>(e.xbutton.time));dirty=true;}else if(e.type==ButtonRelease&&e.xbutton.button==Button1){trial.release(static_cast<std::uint32_t>(e.xbutton.time));dirty=true;}else if(e.type==MotionNotify){trial.motion((e.xmotion.state&Button1Mask)!=0);dirty=dirty||trial.held;}else if(e.type==Expose)dirty=true;}if(dirty&&running&&w)draw();if(running)std::this_thread::sleep_for(std::chrono::milliseconds(25));}
    std::cout<<trial.report();XFreeGC(d,gc);if(w)XDestroyWindow(d,w);XCloseDisplay(d);return 0;
}
int main(int argc,char** argv){
    if(argc==2&&std::strcmp(argv[1],"--pointer-test")==0)return runPointerTest();
    const bool smoke=argc==2&&std::strcmp(argv[1],"--smoke")==0;
    if(argc==2&&std::strcmp(argv[1],"--version")==0){std::cout<<SYSPULSE_BUILD_VERSION<<"\n";return 0;}
    int wantedScale=100;bool explicitScale=false;
    if(argc==2&&std::string_view(argv[1]).rfind("--scale=",0)==0){const auto parsed=parseGuiScale(std::string_view(argv[1]).substr(8));if(!parsed){std::cerr<<"Scale must be 100, 125, 150, 175 or 200.\n";return 2;}wantedScale=*parsed;explicitScale=true;}
    else if(argc>1&&!smoke)return 2;
    std::setlocale(LC_CTYPE,"");XSetLocaleModifiers("");
    Display* d=XOpenDisplay(nullptr);if(!d){std::cerr<<"X11 display unavailable\n";return 1;}
    const int s=DefaultScreen(d);
#if defined(SYSPULSE_GUI_CAIRO)
    int preference=explicitScale?wantedScale:smoke?100:loadGuiScalePreference();
    if(!preference)wantedScale=currentDesktopScale(d,s);else wantedScale=preference;
#else
    (void)explicitScale;int preference=100;wantedScale=100;
#endif
    int screenW=std::max(700,DisplayWidth(d,s)-40),screenH=std::max(620,DisplayHeight(d,s)-60);
    const int startupFit=fitGuiScale(wantedScale,screenW,screenH);
    int activeScale=startupFit,physicalW=std::min(screenW,physicalPixels(1366,activeScale)),physicalH=std::min(screenH,physicalPixels(760,activeScale));
    int width=logicalPixels(physicalW,activeScale),height=logicalPixels(physicalH,activeScale);
    Window w=XCreateSimpleWindow(d,RootWindow(d,s),30,30,physicalW,physicalH,0,BlackPixel(d,s),WhitePixel(d,s));
    const std::string windowTitle=std::string("SysPulse ")+SYSPULSE_BUILD_VERSION+" - Native XFCE Preview";XStoreName(d,w,windowTitle.c_str());XClassHint classHint{};char resourceName[]="syspulse-native-preview",resourceClass[]="SysPulseNative";classHint.res_name=resourceName;classHint.res_class=resourceClass;XSetClassHint(d,w,&classHint);XSizeHints hints{};hints.flags=PMinSize;hints.min_width=700;hints.min_height=620;XSetWMNormalHints(d,w,&hints);
    XSelectInput(d,w,ExposureMask|StructureNotifyMask|KeyPressMask|ButtonPressMask|PointerMotionMask|LeaveWindowMask|FocusChangeMask);
    XIM im=XOpenIM(d,nullptr,nullptr,nullptr);if(!im){XSetLocaleModifiers("@im=none");im=XOpenIM(d,nullptr,nullptr,nullptr);}
    XIC ic=im?XCreateIC(im,XNInputStyle,XIMPreeditNothing|XIMStatusNothing,XNClientWindow,w,XNFocusWindow,w,nullptr):nullptr;
    if(ic){long events=0;if(!XGetICValues(ic,XNFilterEvents,&events,nullptr)){XWindowAttributes attr{};if(XGetWindowAttributes(d,w,&attr))XSelectInput(d,w,attr.your_event_mask|events);}}
#if defined(SYSPULSE_GUI_CAIRO)
    XSelectInput(d,RootWindow(d,s),PropertyChangeMask|StructureNotifyMask);
#if defined(SYSPULSE_GUI_RANDR)
    int randrEvent=0,randrError=0,randrMajor=0,randrMinor=0;
    const bool randr=XRRQueryExtension(d,&randrEvent,&randrError)&&XRRQueryVersion(d,&randrMajor,&randrMinor)&&(randrMajor>1||(randrMajor==1&&randrMinor>=5));
    if(randr)XRRSelectInput(d,RootWindow(d,s),RRScreenChangeNotifyMask|RRCrtcChangeNotifyMask|RROutputChangeNotifyMask|RRResourceChangeNotifyMask);
#endif
#endif
    Atom close=XInternAtom(d,"WM_DELETE_WINDOW",False);XSetWMProtocols(d,w,&close,1);
    GC gc=XCreateGC(d,w,0,nullptr);auto* normal=XLoadQueryFont(d,"-*-helvetica-medium-r-normal--14-*-*-*-*-*-iso8859-1");if(!normal)normal=XLoadQueryFont(d,"fixed");auto* heading=XLoadQueryFont(d,"-*-helvetica-bold-r-normal--18-*-*-*-*-*-iso8859-1");if(!heading)heading=XLoadQueryFont(d,"9x15bold");
    Canvas c{d,w,gc,s,normal,heading};c.titleFont=XLoadQueryFont(d,"-*-helvetica-bold-r-normal--24-*-*-*-*-*-iso8859-1");
    if(smoke)c.theme=Canvas::Theme::Light;else{const auto pref=loadAppearance();c.theme=pref.theme;c.artwork=pref.artwork;}
    c.scalePreference=preference;c.applyTheme();
    Pixmap buffer=0;int bufferWidth=0,bufferHeight=0;
    XMapWindow(d,w);XSync(d,False);
    std::optional<Sample> previous=captureSample();auto health=collectHealth();auto inventory=inspect(256);std::optional<Rates> rates; UI ui;
    if(getuid()!=0&&storageMaintenanceHold())ui.message="Storage recovery hold: review Diagnosis before maintenance.";
    auto lastTask=Sample::Clock::now(),lastDeviceLaunch=Sample::Clock::now();const auto positive=[](long n){return n>0?static_cast<std::uint64_t>(n):0;};
    auto applyTasks=[&](Inspection current,Sample::Clock::time_point now,bool reset){const Inspection empty;ui.taskModel=buildTaskView(reset?empty:inventory,current,std::chrono::duration<double>(now-lastTask).count(),positive(sysconf(_SC_CLK_TCK)),positive(sysconf(_SC_PAGESIZE)));inventory=std::move(current);lastTask=now;ui.selected=retainTaskSelection(ui.taskModel,ui.selected);ui.taskRows=filterTasks(ui.taskModel,ui.taskQuery,ui.taskSort);const auto cursor=reconcileTaskCursor(ui.taskRows,ui.selected,ui.page,WorkspaceTable{height,226}.rows());ui.selected=cursor.selection;ui.page=cursor.page;};
    auto refreshTasks=[&](bool reset){const auto now=Sample::Clock::now();applyTasks(inspect(1024),now,reset);};
    bool running=true,mapped=true,dirty=true;int draws=0;bool narrowRequested=false;auto next=Sample::Clock::now()+std::chrono::seconds(1);const auto deadline=Sample::Clock::now()+std::chrono::seconds(8);
    auto controlTick=next;
    struct MonitorRead { int mode=0; std::uint64_t epoch=0; Sample::Clock::time_point started; std::optional<Sample> sample; std::optional<DeviceSample> devices; std::optional<Inspection> tasks; };
    std::future<MonitorRead> monitorRead; std::uint64_t monitorEpoch=0; int monitorMode=1;
    auto resetMonitor=[&]{++monitorEpoch;previous.reset();ui.deviceBaseline.reset();next=Sample::Clock::now();};
    auto toggleMonitor=[&]{ui.samplingPaused=!ui.samplingPaused;resetMonitor();if(!ui.samplingPaused){ui.history.push({});ui.transferHistory.clear();rates.reset();ui.deviceRows.clear();}ui.message=ui.samplingPaused?"Monitoring paused. Values frozen; tools remain available.":"Monitoring resumed. Collecting fresh baseline.";};
#if defined(SYSPULSE_GUI_CAIRO)
    bool displayRefresh=true;
    auto adjustDisplay=[&](bool changed){
        const int previousFit=fitGuiScale(wantedScale,screenW,screenH),previousScreenW=screenW,previousScreenH=screenH;
        XWindowAttributes root{};if(XGetWindowAttributes(d,RootWindow(d,s),&root)){screenW=std::max(700,root.width-40);screenH=std::max(620,root.height-60);}
        int automatic=currentDesktopScale(d,s);
#if defined(SYSPULSE_GUI_RANDR)
        if(randr){int count=0;auto* raw=XRRGetMonitors(d,RootWindow(d,s),True,&count);std::vector<MonitorGeometry> monitors;
            if(raw&&count>0&&count<=64){for(int i=0;i<count;++i){const auto& m=raw[i];monitors.push_back({m.x,m.y,m.width,m.height,m.mwidth,m.mheight,m.primary!=0,m.automatic!=0&&m.x==0&&m.y==0&&m.width==root.width&&m.height==root.height});}}
            if(raw)XRRFreeMonitors(raw);
            int x=0,y=0;Window child{};if(XTranslateCoordinates(d,w,RootWindow(d,s),0,0,&x,&y,&child))if(auto m=chooseMonitor(monitors,x,y,physicalW,physicalH,automatic)){screenW=m->w;screenH=m->h;automatic=m->scale;}
        }
#endif
        const int requested=preference?preference:automatic;
        const int fit=fitGuiScale(requested,screenW,screenH);
        if(!changed&&requested==wantedScale&&previousFit==fit&&previousScreenW==screenW&&previousScreenH==screenH)return; // Respect a WM-maximized window when monitor geometry has not changed.
        wantedScale=requested;c.scalePreference=preference;
        const int newW=std::clamp(physicalPixels(width,fit),physicalPixels(700,fit),screenW),newH=std::clamp(physicalPixels(height,fit),physicalPixels(620,fit),screenH);
        ui.palette.close();ui.cancel();ui.offlineTarget.reset();ui.offlineChecked.reset();ui.packagePreview=0;ui.trimPreview=ui.cleanPreview=false;c.frameReady=false;c.clearTargets();c.focus=-1;c.mouseX=c.mouseY=-1;
        if(newW!=physicalW||newH!=physicalH)XResizeWindow(d,w,newW,newH);else{activeScale=fitGuiScale(wantedScale,physicalW,physicalH);width=logicalPixels(physicalW,activeScale);height=logicalPixels(physicalH,activeScale);}
        dirty=true;
    };
#endif
    auto typedText=[&](XKeyEvent& event){char typed[256]{};KeySym actual{};if(ic){Status status=0;int n=Xutf8LookupString(ic,&event,typed,sizeof typed,&actual,&status);if((status==XLookupChars||status==XLookupBoth)&&n>0&&n<=static_cast<int>(sizeof typed))return std::string(typed,static_cast<std::size_t>(n));return std::string{};}int n=XLookupString(&event,typed,sizeof typed,&actual,nullptr);if(n<=0||n>static_cast<int>(sizeof typed))return std::string{};std::string value(typed,static_cast<std::size_t>(n));for(unsigned char ch:value)if(ch<32||ch>=127)return std::string{};return value;};
    GuiClipboard clipboard(d,w);
    auto editKey=[&](GuiEditor& editor,std::string& field,KeySym key,XKeyEvent& event,std::size_t limit){
        const bool shift=event.state&ShiftMask,ctrl=event.state&ControlMask;
        if(event.state&Mod1Mask)return;
        if(ctrl){
            if(key==XK_a)editor.apply(field,EditKey::SelectAll,false,{},limit);
            else if(key==XK_z||key==XK_y)editor.apply(field,(key==XK_y||shift)?EditKey::Redo:EditKey::Undo,false,{},limit);
            else if(key==XK_c||key==XK_x){const auto [lo,hi]=editor.selection();if(lo<hi&&hi<=field.size()&&clipboard.copy(std::string_view(field).substr(lo,hi-lo),event.time)&&key==XK_x)editor.apply(field,EditKey::Delete,false,{},limit);}
            else if(key==XK_v)clipboard.request(limit,event.time);
            return;
        }
        std::optional<EditKey> action;
        switch(key){case XK_Left:action=EditKey::Left;break;case XK_Right:action=EditKey::Right;break;case XK_Home:action=EditKey::Home;break;case XK_End:action=EditKey::End;break;case XK_BackSpace:action=EditKey::Backspace;break;case XK_Delete:action=EditKey::Delete;break;default:break;}
#if defined(SYSPULSE_GUI_CAIRO) && defined(SYSPULSE_GUI_PANGO)
        if(c.layout&&(key==XK_Left||key==XK_Right)&&field.size()<=limit){c.shaped(field,14,false);if(visualArrow(c.layout,field,editor,key==XK_Left?-1:1,shift))return;}
#endif
        if(action)editor.apply(field,*action,shift,{},limit);else editor.apply(field,EditKey::Insert,false,typedText(event),limit);
    };
    auto launch=[&](Operation op,const std::string& unit=std::string{}){auto cmd=commandFor(op,unit);ui.operation=op;ui.output.clear();ui.outputPage=0;ui.cleanPreview=false;ui.trimPreview=false;ui.packagePreview=0;if(!cmd||!ui.job.start(*cmd)){ui.message="Action unavailable or refused (required OS utility missing).";return false;}ui.message="Operation running. Wait for the result.";return true;};
    auto review=[&](Operation op,const std::string& unit=std::string{}){ui.cancel();if(storageSensitive(op)&&storageMaintenanceHold()){ui.message="Storage recovery hold: review Diagnosis before optimizing.";return;}auto cmd=commandFor(op,(op==Operation::ApplyUpgrade||op==Operation::ApplyRepair)?ui.packageToken:unit);if(op!=Operation::Clean)ui.cleanPreview=false;
    const int required=op==Operation::ApplyUpgrade?1:op==Operation::ApplyRepair?2:0;
    if(!required)ui.packagePreview=0;
    if(required&&(ui.packagePreview!=required||std::chrono::steady_clock::now()>ui.packageExpires)){ui.packagePreview=0;ui.message="Run the matching successful package simulation first.";return;}if(op!=Operation::TrimRoot)ui.trimPreview=false;if(op==Operation::TrimRoot&&(!ui.trimPreview||std::chrono::steady_clock::now()>ui.trimExpires)){ui.message="Run a successful root TRIM preview first.";return;}if((op==Operation::EnableCompression||op==Operation::DisableCompression)&&!compressionChangeAllowed(compressionEvidence(),op==Operation::EnableCompression)){ui.message="Current swap/compression evidence is ineligible or unavailable.";return;}if(op==Operation::Clean&&(!ui.cleanPreview||std::chrono::steady_clock::now()>ui.previewExpires)){ui.message="Run Preview autoclean successfully before cleaning.";return;}if(unit.size()>40){ui.message="Service name too long for exact confirmation; refused.";return;}if(!cmd){ui.message="Action refused by scope or protected-service policy.";return;}if(getuid()==0||getuid()!=geteuid()){ui.message="Use an ordinary desktop account. Review refused.";return;}ui.operation=op;ui.mutationUnit=serviceMutation(op)?unit:std::string{};ui.planned=std::move(cmd);ui.expires=std::chrono::steady_clock::now()+std::chrono::seconds(30);ui.pending=4;ui.message=op==Operation::CompositorEnable?"Enable XFCE compositor for your current desktop?":op==Operation::CompositorDisable?"Disable XFCE compositor? May cause tearing; enable to restore.":op==Operation::TrimTimerEnable?"Enable and start distribution fstrim.timer? A missed scheduled TRIM may run immediately.":op==Operation::TrimTimerDisable?"Disable and stop distribution fstrim.timer? Re-enable to restore scheduled TRIM.":op==Operation::ProtectedRootScan?"Authorize a bounded read-only root filesystem scan? Only aggregate counts and sizes are returned; no files are changed.":op==Operation::CheckPackages?"Check package dependencies with administrator authorization?":op==Operation::ConfigurePackages?"Configure pending packages? Mandatory app backup and OS restore point; may restart services.":op==Operation::PreviewUpgrade?"Simulate package upgrades only? No installation.":op==Operation::ApplyUpgrade?"Upgrade installed packages (no removals)? Mandatory app backup and OS restore point; plan rechecked.":op==Operation::PreviewRepair?"Simulate dependency repair with no removals?":op==Operation::ApplyRepair?"Repair dependencies (no removals)? Mandatory app backup and OS restore point; plan rechecked.":op==Operation::PreviewTrim?"Authorize root filesystem TRIM dry-run?":op==Operation::TrimRoot?"Discard unused blocks on root filesystem only?":op==Operation::EnableCompression?"Enable runtime zswap? Uses RAM and CPU for compression.":op==Operation::DisableCompression?"Disable new runtime zswap compression?":op==Operation::PreviewClean?"Authorize an APT cleanup simulation only (no changes)?":op==Operation::Refresh?"Refresh APT package lists with administrator authorization?":op==Operation::Clean?"Delete obsolete downloaded APT archives? This cannot be undone." :op==Operation::WifiEnable?"Enable Wi-Fi radio?":op==Operation::WifiDisable?"Disable Wi-Fi? This may disconnect your network.":op==Operation::PowerBalanced?"Set the balanced power profile?":op==Operation::PowerSaver?"Set the power-saver profile?":op==Operation::PowerPerformance?"Set performance profile? Battery use and heat may increase.":op==Operation::FirewallStatus?"Authorize read-only firewall status inspection?":(op==Operation::StartSystemService?"Start system service ":op==Operation::StopSystemService?"Stop system service (may interrupt apps) ":op==Operation::RestartSystemService?"Restart system service (may interrupt apps) ":op==Operation::RestartUserService?"Restart user service (may interrupt apps) ":op==Operation::StartService?"Start user service ":"Stop user service (may interrupt apps) ")+unit+"?";};
    auto navigate=[&](GuiPage page,bool loadReport=true){
        ui.reportSearchEditing=false;ui.reportSearch.clear();ui.reportFocus=false;
        ui.palette.close();
        resetMonitor();
        ui.cancel();ui.settingsPage=false;ui.aiPage=false;ui.hubPage=ui.backupPage=ui.scanPage=ui.performancePage=ui.tasks=ui.startupPage=ui.maintenancePage=ui.toolsPage=ui.advancedPage=ui.storagePage=false;
        ui.offlineTarget.reset();ui.offlineChecked.reset();ui.offlineSelected.reset();ui.packagePreview=0;ui.cleanPreview=ui.trimPreview=false;ui.serviceListFresh=false;ui.selectedService.reset();ui.selected.reset();ui.startupSelected.reset();ui.page=ui.outputPage=0;ui.taskSearch=false;ui.backupEditing=false;ui.output.clear();c.focus=-1;
        switch(page){
        case GuiPage::Overview:ui.message="Overview. Choose a reviewed action.";break;
        case GuiPage::Performance:ui.performancePage=true;ui.performanceView=PerformanceView::Summary;ui.message="Select a resource card for details. Select again for summary.";break;
        case GuiPage::Processes:ui.tasks=true;ui.taskFrozen=ui.samplingPaused;ui.taskQuery.clear();refreshTasks(true);ui.message="Select a process to review.";break;
        case GuiPage::Storage:ui.maintenancePage=ui.storagePage=true;ui.offlineList.clear();launch(Operation::OfflineInventory);break;
        case GuiPage::Startup:ui.startupPage=true;ui.startupList=ui.startup.scan();ui.packages=auditPackages();ui.message=ui.startupList.status;break;
        case GuiPage::Services:ui.maintenancePage=true;ui.services.clear();launch(ui.serviceInventory());break;
        case GuiPage::SystemTools:ui.maintenancePage=ui.toolsPage=true;ui.compression=compressionEvidence();ui.message="System tools: select a reviewed action.";break;
        case GuiPage::Network:ui.maintenancePage=ui.advancedPage=true;ui.message="Network, power and diagnostics.";break;
        case GuiPage::Recovery:ui.backupPage=true;ui.message="Enter the source and a new destination path.";break;
        case GuiPage::AiRecovery:ui.hubPage=true;ui.aiPage=true;ui.aiRequest.clear();ui.aiEvidence.clear();ui.report="Start Intelligent diagnosis offline, or request optional online opinions. AI lab is separate. Nothing is sent by opening this workspace.\n";ui.message="Run intelligent diagnosis, review findings, then open a native repair review.";break;
        case GuiPage::Reports:ui.hubPage=true;for(std::size_t i=0;i<ui.available.size();++i)ui.available[i]=desktopAvailable(i);ui.report="Local health report not yet collected.\n";ui.message="Desktop tools and local report.";if(loadReport){try{ui.deepReading=std::async(std::launch::async,[]{return healthReport(collectHealth(),collectPressure(),inspect(256));});ui.healthReading=true;ui.message="Collecting local health report in background...";}catch(...){ui.message="Report worker could not start.";}}break;
        }
    };
    auto deepDiagnosis=[&](){
        if(ui.busy())return;
        try{ui.autoWebResearch=automaticPublicResearchEnabled();const bool web=ui.autoWebResearch;ui.deepReading=std::async(std::launch::async,[web]{(void)storageMaintenanceHold();auto result=offlineHybridDiagnosis(intelligentDiagnosis());if(web)try{result+="\n"+publicSystemResearch();}catch(...){result+="\nPublic research unavailable; local evidence retained.\n";}return result;});ui.report="Collecting bounded local diagnostic evidence...\nNo raw log upload or changes.\n";ui.outputPage=0;ui.message="Deep diagnosis running; review evidence and coverage when complete.";}
        catch(...){ui.message="Diagnostic worker could not start.";}
        dirty=true;
    };
    auto previewAi=[&](){
        if(ui.busy())return;
        if(!ui.adaptiveAiEnabled){ui.cancel();deepDiagnosis();return;}
        if(ui.aiLabWorker.valid()){ui.aiLabAuto=false;ui.message="AI lab paused; wait for its active bounded request to finish, then run diagnosis.";dirty=true;return;}
        ui.aiLabAuto=false;
        ui.cancel();ui.aiRequest="consent-ready";ui.pending=11;ui.expires=std::chrono::steady_clock::now()+std::chrono::seconds(60);
        ui.message="Run adaptive diagnosis? Synthetic tests and fixed categories/votes go only to reviewed free services. Public web queries also run. Services may see your IP and retain requests. No raw logs, account data or repair authorization.";
        dirty=true;
    };
    auto openSettings=[&](){navigate(GuiPage::Overview);ui.settingsPage=true;ui.legacy=readLegacyPreferences();ui.message="Settings are local; legacy installation is unchanged.";};
    auto checkUpdates=[&](bool automatic){
        if(ui.updateChecking.valid())return;
        ui.updateCandidate={};ui.updateSchedule.attempted(UpdateSchedule::Clock::now());
        ui.automaticCheck=automatic;ui.discardAutomatic=false;ui.updateStatus="Checking signed updates (read-only)...";
        try{ui.updateChecking=std::async(std::launch::async,[]{return discoverNativeUpdate();});}
        catch(...){ui.automaticCheck=false;ui.updateStatus="Update check could not start.";}
        if(!automatic){ui.report="Checking package identity and signed native update channel...\n";ui.message="Read-only update discovery; no installation.";}
        dirty=true;
    };
    while(running){
        clipboard.expire();
        if(ui.aiLabWorker.valid()&&ui.aiLabWorker.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{auto result=ui.aiLabWorker.get();if(mapped&&ui.aiPage&&ui.aiLabAuto&&!ui.busy()&&!ui.pending){ui.report=std::move(result);ui.outputPage=0;ui.message="AI lab cycle complete. Eligible models are retested automatically; no repair authorized.";dirty=true;}}catch(...){ui.aiLabAuto=false;if(ui.aiPage){ui.message="AI lab worker failed; stopped.";dirty=true;}}}
        const auto labNow=std::chrono::steady_clock::now();
        if(ui.aiLabAuto&&labNow>=ui.aiLabExpires){ui.aiLabAuto=false;if(ui.aiPage){ui.message="AI lab session expired. Re-enable explicitly to continue.";dirty=true;}}
        if(!smoke&&ui.adaptiveAiEnabled&&ui.aiLabAuto&&mapped&&ui.aiPage&&!ui.busy()&&!ui.pending&&!ui.palette.active()&&!ui.aiLabWorker.valid()&&labNow>=ui.aiLabNext){ui.aiLabNext=labNow+std::chrono::minutes(1);try{ui.aiLabWorker=std::async(std::launch::async,[]{return adaptiveAiQualification();});ui.message="AI lab checking eligible free routes; cooldowns enforced.";dirty=true;}catch(...){ui.aiLabAuto=false;ui.message="AI lab could not start.";dirty=true;}}

        if(ui.reviewVisible){auto v=ui.repairReview.snapshot();if(v.request!=ui.reviewView.request||v.waiting!=ui.reviewView.waiting||v.transcript!=ui.reviewView.transcript||v.running!=ui.reviewView.running||v.cancelled!=ui.reviewView.cancelled||v.overflow!=ui.reviewView.overflow){if(v.request!=ui.reviewView.request||v.waiting!=ui.reviewView.waiting||v.transcript!=ui.reviewView.transcript){ui.reviewPage=ui.reviewSeen=0;ui.reviewAnswer.clear();}ui.reviewView=std::move(v);c.frameReady=false;dirty=true;}}

        const bool repairWasActive=ui.desktop.repairPassActive();ui.desktop.reap();if(repairWasActive&&!ui.desktop.repairPassActive()){ui.message="Repair terminal closed. Review receipts and refresh diagnosis; no success assumed.";dirty=true;}
        if(ui.desktopKeeping.valid()&&ui.desktopKeeping.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{if(ui.desktopKeeping.get()){if(ui.keepingTheme)ui.themeRestore.reset();else ui.pointerRestore.reset();ui.message="Current value retained; recovery receipt preserved. No symptom claim.";}else ui.message="Keep decision not verified; review current value again.";}catch(...){ui.message="Keep decision uncertain; review recovery record.";}dirty=true;}
        if(ui.pointerReviewing.valid()&&ui.pointerReviewing.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{auto review=ui.pointerReviewing.get();if(mapped&&!ui.pointerReviewCancelled){ui.pointerRestore.reset();}if(review.plan&&mapped&&!ui.pointerReviewCancelled){ui.cancel();if(review.reversal){ui.pointerRestore=review.plan;ui.pending=14;}else{ui.pointerPlan=review.plan;ui.pending=9;}ui.expires=std::chrono::steady_clock::now()+std::chrono::seconds(30);ui.message=review.reversal?"Prior pointer trial: "+pointerRepairReview(*review.plan)+" Keep current ends the trial, not symptom acceptance.":pointerRepairReview(*review.plan);}else ui.message=review.message;}catch(...){ui.message="Pointer review failed; no change.";}dirty=true;}
        if(ui.pointerApplying.valid()&&ui.pointerApplying.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{auto trial=ui.pointerApplying.get();ui.report=trial.report;ui.completedPointerTrial.reset();ui.pointerRestore=reviewedPointerReversal(trial);if(trial.eligible){ui.completedPointerTrial=std::move(trial);ui.symptomExpires=std::chrono::steady_clock::now()+std::chrono::minutes(20);ui.message="Repeat original tests, then Record result.";}else ui.message=ui.pointerRestore?"Outcome learning unavailable; Restore pointer is available.":"No eligible verified trial; review evidence before retry.";}catch(...){ui.report="Setting outcome uncertain; inspect before retry.\n";ui.message="Setting worker failed.";}ui.outputPage=0;dirty=true;}
        if(ui.pointerRestoring.valid()&&ui.pointerRestoring.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{auto result=ui.pointerRestoring.get();ui.report=result.report;ui.outputPage=0;if(result.state==PointerRepairState::Verified&&result.durableOutcome){ui.pointerRestore.reset();ui.message="Original pointer setting restored and verified.";}else ui.message="Reversal not verified; inspect current setting before any new review.";}catch(...){ui.message="Reversal outcome uncertain; inspect current state.";}dirty=true;}
        if(ui.serviceReading.valid()&&ui.serviceReading.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{std::istringstream in(ui.serviceReading.get());std::string line;ui.output.clear();while(std::getline(in,line)){for(std::size_t i=0;i<std::max<std::size_t>(1,line.size())&&ui.output.size()<1500;i+=88)ui.output.push_back(line.substr(i,88));}ui.outputPage=0;ui.message="Selected service evidence ready. Review output before repair.";}catch(...){ui.message="Service evidence unavailable; no change.";}dirty=true;}
        if(ui.pointerRecording.valid()&&ui.pointerRecording.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{switch(ui.pointerRecording.get()){case SymptomAcceptance::Recorded:ui.message="User symptom result saved to local learning. Other faults remain independent.";break;case SymptomAcceptance::Stale:ui.message="Setting changed or unavailable; symptom learning refused.";break;case SymptomAcceptance::ReceiptFailed:ui.message="Symptom receipt not durable; no learning saved.";break;case SymptomAcceptance::LearningFailed:ui.message="Receipt saved; learning write not verified. No automatic retry.";break;default:ui.message="Result no longer eligible; no learning saved.";break;}}catch(...){ui.message="Outcome recording uncertain; no automatic retry.";}ui.report=pointerLearningReport();ui.outputPage=0;dirty=true;}
        if(ui.completedPointerTrial&&std::chrono::steady_clock::now()>ui.symptomExpires){ui.completedPointerTrial.reset();if(ui.pending==12)ui.cancel();ui.message="Symptom result expired; no learning recorded.";dirty=true;}
        if(ui.themeReviewing.valid()&&ui.themeReviewing.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{auto review=ui.themeReviewing.get();if(mapped&&!ui.themeReviewCancelled)ui.themeRestore.reset();if(review.plan&&mapped&&!ui.themeReviewCancelled){ui.cancel();ui.themePlan=*review.plan;if(review.reversal)ui.themeRestore=review.plan;ui.pending=13;ui.expires=std::chrono::steady_clock::now()+std::chrono::seconds(30);ui.message=(review.reversal?"Restore original GTK theme ":"Change GTK theme ")+review.plan->before+" to "+review.plan->after+"? "+(review.reversal?"Keep current ends the trial, not symptom acceptance.":"Preserve private recovery receipt; reopen apps and retest. No system theme files changed.");}else ui.message=review.message;}catch(...){ui.message="GTK theme review unavailable.";}dirty=true;}
        if(ui.themeApplying.valid()&&ui.themeApplying.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{auto result=ui.themeApplying.get();ui.report=result.report;ui.outputPage=0;ui.message=result.state==PointerRepairState::Verified?"GTK theme setting verified; repeat symptom tests.":"Theme change not verified; review report before retrying.";if(result.state==PointerRepairState::Verified&&result.durableOutcome&&ui.themeInFlight){if(ui.themeReversing)ui.themeRestore.reset();else ui.themeRestore=ThemeRepair{ui.themeInFlight->after,ui.themeInFlight->before};}}catch(...){ui.message="GTK theme outcome uncertain; inspect current state.";}ui.themeInFlight.reset();ui.themeReversing=false;dirty=true;}
        if(ui.maintenanceChecking.valid()&&ui.maintenanceChecking.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{ui.message=ui.maintenanceChecking.get();}catch(...){ui.message="Verification worker failed; inspect current state before retrying.";}ui.output.push_back(ui.message);ui.outputPage=0;dirty=true;}
        if(ui.cacheApplying.valid()&&ui.cacheApplying.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{auto result=ui.cacheApplying.get();const auto status=!result.completed||result.skipped?LearningResult::Failure:result.removed?LearningResult::Applied:LearningResult::NoEffect;const bool recorded=rememberOutcome({ui.cacheContext,ui.cacheAction,status,status==LearningResult::Applied?result.bytes:0,result.availableBefore,result.availableAfter});ui.message="Removed "+std::to_string(result.removed)+", skipped "+std::to_string(result.skipped)+", "+std::to_string(result.bytes)+" logical bytes. "+result.status+(recorded?"":" History not saved.");}catch(...){ui.message="Cleanup worker failed. Inspect outcome; no automatic retry.";}dirty=true;}
        if(ui.deepReading.valid()&&ui.deepReading.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{ui.report=ui.deepReading.get();ui.message=ui.healthReading?"Local health report refreshed.":ui.aiReading?"Research finished. Read the result for AI availability and source coverage; no repair authorized.":ui.storagePreflightReading?"Storage preflight complete. Review backing image, active users and recovery guidance.":ui.publicResearchReading?"Research finished; verify public source leads before repair.":(ui.aiPage?"Local checks complete. Review findings or run intelligent diagnosis.":"Evidence ready. Review the findings before applying any repair.");}catch(...){ui.report="Diagnosis unavailable: worker failed.\n";ui.message="Diagnostic worker failed.";}ui.publicResearchReading=false;ui.storagePreflightReading=false;ui.aiReading=false;ui.healthReading=false;ui.outputPage=0;dirty=true;}
        if(ui.smartReading.valid()&&ui.smartReading.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{ui.report=ui.smartReading.get();ui.message="SMART request finished. Review availability and coverage.";}catch(...){ui.report="SMART evidence unavailable: worker failed.\n";ui.message="SMART worker failed.";}ui.outputPage=0;dirty=true;}
        if(ui.scanning.valid()&&ui.scanning.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{auto r=ui.scanning.get();std::istringstream in(storageReport(r));std::string line;ui.scanRows.clear();while(std::getline(in,line))ui.scanRows.push_back(line);ui.outputPage=0;ui.message=r.complete?"Storage scan complete within its scope.":"Storage scan partial or unavailable; review coverage.";}catch(...){ui.message="Storage scan failed.";}dirty=true;}
        if(ui.copying.valid()&&ui.copying.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{auto result=ui.copying.get();ui.message=result.message;ui.backupDigest=result.sha256;}catch(const std::exception&){ui.message="Copy worker failed. Inspect the destination before retrying.";}dirty=true;}
        if(ui.updateChecking.valid()&&ui.updateChecking.wait_for(std::chrono::seconds(0))==std::future_status::ready&&(!ui.automaticCheck||(!ui.busy()&&!ui.pending))){
            const bool automatic=ui.automaticCheck;
            try{auto result=ui.updateChecking.get();if(!automatic||(!ui.discardAutomatic&&automaticUpdateEnabled())){
                ui.updateCandidate=std::move(result);const auto detail=ui.updateCandidate.reason+(ui.updateCandidate.version.empty()?"":" Version: "+ui.updateCandidate.version);
                ui.updateStatus=ui.updateCandidate.newer?"Signed update available: "+ui.updateCandidate.version:detail;
                if(!automatic){ui.report.clear();std::istringstream words(detail);std::string word,row;while(words>>word){if(!row.empty()&&row.size()+word.size()+1>64){ui.report+=row+"\n";row.clear();}if(!row.empty())row+=' ';row+=word;}if(!row.empty())ui.report+=row+"\n";ui.message="Update discovery finished. No installation performed.";ui.outputPage=0;}
            }else ui.updateStatus="Automatic check disabled; result discarded.";}catch(...){ui.updateCandidate={};ui.updateStatus="Update discovery failed. No changes made.";if(!automatic)ui.message=ui.updateStatus;}
            ui.automaticCheck=false;dirty=true;
        }
        if(auto result=ui.job.poll()){const bool lockRequested=!mapped||ui.revokeAdminAfterJob;if(lockRequested){ui.job.lockAdmin();ui.revokeAdminAfterJob=false;}ui.message="Command exit: "+std::to_string(result->code)+(result->truncated?" (output capped)":"")+". Review output; success is not a repair guarantee.";if(ui.operation==Operation::BootTiming){ui.report="Systemd boot timing (read-only)\n";if(result->code==0&&!result->truncated){std::istringstream lines(result->output);std::string line;while(std::getline(lines,line)){if(line.rfind("Startup finished in ",0)==0||line.find(" reached after ")!=std::string::npos){for(auto& ch:line)if(static_cast<unsigned char>(ch)<32||static_cast<unsigned char>(ch)>=127)ch='?';ui.report+=line.substr(0,256)+"\n";}}if(ui.report=="Systemd boot timing (read-only)\n")ui.report+="No recognized timing evidence.\n";}else ui.report+="Boot timing unavailable (systemd or boot record inaccessible).\n";ui.outputPage=0;ui.message="Boot timing report; no services changed.";}if(ui.operation==Operation::DiskInventory){result->output=diskInventoryReport(result->output,result->code==0,result->truncated);ui.message="Structured storage inventory; not SMART health evidence.";}if(ui.operation==Operation::DiagnoseJournal){const auto finding=diagnoseJournal(result->output,result->code==0,result->truncated);result->output=diagnosticReport(finding);const bool saved=rememberAnalysis(finding);ui.message=saved?"Diagnostic sample saved privately. View Local learning history.":"Diagnostic sample unavailable or history not saved.";}std::istringstream in(result->output);std::string line;ui.output.clear();ui.outputPage=0;bool displayComplete=true;while(std::getline(in,line)){for(auto& ch:line)if(static_cast<unsigned char>(ch)<32||static_cast<unsigned char>(ch)>=127)ch='?';for(std::size_t offset=0;offset<std::max<std::size_t>(1,line.size());offset+=88){if(ui.output.size()>=1500){displayComplete=false;break;}ui.output.push_back(line.substr(offset,88));}if(!displayComplete)break;}if(ui.operation==Operation::ProtectedRootScan){ui.scanRows=ui.output;ui.outputPage=0;ui.message=result->code==0?"Protected scan returned aggregate evidence; review coverage.":"Protected scan refused or unavailable.";}if(ui.operation==Operation::PreviewClean){ui.cleanPreview=result->code==0&&!result->truncated;ui.previewExpires=std::chrono::steady_clock::now()+std::chrono::seconds(60);if(ui.cleanPreview)ui.message="Preview ready: inspect output, then Apply cache cleanup to review the change.";}if(ui.operation==Operation::Clean)ui.cleanPreview=false;
    if(ui.operation==Operation::PreviewUpgrade||ui.operation==Operation::PreviewRepair){auto token=result->code==0&&!result->truncated&&displayComplete?aptPlanToken(ui.operation==Operation::PreviewUpgrade?"upgrade":"repair",result->output):std::nullopt;ui.packageToken=token.value_or("");ui.packagePreview=token?(ui.operation==Operation::PreviewUpgrade?1:2):0;ui.message=token?"Plan ready: inspect output (PgUp/PgDn), then Apply to review and authorize.":"Package plan incomplete or unsafe; no package changes authorized.";ui.packageExpires=std::chrono::steady_clock::now()+std::chrono::seconds(60);}
    if(ui.operation==Operation::ApplyUpgrade||ui.operation==Operation::ApplyRepair){ui.packagePreview=0;}
    if(ui.operation==Operation::InstallNativeUpdate){ui.job.lockAdmin();ui.updateCandidate={};ui.updateStatus=result->code==0?"Update installed; restart required.":"Update outcome not verified; inspect package state.";ui.report=result->code==0?"Installed version verified. Close and restart SysPulse.\n":"Update failed or refused. Inspect package state and administrator journal before retrying.\n";std::istringstream updateOutput(result->output);std::string updateLine;while(std::getline(updateOutput,updateLine)){if(updateLine.rfind("Verified prior package retained",0)==0){const auto pathStart=updateLine.find("/var/lib/");if(pathStart!=std::string::npos)ui.report+="Recovery archive:\n"+updateLine.substr(pathStart)+"\n";}}ui.message=result->code==0?"Native update installed. Restart required.":"Update not verified. No automatic retry.";}
    if(ui.operation==Operation::PreviewTrim){ui.trimPreview=result->code==0&&!result->truncated;ui.trimExpires=std::chrono::steady_clock::now()+std::chrono::seconds(60);if(ui.trimPreview)ui.message="TRIM preview ready: inspect output, then Apply root TRIM.";}if(ui.operation==Operation::TrimRoot)ui.trimPreview=false;if(ui.operation==Operation::EnableCompression||ui.operation==Operation::DisableCompression)ui.compression=compressionEvidence();if(ui.operation==Operation::OfflineInventory){
            auto list=result->code==0&&!result->truncated?offlineDevices(result->output):std::nullopt;
            if(ui.offlineRevalidate){ui.offlineRevalidate=false;
                if(!list||!ui.offlineTarget||std::find(list->begin(),list->end(),*ui.offlineTarget)==list->end()||!mapped){ui.offlineTarget.reset();ui.offlineChecked.reset();ui.message="Device changed, mounted, unavailable or review cancelled.";}
                else{auto cmd=commandFor(Operation::OfflineInfo,ui.offlineTarget->path);if(cmd&&ui.job.start(*cmd)){ui.operation=Operation::OfflineInfo;ui.message="Verifying UDisks device identity...";}else{ui.offlineTarget.reset();ui.offlineChecked.reset();ui.message="UDisks utility missing or refused.";}}
            }else{ui.offlineList=list?*list:std::vector<OfflineDevice>{};ui.offlineSelected.reset();ui.offlineChecked.reset();ui.page=0;ui.message=!list?"Cannot verify offline device inventory.":ui.offlineList.empty()?"No eligible unmounted ext filesystem found.":"Select an eligible offline device.";}
        }else if(ui.operation==Operation::OfflineInfo){
            auto object=result->code==0&&!result->truncated&&ui.offlineTarget&&mapped?offlineStructuredObject(result->output,*ui.offlineTarget):std::nullopt;
            auto op=ui.offlineFix?Operation::OfflineRepair:Operation::OfflineCheck;
            auto cmd=object?commandFor(op,*object):std::nullopt;
            if(cmd&&ui.job.start(*cmd)){ui.operation=op;ui.message="Waiting for UDisks. Do not disconnect or shut down.";}
            else{ui.offlineTarget.reset();ui.offlineChecked.reset();ui.message="UDisks identity changed, unavailable or action refused.";}
        }else if(ui.operation==Operation::OfflineCheck||ui.operation==Operation::OfflineRepair){
            int answer=result->code==0&&!result->truncated?offlineReply(result->output):-1;ui.offlineChecked.reset();
            if(answer==1)ui.message=ui.operation==Operation::OfflineRepair?"UDisks reported repair success. Run a fresh check.":"UDisks reported filesystem consistent.";
            else if(answer==0&&ui.operation==Operation::OfflineCheck&&ui.offlineTarget){ui.offlineChecked=ui.offlineTarget;ui.offlineCheckedAt=std::chrono::steady_clock::now();ui.message="UDisks reported inconsistency. Back up before reviewing repair.";}
            else ui.message="Filesystem operation not confirmed; inspect UDisks before retrying.";
            ui.offlineTarget.reset();
        }else if(ui.operation==Operation::CompositorEnable||ui.operation==Operation::CompositorDisable||ui.operation==Operation::TrimTimerEnable||ui.operation==Operation::TrimTimerDisable){if(result->code==0&&!result->truncated&&mapped){const bool compositor=ui.operation==Operation::CompositorEnable||ui.operation==Operation::CompositorDisable;auto cmd=commandFor(compositor?Operation::CompositorStatus:Operation::TrimTimerStatus);if(cmd&&ui.job.start(*cmd)){ui.routineVerification=ui.operation;ui.operation=compositor?Operation::CompositorStatus:Operation::TrimTimerStatus;ui.message="Change returned success; reading current state for verification.";}else ui.message="Change returned success, but read-back unavailable; verify manually.";}}else if(ui.routineVerification&&(ui.operation==Operation::CompositorStatus||ui.operation==Operation::TrimTimerStatus)){ui.message=routineStateMatches(*ui.routineVerification,*result)?"Requested setting verified by read-back.":"Requested setting not verified; inspect output before retrying.";ui.routineVerification.reset();}else if(ui.operation==Operation::ListServices||ui.operation==Operation::ListSystemServices||ui.operation==Operation::ListFailedUserServices||ui.operation==Operation::ListFailedSystemServices){ui.services=result->code==0&&!result->truncated?parseServices(result->output):std::vector<Service>{};std::stable_partition(ui.services.begin(),ui.services.end(),[](const Service& x){return x.state=="failed";});ui.serviceListFresh=result->code==0&&!result->truncated&&!ui.services.empty();ui.serviceExpires=std::chrono::steady_clock::now()+std::chrono::seconds(60);ui.page=0;ui.selectedService.reset();}else if(ui.operation==Operation::StartService||ui.operation==Operation::StopService||ui.operation==Operation::RestartUserService||ui.operation==Operation::StartSystemService||ui.operation==Operation::StopSystemService||ui.operation==Operation::RestartSystemService){ui.serviceListFresh=false;ui.services.clear();ui.selectedService.reset();}if(ui.job.adminStatus().find("inspect outcome")!=std::string::npos)ui.message="Administrator outcome uncertain. Inspect system state; no automatic retry.";else if(needsPostCheck(ui.operation)&&result->code==0&&!result->truncated){try{const auto op=ui.operation;const auto unit=ui.mutationUnit;ui.maintenanceChecking=std::async(std::launch::async,[op,unit]{return verifyMaintenanceOutcome(op,unit);});ui.message="Command returned success; verifying current state independently...";}catch(...){ui.message="Verification unavailable; inspect state before retrying.";}}else if(lockRequested)ui.message+=" Admin locked.";dirty=true;}
        while(XPending(d)){XEvent ev;XNextEvent(d,&ev);
        std::optional<std::string> pasted;
        if(clipboard.handle(ev,pasted)){
            if(pasted&&!ui.pending&&!ui.busy()&&!ui.palette.active()&&mapped){
                if(ui.tasks&&ui.taskSearch){if(ui.taskEditor.apply(ui.taskQuery,EditKey::Insert,false,*pasted,128)){ui.selected.reset();ui.page=0;ui.taskRows=filterTasks(ui.taskModel,ui.taskQuery,ui.taskSort);}dirty=true;}
                else if(ui.hubPage&&ui.aiPage&&ui.reportSearchEditing){ui.reportEditor.apply(ui.reportSearch,EditKey::Insert,false,*pasted,128);dirty=true;}
                else if(ui.backupPage&&ui.backupEditing){auto& field=ui.backupField?ui.backupDestination:ui.backupSource;ui.cancel();ui.backupEditor().apply(field,EditKey::Insert,false,*pasted,240);dirty=true;}
            }
            continue;
        }
        if(ev.type==KeyPress||ev.type==ButtonPress||ev.type==FocusOut||ev.type==UnmapNotify||ev.type==ConfigureNotify)clipboard.cancel();
#if defined(SYSPULSE_GUI_CAIRO)
        #if defined(SYSPULSE_GUI_RANDR)
        if(randr&&(ev.type==randrEvent+RRScreenChangeNotify||ev.type==randrEvent+RRNotify)){displayRefresh=true;continue;}
#endif
        if(ev.xany.window==RootWindow(d,s)){if((ev.type==PropertyNotify&&ev.xproperty.atom==XA_RESOURCE_MANAGER)||ev.type==ConfigureNotify)displayRefresh=true;continue;}
#endif
        if(ev.type==MappingNotify){XRefreshKeyboardMapping(&ev.xmapping);continue;}
        if(XFilterEvent(&ev,w))continue;
        switch(ev.type){case FocusIn:if(ic)XSetICFocus(ic);break;case FocusOut:if(ic)XUnsetICFocus(ic);ui.reportSearchEditing=false;dirty=true;break;case Expose:dirty=true;break;case MotionNotify:{auto hit=[&](int x,int y){for(std::size_t i=0;i<c.targets.size();++i)if(c.targets[i].contains(x,y))return i;return c.targets.size();};const auto before=hit(c.mouseX,c.mouseY);c.mouseX=logicalPixels(ev.xmotion.x,activeScale);c.mouseY=logicalPixels(ev.xmotion.y,activeScale);if(before!=hit(c.mouseX,c.mouseY)&&!ui.busy())dirty=true;break;}case LeaveNotify:c.mouseX=c.mouseY=-1;dirty=true;break;case ConfigureNotify:
#if defined(SYSPULSE_GUI_CAIRO)
        displayRefresh=true;
#endif
        if(ev.xconfigure.width==physicalW&&ev.xconfigure.height==physicalH)break; // A move or redundant notification is not a resize.
        ui.repairCatalog=false;ui.repairHost.clear();ui.closeRecoveryForm();ui.closeTechnologyForm();if(ui.reviewVisible){ui.repairReview.cancel();ui.reviewSeen=0;ui.reviewAnswer.clear();}ui.palette.close();physicalW=ev.xconfigure.width;physicalH=ev.xconfigure.height;activeScale=fitGuiScale(wantedScale,physicalW,physicalH);width=logicalPixels(physicalW,activeScale);height=logicalPixels(physicalH,activeScale);ui.outputPage=0;c.focus=-1;c.frameReady=false;c.clearTargets();if(ui.pending){ui.cancel();ui.message="Review cancelled after resize. Review the action again.";}dirty=true;break;case UnmapNotify:ui.repairCatalog=false;ui.repairHost.clear();ui.closeRecoveryForm();ui.closeTechnologyForm();if(ui.reviewVisible){ui.repairReview.cancel();ui.reviewSeen=0;ui.reviewAnswer.clear();}ui.palette.close();if(!ui.job.lockAdmin())ui.revokeAdminAfterJob=true;mapped=false;c.frameReady=false;c.focus=-1;ui.deviceBaseline.reset();ui.deviceRows.clear();ui.transferHistory.clear();if(!ui.copying.valid()&&!ui.cacheApplying.valid())ui.cancel();ui.serviceListFresh=false;ui.selectedService.reset();ui.offlineTarget.reset();ui.offlineChecked.reset();ui.offlineRevalidate=false;ui.packagePreview=0;ui.trimPreview=false;ui.cleanPreview=false;if(!ui.copying.valid())ui.message="Review cancelled when hidden.";break;case MapNotify:mapped=true;resetMonitor();if(!ui.samplingPaused){rates.reset();ui.history.push({});}dirty=true;break;case ClientMessage:if(static_cast<Atom>(ev.xclient.data.l[0])==close){if(ui.reviewVisible&&ui.repairReview.active())ui.repairReview.cancel();if(ui.closeAllowed())running=false;else{ui.message="Operation in progress; close after it finishes.";dirty=true;}}break;case ButtonPress:{
            const GuiLayout layout(width);[[maybe_unused]] int& logicalWidth=width;const int realX=logicalPixels(ev.xbutton.x,activeScale),y=logicalPixels(ev.xbutton.y,activeScale),x=realX-layout.sidebar,width=layout.content,bw=(width-80-30)/4;
            if(!c.frameReady)break;
            if(c.modalScope&&ev.xbutton.button==Button1&&std::any_of(c.disabled.begin(),c.disabled.end(),[&](const auto& r){return r.contains(realX,y);}))break;
            if(ev.xbutton.button==Button1){ui.reportSearchEditing=false;if(c.modalScope){for(std::size_t i=0;i<c.targets.size();++i)if(c.targets[i].contains(realX,y)){c.focus=static_cast<int>(i);break;}}}
            if(ui.technologyFormVisible){if(ui.technologyManager){
                if(ev.xbutton.button==Button1){const TechnologyManagerLayout m{layout.sidebar+width,height};const auto& ids=optionalTechnologyIds();
                    for(unsigned i=0;i<ids.size();++i)if(m.choice(static_cast<int>(i)).contains(realX,y))ui.technologyChoice=i;
                    if(m.action(0).contains(realX,y))ui.closeTechnologyForm();
                    else if(!ui.busy()&&m.action(3).contains(realX,y)){const std::string id(ids[ui.technologyChoice]);if(!technologyInstallPackage(id).empty()){ui.closeTechnologyForm();navigate(GuiPage::Reports,false);const bool opened=ui.desktop.launchTechnologySetup(id);ui.report=opened?"Separate native maintenance wizard opened with selected tool. No approval or package action has been performed. It checks storage safety and requires a fresh reviewed plan.\n":"Installed native maintenance wizard unavailable or untrusted. No package action performed.\n";ui.message=opened?"Review in the maintenance wizard.":"Installation review unavailable.";}}
                    else if(!ui.busy()&&(m.action(1).contains(realX,y)||m.action(2).contains(realX,y))){const std::string id(ids[ui.technologyChoice]);const bool fixture=m.action(2).contains(realX,y);
                        if(!fixture||!technologyQualificationPrerequisites(id).empty()){ui.closeTechnologyForm();navigate(GuiPage::Reports,false);try{ui.deepReading=std::async(std::launch::async,[id,fixture]{return fixture?technologyQualification(id).report:technologyPackagePlan(id).report;});ui.report="Collecting "+id+(fixture?" disposable fixture evidence...\n":" package preview...\n");ui.message=fixture?"Private disposable data only.":"Offline APT simulation only.";}catch(...){ui.message="Technology worker unavailable.";}}
                    }
                }c.frameReady=false;dirty=true;break;
            }if(ui.applicationForm){if(ev.xbutton.button==Button1&&y>=height-40&&y<height-10){if(realX>=28&&realX<188)ui.closeTechnologyForm();else if(realX>=200&&realX<390&&validApplicationPackage(ui.technologyPath)&&!ui.busy()){const auto name=ui.technologyPath;ui.closeTechnologyForm();navigate(GuiPage::Reports,false);try{ui.deepReading=std::async(std::launch::async,[name]{return applicationReview(name);});ui.report="Inspecting package metadata and simulation...\n";ui.message="Read-only application review.";}catch(...){ui.message="Package review unavailable.";}}}c.frameReady=false;dirty=true;break;}if(ev.xbutton.button==Button1){const int tw=(layout.sidebar+width-80)/2;for(unsigned i=0;i<evidenceLabels.size();++i)if(GuiRect{28+static_cast<int>(i%2)*(tw+24),90+42*static_cast<int>(i/2),tw,30}.contains(realX,y)){ui.technologyChoice=i;ui.technologyPath.clear();ui.technologyEditor.reset(ui.technologyPath);c.focus=-1;}
                if(y>=height-40&&y<height-10){if(realX>=28&&realX<188)ui.closeTechnologyForm();else if(realX>=200&&realX<390&&!ui.technologyPath.empty()&&ui.technologyPath.front()=='/'&&!ui.busy()){const std::vector<std::string> args{evidenceRoutes[ui.technologyChoice],ui.technologyPath};ui.closeTechnologyForm();navigate(GuiPage::Reports,false);try{ui.deepReading=std::async(std::launch::async,[args]{const auto r=technologyOperation(args);return "Evidence status: "+std::to_string(r.status)+"\n"+r.report;});ui.report="Collecting selected local file evidence...\n";ui.message="Read-only evidence running.";}catch(...){ui.message="Evidence worker unavailable.";}}}c.frameReady=false;dirty=true;}break;}
            if(ui.recoveryFormVisible){if(ev.xbutton.button==Button1){const RecoverySelector selector{layout.sidebar+width,static_cast<int>(ui.recoveryForm.route)};const int route=selector.hit(realX,y);if(route>=0&&route!=selector.route){ui.recoveryForm.reset(static_cast<RecoveryRoute>(route));c.focus=-1;}else for(std::size_t i=0;i<ui.recoveryForm.count();++i)if(selector.field(static_cast<int>(i)).contains(realX,y))ui.recoveryForm.selected=i;if(y>=height-40&&y<height-10){if(realX>=28&&realX<188)ui.closeRecoveryForm();else if(realX>=200&&realX<390&&ui.recoveryForm.valid())ui.openRecoveryFormReview();}c.frameReady=false;dirty=true;}break;}
            if(ui.repairCatalog){if(ev.xbutton.button==Button1){const int fullWidth=layout.sidebar+width,tileW=(fullWidth-80)/2;for(unsigned i=0;i<9;++i){const int tx=28+static_cast<int>(i%2)*(tileW+24),ty=100+static_cast<int>(i/2)*54;if(realX>=tx&&realX<tx+tileW&&y>=ty&&y<ty+30){ui.openRepairRoute(i);break;}}if(ui.repairCatalog&&y>=452&&y<482){if(realX>=28&&realX<228)ui.openRepairRoute(9);else if(realX>=240&&realX<440)ui.openRepairRoute(10);else if(realX>=452&&realX<612)ui.openRepairRoute(11);}if(ui.repairCatalog&&realX>=28&&realX<328&&y>=492&&y<522){ui.recoveryForm.reset(RecoveryRoute::Initramfs);ui.recoveryFormVisible=true;}if(ui.repairCatalog&&realX>=28&&realX<188&&y>=height-40&&y<height-10){ui.repairCatalog=false;ui.repairHost.clear();}c.frameReady=false;dirty=true;}break;}
            if(ui.reviewVisible){if(ev.xbutton.button==Button1){if(y>=height-140&&y<height-110){if(realX>=24&&realX<124&&ui.reviewPage)--ui.reviewPage;else if(realX>=136&&realX<236&&ui.reviewPage+1<ui.reviewPages)++ui.reviewPage;}else if(y>=height-40&&y<height-10){if(realX>=28&&realX<218)ui.submitReview();else if(realX>=230&&realX<410){if(ui.repairReview.active())ui.repairReview.cancel();else{ui.report=ui.reviewView.transcript;ui.outputPage=0;ui.reviewVisible=false;ui.message="Repair review closed; inspect outcome before retrying.";}}}c.frameReady=false;dirty=true;}break;}
            if((ev.xbutton.button==Button4||ev.xbutton.button==Button5)&&!ui.pending&&!ui.palette.active()&&realX>=layout.sidebar){const bool down=ev.xbutton.button==Button5;std::size_t count=0,rows=1;if(ui.toolsPage){count=ui.output.size();rows=toolOutputRows(width,height,ui.toolGroup);}else if(ui.scanPage){count=ui.scanRows.size();rows=homeScanRows(height);}else if(ui.hubPage){count=reportRows(c,ui.report,layout.content-76).size();rows=ui.aiPage?aiReportRows(height,ui.reportFocus):desktopReportRows(height);}else if(ui.maintenancePage){const MaintenanceLayout ml{width,height};if(!ui.advancedPage&&!ui.storagePage&&ml.services().contains(x,y)){if(down&&ui.page<lastPage(ui.services.size(),ml.rows()))++ui.page;else if(!down&&ui.page)--ui.page;ui.selectedService.reset();dirty=true;break;}count=commandDisplayRows(c,ui.output,ui.advancedPage?width-76:ml.output().w-28).size();rows=ui.advancedPage?networkOutputRows(height):ml.outputRows();}if(count){if(down&&ui.outputPage<lastPage(count,rows))++ui.outputPage;else if(!down&&ui.outputPage)--ui.outputPage;c.frameReady=false;dirty=true;}break;}
            if(ui.busy()||ev.xbutton.button!=Button1)break;
            if(ui.palette.active()){if(!ui.pending){if(auto index=PaletteLayout(layout.sidebar+width,height).hit(realX,y,ui.palette.hits().size())){if(auto page=ui.palette.choose(*index))navigate(*page);}}else ui.palette.close();c.frameReady=false;dirty=true;break;}
            c.focus=-1;
            if(ui.pending&&(y<height-39||y>=height-9)){dirty=true;break;}
            if(std::any_of(c.disabled.begin(),c.disabled.end(),[&](const auto& r){return r.contains(realX,y);})){ui.message=ui.pending?ui.message:"Control unavailable until its prerequisite is satisfied.";dirty=true;break;}
            if(realX<layout.sidebar){if(!ui.pending){if(GuiRect{8,height-62,layout.sidebar-16,34}.contains(realX,y)){c.frameReady=false;openSettings();}else if(auto page=layout.navHit(realX,y)){c.frameReady=false;navigate(*page);}}dirty=true;break;}
            c.frameReady=false;dirty=true;
            if(ui.scanPage&&!ui.pending){if(y>=188&&y<218&&x>=38&&x<198){ui.scanRows.clear();ui.outputPage=0;ui.scanning=std::async(std::launch::async,[]{std::atomic_bool cancel{false};return scanAccountHome({},cancel);});ui.message="Scanning home storage...";}else if(y>=188&&y<218&&x>=208&&x<368){ui.scanPage=false;ui.message="Storage recovery.";}else if(y>=188&&y<218&&x>=378&&x<576){review(Operation::ProtectedRootScan);}else if(y>=height-116&&y<height-86&&x>=38&&x<138&&ui.outputPage)--ui.outputPage;else if(y>=height-116&&y<height-86&&x>=150&&x<250&&ui.outputPage<lastPage(ui.scanRows.size(),homeScanRows(height)))++ui.outputPage;dirty=true;break;}
            if(y>=height-39&&y<height-9&&ui.pending){
                if(x>=402&&x<572&&(ui.pending==14||(ui.pending==13&&ui.themeRestore))){
                    const auto lines=reviewLines(c,ui.message,width-72);
                    if(!lines.empty()&&lines.size()<=6&&std::chrono::steady_clock::now()<=ui.expires){try{if(ui.pending==14&&ui.pointerRestore){const auto plan=*ui.pointerRestore;ui.keepingTheme=false;ui.desktopKeeping=std::async(std::launch::async,[plan]{return keepPointerRepair(plan);});}else if(ui.pending==13&&ui.themeRestore){const auto plan=*ui.themeRestore;ui.keepingTheme=true;ui.desktopKeeping=std::async(std::launch::async,[plan]{return keepThemeRepair(plan);});}ui.message="Recording your explicit keep decision; no setting write.";}catch(...){ui.message="Keep decision worker could not start.";}}else ui.message="Keep decision expired or incomplete; review again.";
                    ui.cancel();dirty=true;break;
                }
                if(ui.pending==12){
                    const bool yes=x>=36&&x<266,no=x>=280&&x<390,skip=x>=402&&x<572;
                    const auto lines=reviewLines(c,ui.message,width-72);
                    if((yes||no)&&!lines.empty()&&lines.size()<=6&&ui.completedPointerTrial&&std::chrono::steady_clock::now()<=ui.symptomExpires){
                        auto trial=std::move(*ui.completedPointerTrial);ui.completedPointerTrial.reset();ui.cancel();
                        try{ui.pointerRecording=std::async(std::launch::async,[trial=std::move(trial),yes]()mutable{return recordGuidedPointerTrial(trial,yes);});ui.message="Recording symptom outcome; no setting change.";}catch(...){ui.message="Outcome worker could not start; no automatic retry.";}
                    }else if(skip){ui.completedPointerTrial.reset();ui.cancel();ui.message="Trial left unverified; no further changes.";}
                    dirty=true;break;
                }

                if(x>=36&&x<266){const auto lines=reviewLines(c,ui.message,width-72);if(lines.empty()||lines.size()>6){dirty=true;break;}if(ui.pending==1){try{ui.cacheApplying=std::async(std::launch::async,[&ui]{return ui.cache.apply();});ui.pending=0;ui.message="Applying reviewed cache cleanup; keep this window open.";}catch(...){ui.cancel();ui.message="Cleanup worker could not start.";}dirty=true;break;}
                else if(ui.pending==4){const bool serviceAction=ui.operation==Operation::StartService||ui.operation==Operation::StopService||ui.operation==Operation::RestartUserService||ui.operation==Operation::StartSystemService||ui.operation==Operation::StopSystemService||ui.operation==Operation::RestartSystemService;if((!serviceAction||(ui.serviceListFresh&&std::chrono::steady_clock::now()<=ui.serviceExpires))&&ui.planned&&std::chrono::steady_clock::now()<=ui.expires&&(ui.operation!=Operation::Clean||(ui.cleanPreview&&std::chrono::steady_clock::now()<=ui.previewExpires))&&(ui.operation!=Operation::TrimRoot||(ui.trimPreview&&std::chrono::steady_clock::now()<=ui.trimExpires))&&((ui.operation!=Operation::ApplyUpgrade&&ui.operation!=Operation::ApplyRepair)||(ui.packagePreview==(ui.operation==Operation::ApplyUpgrade?1:2)&&std::chrono::steady_clock::now()<=ui.packageExpires))&&ui.job.start(*ui.planned)){ui.output.clear();ui.message="Operation running. Keep this window open.";}else ui.message="Action refused, expired or required OS utility unavailable.";}
                else if(ui.pending==5){
                    if(ui.offlineTarget&&getuid()!=0&&getuid()==geteuid()&&std::chrono::steady_clock::now()<=ui.expires&&(!ui.offlineFix||(ui.offlineChecked&&*ui.offlineChecked==*ui.offlineTarget&&std::chrono::steady_clock::now()-ui.offlineCheckedAt<=std::chrono::minutes(5)))){
                        auto cmd=commandFor(Operation::OfflineInventory);ui.offlineChecked.reset();ui.offlineRevalidate=true;ui.operation=Operation::OfflineInventory;
                        if(cmd&&ui.job.start(*cmd))ui.message="Revalidating device and mount state...";else{ui.offlineRevalidate=false;ui.offlineTarget.reset();ui.message="Cannot revalidate offline device.";}
                    }else{ui.offlineTarget.reset();ui.offlineChecked.reset();ui.message="Offline review expired or no ordinary account.";}
                }
                else if(ui.pending==13){if(ui.themePlan&&std::chrono::steady_clock::now()<=ui.expires){auto plan=*ui.themePlan;try{ui.themeApplying=std::async(std::launch::async,[plan]{return executeThemeRepair(plan);});ui.themeReversing=ui.themeRestore.has_value();ui.themeInFlight=plan;ui.message="Applying reviewed GTK theme trial; no automatic retry.";}catch(...){ui.themeInFlight.reset();ui.themeReversing=false;ui.message="Theme worker could not start.";}}else ui.message="Theme review expired.";ui.cancel();dirty=true;break;}
                else if(ui.pending==11){if(ui.adaptiveAiEnabled&&(ui.aiRequest=="consent-ready"||ui.aiRequest=="qualification-ready")&&std::chrono::steady_clock::now()<=ui.expires){try{const bool lab=ui.aiRequest=="qualification-ready";if(lab){ui.aiLabAuto=true;ui.aiLabNext=std::chrono::steady_clock::now();ui.aiLabExpires=ui.aiLabNext+std::chrono::hours(24);ui.message="AI lab active for this session; stop any time. No machine data sent by the lab.";}else{ui.aiLabAuto=false;ui.deepReading=std::async(std::launch::async,[]{(void)storageMaintenanceHold();return assistedDiagnosis(intelligentDiagnosis());});ui.aiReading=true;ui.message="Collecting local evidence and comparing qualified AI routes...";}}catch(...){ui.message="AI worker could not start.";}}else ui.message="AI review expired; no online request.";ui.cancel();dirty=true;break;}
                else if(ui.pending==10){if(std::chrono::steady_clock::now()<=ui.expires&&ui.sharedReport==ui.report){auto result=exportSharedHealthReport(ui.sharedReport,ui.sharedFormat);ui.message=result.message;}else ui.message="Shared report review expired or changed.";ui.cancel();dirty=true;break;}
                else if(ui.pending==14){if(ui.pointerRestore&&std::chrono::steady_clock::now()<=ui.expires){const auto plan=*ui.pointerRestore;try{ui.pointerRestoring=std::async(std::launch::async,[plan]{return executePointerRepair(plan);});ui.completedPointerTrial.reset();ui.message="Restoring one reviewed pointer setting; no automatic retry.";}catch(...){ui.message="Reversal worker could not start.";}}else ui.message="Reversal review expired.";ui.cancel();dirty=true;break;}
                else if(ui.pending==9){if(ui.pointerPlan&&std::chrono::steady_clock::now()<=ui.expires){const auto plan=*ui.pointerPlan;try{ui.completedPointerTrial.reset();ui.pointerApplying=std::async(std::launch::async,[plan]{return applyGuidedPointerTrial(plan);});ui.message="Applying one reviewed user setting; no automatic retry.";}catch(...){ui.message="Setting worker could not start.";}}else ui.message="Pointer review expired.";ui.cancel();dirty=true;break;}
                else if(ui.pending==8){if(std::chrono::steady_clock::now()<=ui.expires){try{ui.deepReading=std::async(std::launch::async,[]{return publicIssueResearch();});ui.publicResearchReading=true;ui.message="Searching two public trackers; no local data sent.";}catch(...){ui.message="Research worker could not start.";}}else ui.message="Research review expired.";ui.cancel();dirty=true;break;}
                else if(ui.pending==7){if(std::chrono::steady_clock::now()<=ui.expires){try{ui.smartReading=std::async(std::launch::async,[]{return smartLiveReport();});ui.message="Reading SMART evidence; review coverage when complete.";}catch(...){ui.message="SMART worker could not start.";}}else ui.message="SMART review expired; review again.";ui.cancel();dirty=true;break;}
                else if(ui.pending==6){ui.copying=std::async(std::launch::async,[&ui]{return ui.backup.apply();});ui.pending=0;ui.backupPlan.reset();ui.message="Copying and verifying. Keep this window open.";dirty=true;break;}
                else if(ui.pending==3){ui.message=ui.startup.apply()?"Startup file moved. Effective at next login.":"Toggle refused, expired or file changed.";ui.startupList=ui.startup.scan();ui.startupSelected.reset();}
                else ui.message=ui.process.terminate()?"SIGTERM accepted by kernel. Refresh to check exit.":"Request refused, expired or process already gone.";
                ui.cancel();health=collectHealth();if(ui.tasks){ui.taskFrozen=ui.samplingPaused;refreshTasks(true);}else inventory=inspect(256);ui.selected.reset();ui.page=0;}
                else if(x>=280&&x<390){ui.cancel();ui.offlineTarget.reset();ui.offlineChecked.reset();ui.packagePreview=0;ui.cleanPreview=false;ui.trimPreview=false;ui.trimPreview=false;ui.cleanPreview=false;ui.message="Cancelled. No changes made.";}
                dirty=true;break;
            }
            if(ui.pending)break;
            if(!ui.settingsPage&&pageOf(ui)==GuiPage::Overview&&showQuickTools(width,height)){bool opened=false;for(int q=0;q<4;++q)if(quickTile(width,q).contains(x,y)){navigate(quickPages[q]);opened=true;break;}if(opened)break;}
            if(!ui.scanPage&&width>=1020&&y>=18&&y<48&&x>=width-426&&x<width-336){c.artwork=!c.artwork;if(!saveAppearance({c.theme,c.artwork}))ui.message="Artwork changed for this session; preference could not be saved.";dirty=true;break;}
            if(!ui.scanPage&&width>=800&&y>=18&&y<48&&x>=width-326&&x<width-230){c.cycleTheme();if(!saveAppearance({c.theme,c.artwork}))ui.message="Appearance changed for this session; preference could not be saved.";dirty=true;break;}
            if(y>=18&&y<48&&x>=width-220&&x<width-24){ui.palette.open(!ui.pending&&!ui.busy()&&layout.sidebar+width>=700&&height>=620);c.focus=-1;dirty=true;break;}
            if(ui.settingsPage){const int half=(width-96)/2;const auto left=[&](int at){return GuiRect{40,at,half,30}.contains(x,y);};const auto right=[&](int at){return GuiRect{56+half,at,half,30}.contains(x,y);};
                if(left(248)){c.cycleTheme();ui.message=saveAppearance({c.theme,c.artwork})?"Native theme saved.":"Theme changed for this session only.";}
                else if(right(248)){c.artwork=!c.artwork;ui.message=saveAppearance({c.theme,c.artwork})?"Background preference saved.":"Artwork changed for this session only.";}
                else if(right(282)){
#if defined(SYSPULSE_GUI_CAIRO)
                    preference=preference==0?100:preference==200?0:preference+25;
                    adjustDisplay(true);
                    ui.message=saveGuiScalePreference(preference)?"Display preference saved. Auto follows live desktop DPI.":"Display preference changed for this session only.";
#endif
                }
                else if(left(406)){ui.legacy=readLegacyPreferences();ui.message="Legacy preferences refreshed. No changes made.";}
                else if(right(406)&&ui.legacy&&ui.legacy->artwork){const bool reviewed=*ui.legacy->artwork;if(importLegacyArtwork(reviewed)){c.artwork=reviewed;ui.message="Reviewed legacy artwork preference imported. Other settings untouched.";}else ui.message="Legacy settings changed or could not be saved. Refresh and review again.";}
                else if(left(502)){navigate(GuiPage::Reports);}else if(right(502)){navigate(GuiPage::Overview);}
                dirty=true;break;}
            if(y>=108&&y<138){int which=-1;for(int i=0;i<4;++i)if(x>=40+i*(bw+10)&&x<40+i*(bw+10)+bw)which=i;if(which<0)break;if(ui.performancePage){if(which==0){toggleMonitor();}else if(which==1){ui.sampleSeconds=ui.sampleSeconds==1?2:ui.sampleSeconds==2?5:1;resetMonitor();if(!ui.samplingPaused){ui.transferHistory.clear();ui.history.push({});rates.reset();ui.deviceRows.clear();}ui.message="Performance sample interval: "+std::to_string(ui.sampleSeconds)+" seconds.";}else if(which==3&&ui.performanceView!=PerformanceView::Summary){ui.performanceView=PerformanceView::Summary;ui.page=0;ui.message="Resource summary. Select a metric for details.";}else navigate(which==2?GuiPage::Processes:GuiPage::Overview);dirty=true;break;}if(pageOf(ui)==GuiPage::Overview){
                    if(which==0){navigate(GuiPage::AiRecovery,false);deepDiagnosis();}
                    else if(which==1){ui.cancel();ui.cacheAction=LearningAction::Thumbnails;ui.cacheContext=contextFor(health);ui.summary=ui.cache.scan();ui.pending=ui.summary.files?1:0;ui.message=std::to_string(ui.summary.files)+" files / "+std::to_string(ui.summary.bytes)+" bytes. "+ui.summary.status+learnedAdvice(ui.cacheContext,ui.cacheAction);}
                    else if(which==2){navigate(GuiPage::Processes);}else{toggleMonitor();}
                    dirty=true;break;}
                if(ui.hubPage&&ui.aiPage){if(which==0){ui.cancel();deepDiagnosis();}else if(which==1){if(ui.adaptiveAiEnabled)previewAi();else ui.message="Online advice disabled; use Intelligent diagnosis.";}else if(which==2){ui.cancel();if(ui.job.lockAdmin())ui.message=ui.openRepairReview(false)?"Native repair review opened.":"Repair review unavailable.";else ui.message="Existing administrator session could not be locked.";}else{ui.cancel();if(ui.job.lockAdmin()){ui.repairCatalog=true;ui.repairHost.clear();}else ui.message="Existing administrator session could not be locked.";}dirty=true;break;}
                if(ui.hubPage){if(which==0)navigate(GuiPage::SystemTools);else if(which==1)deepDiagnosis();else if(which==2){ui.cancel();ui.pending=8;ui.expires=std::chrono::steady_clock::now()+std::chrono::seconds(30);ui.message="Search public XFCE and libinput issue trackers for drag/button reports and recent public comments? No local data sent; hosts see network metadata. Results are unverified.";}else if(ui.completedPointerTrial){ui.cancel();ui.pending=12;ui.message="After repeating click, double-click, held-drag and selection tests, did the original symptom resolve? Records only your answer; no new repair. Leave unverified if unsure.";}else{try{ui.pointerReviewCancelled=false;ui.pointerReviewing=std::async(std::launch::async,[]{return reviewPointerRepair();});ui.message="Reading current XFCE settings for a reviewable trial.";}catch(...){ui.message="Pointer review worker could not start.";}}dirty=true;break;}
                const bool wasHub=ui.hubPage||ui.performancePage;ui.hubPage=ui.performancePage=false;ui.cancel();ui.offlineTarget.reset();ui.offlineChecked.reset();ui.packagePreview=0;
                if(which==0){if(wasHub){navigate(GuiPage::Overview);}else if(ui.backupPage){ui.backupPage=false;ui.message="Overview.";}else if(ui.tasks||ui.startupPage||ui.maintenancePage){ui.tasks=false;ui.startupPage=false;ui.maintenancePage=false;ui.toolsPage=false;ui.advancedPage=false;ui.storagePage=false;ui.trimPreview=false;ui.message="Overview.";}else{ui.cacheAction=LearningAction::Thumbnails;ui.cacheContext=contextFor(health);ui.summary=ui.cache.scan();ui.pending=ui.summary.files?1:0;ui.message=std::to_string(ui.summary.files)+" files / "+std::to_string(ui.summary.bytes)+" bytes. "+ui.summary.status+learnedAdvice(ui.cacheContext,ui.cacheAction);}}
                if(which==1){ui.backupPage=false;if(ui.maintenancePage){if(ui.storagePage){ui.storagePage=false;ui.advancedPage=false;ui.toolsPage=false;}else if(ui.advancedPage){ui.advancedPage=false;ui.storagePage=true;ui.offlineList.clear();ui.offlineSelected.reset();ui.page=0;launch(Operation::OfflineInventory);}else if(ui.toolsPage){ui.toolsPage=false;ui.advancedPage=true;}else{ui.toolsPage=true;ui.compression=compressionEvidence();}ui.trimPreview=false;if(!ui.storagePage)ui.message=ui.advancedPage?"Network, power and logs.":ui.toolsPage?"System tools: select a reviewed action.":"Package and service controls.";}else if(ui.startupPage){if(ui.startupSelected&&ui.startup.prepare(*ui.startupSelected)){ui.pending=3;ui.message=(ui.startupSelected->disabled?"Restore ":"Move aside ")+ui.startupSelected->name+" at next login?";}else ui.message="Select a current eligible startup file.";}else if(!ui.tasks){ui.tasks=true;ui.taskFrozen=ui.samplingPaused;ui.selected.reset();ui.page=0;ui.taskSearch=false;ui.taskQuery.clear();refreshTasks(true);ui.message="Select a process to review.";}else if(taskReviewable(ui.taskRows,ui.selected,ui.taskFrozen)&&ui.process.prepare(*ui.selected)){ui.pending=2;ui.message="End PID "+std::to_string(ui.selected->pid)+" ("+safeName(ui.selected->name)+")? Save work first.";}else ui.message="Select a current owned, unprotected process. Review refused.";}
                if(which==2){ui.backupPage=false;ui.storagePage=false;ui.advancedPage=false;ui.toolsPage=false;ui.trimPreview=false;ui.maintenancePage=false;ui.tasks=false;ui.startupPage=true;ui.page=0;ui.startupSelected.reset();ui.startupList=ui.startup.scan();ui.packages=auditPackages();ui.message=ui.startupList.status;}
                if(which==3){ui.backupPage=false;ui.storagePage=false;ui.advancedPage=false;ui.toolsPage=false;ui.trimPreview=false;ui.tasks=false;ui.startupPage=false;ui.maintenancePage=true;ui.page=0;ui.selectedService.reset();ui.services.clear();ui.serviceListFresh=false;launch(ui.serviceInventory());}dirty=true;break;
            }
            if(ui.hubPage&&ui.aiPage){const int stepW=(width-92)/2;const DiagnosisLayout dl{width,height,ui.reportFocus};
                if(dl.search().contains(x,y)){ui.reportSearchEditing=true;ui.reportEditor.reset(ui.reportSearch);dirty=true;break;}
                ui.reportSearchEditing=false;
                if(dl.find().contains(x,y)){const auto rows=reportRows(c,ui.report,width-76);const auto found=nextReportPage(rows,ui.reportSearch,dl.rows(),ui.outputPage);if(found){ui.outputPage=*found;ui.message="Matching report page. Find next to continue.";}else ui.message="No matching text in report.";dirty=true;break;}
                if(dl.toggle().contains(x,y)){const auto anchor=ui.outputPage*static_cast<std::size_t>(dl.rows());ui.reportFocus=!ui.reportFocus;ui.outputPage=anchor/static_cast<std::size_t>(DiagnosisLayout{width,height,ui.reportFocus}.rows());dirty=true;break;}
                if(dl.pdf().contains(x,y)){if(pdfReportAvailable()&&!ui.busy()&&ui.aiRequest.empty()&&!ui.report.empty()){auto result=exportHealthReport(ui.report,ReportFormat::Pdf);ui.message=result.message;if(result.needsSharedConsent){ui.cancel();ui.sharedReport=ui.report;ui.sharedFormat=ReportFormat::Pdf;ui.pending=10;ui.expires=std::chrono::steady_clock::now()+std::chrono::seconds(30);ui.message="Current filesystem cannot guarantee private reports. Save this PDF here anyway? Other users may read it.";}}dirty=true;break;}
                if(ui.reportFocus){if(dl.previous().contains(x,y)&&ui.outputPage)--ui.outputPage;else if(dl.next().contains(x,y)&&ui.outputPage<lastPage(reportRows(c,ui.report,width-76).size(),dl.rows()))++ui.outputPage;dirty=true;break;}
                if(GuiRect{38,167,stepW,48}.contains(x,y)||GuiRect{46+stepW,223,stepW,48}.contains(x,y)){ui.cancel();deepDiagnosis();}
                else if(GuiRect{46+stepW,167,stepW,48}.contains(x,y)){if(ui.adaptiveAiEnabled)previewAi();else ui.message="Online advice disabled; use Intelligent diagnosis.";}
                else if(GuiRect{38,223,stepW,48}.contains(x,y)){ui.cancel();if(ui.job.lockAdmin()){ui.repairCatalog=true;ui.repairHost.clear();}else ui.message="Existing administrator session could not be locked.";}
                else if(dl.previous().contains(x,y)&&ui.outputPage)--ui.outputPage;
                else if(dl.next().contains(x,y)&&ui.outputPage<lastPage(reportRows(c,ui.report,width-76).size(),aiReportRows(height,ui.reportFocus)))++ui.outputPage;
                else if(GuiRect{38,304,stepW,30}.contains(x,y)&&!ui.busy()&&ui.aiRequest.empty()){ui.adaptiveAiEnabled=!ui.adaptiveAiEnabled;if(!ui.adaptiveAiEnabled)ui.aiLabAuto=false;ui.message=ui.adaptiveAiEnabled?"Adaptive AI enabled. Start AI lab or diagnosis to consent to online requests.":"Adaptive AI disabled. Local diagnosis only; any active request will finish.";}
                else if(GuiRect{46+stepW,304,stepW,30}.contains(x,y)&&!ui.busy()&&ui.aiRequest.empty()){const bool desired=!ui.autoWebResearch;if(setAutomaticPublicResearchEnabled(desired)){ui.autoWebResearch=desired;ui.message=desired?"Automatic fixed public web queries enabled for future diagnoses; no machine data sent. Click again to disable.":"Automatic web research disabled.";}else{ui.autoWebResearch=automaticPublicResearchEnabled();ui.message="Web research preference could not be saved safely.";}}
                else if(y>=344&&y<374&&!ui.busy()&&ui.aiRequest.empty()){const int actionW=(width-108)/4;
                    if(GuiRect{38,344,actionW,30}.contains(x,y))ui.message=clipboard.copyReport(ui.report,ev.xbutton.time)?"Report copied. Review private details before sharing.":"Report too large or clipboard unavailable; use Save report.";
                    else if(GuiRect{46+actionW,344,actionW,30}.contains(x,y)){const auto begin=ui.report.find("AI PROVIDER LOG ("),end=ui.report.find("END AI PROVIDER LOG");if(begin!=std::string::npos&&end!=std::string::npos&&end>begin)ui.message=clipboard.copyReport(std::string_view(ui.report).substr(begin,end-begin),ev.xbutton.time)?"AI provider log copied.":"Clipboard unavailable.";else ui.message="Run Intelligent diagnosis to generate an AI provider log.";}
                    else if(ui.adaptiveAiEnabled&&GuiRect{62+3*actionW,344,actionW,30}.contains(x,y)){ui.cancel();if(ui.aiLabAuto){ui.aiLabAuto=false;ui.message="AI lab stopped; any active bounded request will finish. No new test calls.";}else{ui.aiRequest="qualification-ready";ui.pending=11;ui.expires=std::chrono::steady_clock::now()+std::chrono::seconds(60);ui.report=adaptiveAiStatus();ui.outputPage=0;ui.message="Enable synthetic AI qualification for up to 24 hours while this page is visible? Reviewed free providers only; no local logs. Services see your IP. Stop any time.";}}
                    else if(GuiRect{54+2*actionW,344,actionW,30}.contains(x,y)){auto result=exportHealthReport(ui.report);ui.message=result.message;if(result.needsSharedConsent){ui.cancel();ui.sharedReport=ui.report;ui.pending=10;ui.expires=std::chrono::steady_clock::now()+std::chrono::seconds(30);ui.message="Current filesystem cannot guarantee private reports. Save this exact report here anyway? Other users may read it.";}}}
                dirty=true;break;}
            if(ui.hubPage){if(ReportToolbar{width}.pdf().contains(x,y)){if(pdfReportAvailable()&&!ui.busy()&&ui.aiRequest.empty()&&!ui.report.empty()){auto result=exportHealthReport(ui.report,ReportFormat::Pdf);ui.message=result.message;if(result.needsSharedConsent){ui.cancel();ui.sharedReport=ui.report;ui.sharedFormat=ReportFormat::Pdf;ui.pending=10;ui.expires=std::chrono::steady_clock::now()+std::chrono::seconds(30);ui.message="Current filesystem cannot guarantee private reports. Save this PDF here anyway? Other users may read it.";}}dirty=true;break;}
                if(x>=38&&x<226&&y>=154&&y<184){ui.cancel();{try{ui.themeReviewCancelled=false;ui.themeReviewing=std::async(std::launch::async,[]{return reviewThemeRepair();});ui.message="Checking current and installed stock GTK themes...";}catch(...){ui.message="Theme review worker could not start.";}}dirty=true;break;}
                if(width>=680&&x>=234&&x<234+std::min(180,width-580)&&y>=154&&y<184){ui.cancel();if(!ui.job.lockAdmin()){ui.message="Existing administrator session could not be locked; inspect its outcome first.";dirty=true;break;}ui.message=ui.openRepairReview(false)?"Native repair review opened.":"Repair review unavailable or already open.";dirty=true;break;}
                if(x>=width-338&&x<width-228&&y>=154&&y<184){
                    previewAi();
                    dirty=true;break;}
                if(x>=width-220&&x<width-38&&y>=154&&y<184){const bool desired=!ui.autoUpdates;
                    if(setAutomaticUpdateEnabled(desired)){ui.autoUpdates=desired;if(desired){ui.updateSchedule.enabled(UpdateSchedule::Clock::now());ui.updateStatus="Automatic checks on: startup and every six hours while visible.";ui.message="Automatic signed checks enabled while app is visible; no automatic installation.";}else{ui.discardAutomatic=true;ui.updateStatus="Automatic checks off; manual checks remain available.";ui.message="Automatic checks disabled. An in-flight check may finish; result discarded.";}}
                    else{ui.autoUpdates=automaticUpdateEnabled();ui.message="Preference could not be saved safely.";}dirty=true;break;}
                const DesktopGrid grid{width,ui.desktopGroup};for(int i=0;i<2;++i)if(grid.tab(i).contains(x,y)){ui.desktopGroup=i;break;}int index=grid.hit(x,y);const int reportHit=ReportToolbar{width}.hit(x,y);if(reportHit>=0)index=12+reportHit;
                if(index>=0&&index<12){ui.available[index]=desktopAvailable(index);ui.message=ui.desktop.launch(index)?"Desktop tool launched; changes are managed by that tool.":"Tool unavailable or launch refused. Use a normal desktop account.";}
                else if(index==12){for(std::size_t i=0;i<ui.available.size();++i)ui.available[i]=desktopAvailable(i);try{ui.deepReading=std::async(std::launch::async,[]{return healthReport(collectHealth(),collectPressure(),inspect(256));});ui.healthReading=true;ui.message="Refreshing local report...";}catch(...){ui.message="Report worker could not start.";}}
                else if(index==13){auto result=exportHealthReport(ui.report);ui.message=result.message;if(result.needsSharedConsent){ui.cancel();ui.sharedReport=ui.report;ui.pending=10;ui.expires=std::chrono::steady_clock::now()+std::chrono::seconds(30);ui.message="Current filesystem cannot guarantee private reports. Save this exact report here anyway? Other users may read it. Not valid as a private repair receipt.";}}
                else if(index==14){launch(Operation::BootTiming);ui.message="Reading systemd boot timing (no changes).";}else if(index==15){ui.cancel();ui.pending=7;ui.expires=std::chrono::steady_clock::now()+std::chrono::seconds(30);ui.message="Read SMART evidence from up to four SATA/SAT or NVMe disks? Opening devices may wake them. No self-tests or settings changes; no privilege escalation.";}else if(x>=38&&x<186&&y>=380&&y<410){auto h=readLearningHistory();ui.report=(h?learningReport(*h):"Local learning history unavailable.\n")+pointerLearningReport();ui.outputPage=0;ui.message="Local evidence history; no automatic actions.";}else if(x>=194&&x<342&&y>=380&&y<410){checkUpdates(false);}else if(x>=350&&x<498&&y>=380&&y<410&&ui.updateCandidate.newer&&!ui.updateChecking.valid()){ui.cancel();ui.planned=commandFor(Operation::InstallNativeUpdate,ui.updateCandidate.token);if(ui.planned){ui.operation=Operation::InstallNativeUpdate;ui.expires=std::chrono::steady_clock::now()+std::chrono::seconds(30);ui.pending=4;ui.message="Install authenticated native version "+ui.updateCandidate.version+"? Requires verified app backup and new Timeshift restore point. Restart after success.";}}else if(x>=506&&x<602&&y>=380&&y<410){ui.requestAdminLock();}else if(width>=810&&x>=610&&x<772&&y>=380&&y<410){ui.cancel();if(!ui.job.lockAdmin()){ui.message="Existing administrator session could not be locked.";}else ui.message=ui.openRepairReview(true)?"Native graphics recovery review opened.":"Graphics recovery review unavailable.";}else if(width>=970&&x>=780&&x<942&&y>=380&&y<410){ui.cancel();if(ui.job.lockAdmin()){ui.repairCatalog=true;ui.repairHost.clear();}else ui.message="Existing administrator session could not be locked.";}
                dirty=true;break;
            }
            if(ui.backupPage){
                if(x>=38&&x<width-38&&y>=262&&y<293){ui.cancel();ui.backupField=0;ui.backupEditing=true;ui.backupEditor().cursor=ui.backupEditor().anchor=ui.backupSource.size();}
                else if(x>=38&&x<width-38&&y>=332&&y<363){ui.cancel();ui.backupField=1;ui.backupEditing=true;ui.backupEditor().cursor=ui.backupEditor().anchor=ui.backupDestination.size();}
                else if(y>=380&&y<410&&x>=38&&x<218){ui.backupEditing=false;ui.cancel();ui.backupDigest.clear();if(c.textWidth(escapedPath(ui.backupSource))>width-92||c.textWidth(escapedPath(ui.backupDestination))>width-92)ui.message="Widen window until both full paths are visible before review.";else{ui.backupPlan=ui.backup.prepare(ui.backupSource,ui.backupDestination);ui.pending=ui.backupPlan?6:0;ui.message=ui.backupPlan?"Copy "+std::to_string(ui.backupPlan->bytes)+" bytes to the displayed NEW path? Non-ASCII bytes shown as hex escapes.":"Review refused: path, ownership, type, size or existing target.";}}
                else if(y>=380&&y<410&&x>=230&&x<380){ui.backupEditing=false;ui.cancel();ui.backupSource.clear();ui.backupDestination.clear();for(auto& editor:ui.backupEditors)editor.reset({});ui.backupDigest.clear();ui.message="Paths cleared.";}
                else if(const int action=BackupGrid{width}.hit(x,y);action>=0){ui.backupEditing=false;ui.cancel();switch(action){case 0:ui.openBackupReview(0);break;case 1:ui.openBackupReview(1);break;case 2:ui.recoveryForm.reset(RecoveryRoute::BackupImage);ui.recoveryFormVisible=true;break;case 3:ui.openBackupReview(2);break;case 4:ui.openBackupReview(3);break;case 5:ui.recoveryForm.reset(RecoveryRoute::CloudKey);ui.recoveryFormVisible=true;break;case 6:ui.message=ui.desktop.launch(9)?"Timeshift opened; review exact snapshot and target there.":"Timeshift restore utility unavailable.";break;case 7:ui.openBackupReview(4);break;case 8:ui.openBackupReview(5);break;default:break;}}
                dirty=true;break;
            }
            if(ui.performancePage){const auto view=metricHit(width,x,y,ui.performanceView);if(view!=ui.performanceView){ui.performanceView=view;ui.page=0;ui.message=view==PerformanceView::Summary?"Resource summary":"Resource detail. Select the same card to return to summary.";}else if(y>=height-135&&y<height-105){if(x>=38&&x<138&&ui.page)--ui.page;else if(x>=150&&x<250&&ui.page+1<detailCount(ui,rates,width,height))++ui.page;}dirty=true;break;}
            if(!ui.tasks&&!ui.startupPage&&!ui.maintenancePage){const int top=metricsBottom(width);if(x>=width-204&&x<width-44&&y>=top+4&&y<top+34){ui.cancel();ui.backupPage=true;ui.message="Enter the source and a new destination path.";dirty=true;break;}}
            if(ui.storagePage){if(y>=508&&y<538&&x>=width-370&&x<width-215){ui.cancel();ui.scanPage=true;ui.scanRows.clear();ui.outputPage=0;ui.scanning=std::async(std::launch::async,[]{std::atomic_bool cancel{false};return scanAccountHome({},cancel);});ui.message="Scanning home storage...";dirty=true;break;}if(y>=508&&y<538&&x>=width-205&&x<width-44){ui.cancel();ui.cacheAction=LearningAction::FailedThumbnails;ui.cacheContext=contextFor(health);ui.summary=ui.cache.scan(true);ui.pending=ui.summary.files?1:0;ui.message=std::to_string(ui.summary.files)+" failed thumbnail markers / "+std::to_string(ui.summary.bytes)+" bytes. Removal may trigger retries."+learnedAdvice(ui.cacheContext,ui.cacheAction);dirty=true;break;}const int mw=(width-100)/3;int col=-1;for(int i=0;i<3;++i)if(x>=38+i*(mw+8)&&x<38+i*(mw+8)+mw)col=i;
                if(col>=0&&y>=188&&y<218){ui.cancel();ui.offlineTarget.reset();
                    if(col==0){ui.offlineChecked.reset();ui.offlineSelected.reset();ui.offlineList.clear();launch(Operation::OfflineInventory);}
                    else if(getuid()==0||getuid()!=geteuid())ui.message="Use an ordinary desktop account.";
                    else if(!ui.offlineSelected)ui.message="Select an eligible offline filesystem first.";
                    else if(col==2)ui.message="In-place repair held: use verified offline image-copy recovery.";
                    else{ui.offlineFix=false;ui.offlineTarget=ui.offlineSelected;ui.expires=std::chrono::steady_clock::now()+std::chrono::seconds(30);ui.pending=5;ui.message=ui.offlineFix?"Repair "+ui.offlineTarget->path+"? Confirm only after backup; data may be lost.":"Check "+ui.offlineTarget->path+" without repairing?";}}
                else if(x>=32&&x<width-32&&y>=250&&y<375){ui.cancel();ui.offlineChecked.reset();ui.offlineTarget.reset();auto i=ui.page*5+static_cast<std::size_t>((y-250)/25);if(i<ui.offlineList.size()){ui.offlineSelected=ui.offlineList[i];ui.message="Selected "+ui.offlineSelected->path;}}
                else if(y>=385&&y<415){if(x>=350&&x<526){(void)storageMaintenanceHold();navigate(GuiPage::Reports);try{ui.storagePreflightReading=true;ui.deepReading=std::async(std::launch::async,[]{return storageRecoveryPreflight();});ui.report="Collecting local storage preflight (paths and process names may be included)...\n";ui.message="Storage preflight running.";}catch(...){ui.storagePreflightReading=false;ui.message="Storage preflight unavailable.";}dirty=true;break;}ui.cancel();ui.offlineSelected.reset();ui.offlineChecked.reset();if(x>=38&&x<138&&ui.page)--ui.page;else if(x>=150&&x<250&&(ui.page+1)*5<ui.offlineList.size())++ui.page;}
                dirty=true;break;}
            if(ui.advancedPage){const int mw=(width-100)/3;int index=-1;for(int i=0;i<15;++i){int bx=38+(i%3)*(mw+8),by=188+(i/3)*37;if(x>=bx&&x<bx+mw&&y>=by&&y<by+30)index=i;}
                if(index>=0){ui.cancel();ui.cleanPreview=false;ui.packagePreview=0;ui.trimPreview=false;switch(index){
                    case 0:launch(Operation::NetworkStatus);break;case 1:launch(Operation::NetworkRoutes);break;case 2:launch(Operation::SocketStatus);break;case 3:launch(Operation::WifiStatus);break;
                    case 4:review(Operation::WifiEnable);break;case 5:review(Operation::WifiDisable);break;case 6:launch(Operation::PowerStatus);break;
                    case 7:review(Operation::PowerBalanced);break;case 8:review(Operation::PowerSaver);break;case 9:review(Operation::PowerPerformance);break;
                    case 10:launch(Operation::JournalErrors);break;case 11:launch(Operation::DiagnoseJournal);break;case 12:review(Operation::FirewallStatus);break;case 13:launch(Operation::TimerStatus);break;
                    case 14:ui.advancedPage=false;ui.toolsPage=false;ui.storagePage=true;ui.offlineList.clear();ui.offlineSelected.reset();ui.offlineChecked.reset();ui.page=0;launch(Operation::OfflineInventory);break;default:break;}}
                dirty=true;break;}
            if(ui.toolsPage){const ToolGrid grid{width,ui.toolGroup};for(int i=0;i<5;++i)if(grid.tab(i).contains(x,y)){ui.toolGroup=i;ui.outputPage=0;break;}const int index=grid.hit(x,y);
                if(index>=0){ui.cancel();if(index!=11&&index!=13)ui.packagePreview=0;switch(index){
                    case 0:review(Operation::CheckPackages);break;case 1:review(Operation::ConfigurePackages);break;case 2:review(Operation::PreviewUpgrade);break;
                    case 3:ui.trimPreview=false;launch(Operation::DiskInventory);break;case 4:review(Operation::PreviewTrim);break;case 5:review(routineAction(Operation::TrimRoot,ui.trimPreview&&std::chrono::steady_clock::now()<=ui.trimExpires));break;
                    case 6:ui.trimPreview=false;launch(Operation::FailedServices);break;case 7:review(Operation::EnableCompression);break;case 8:review(Operation::DisableCompression);break;
                    case 9:{ui.trimPreview=false;if(storageMaintenanceHold()){ui.message="Storage recovery hold: optimization deferred.";break;}if(getuid()==0||getuid()!=geteuid()){ui.message="Use an ordinary desktop account.";break;}auto r=trimOwnMemory();const auto state=r.supported&&r.before&&r.after?(r.released&&*r.after<*r.before?LearningResult::Applied:LearningResult::NoEffect):LearningResult::Failure;const bool saved=rememberOutcome({contextFor(health),LearningAction::OwnMemory,state,0,r.before&&r.after?r.before:std::nullopt,r.before&&r.after?r.after:std::nullopt});ui.message=r.supported&&r.before&&r.after?"Own RSS: "+std::to_string(*r.before)+" -> "+std::to_string(*r.after)+" KiB (not system-wide)":"Own memory measurement unavailable.";if(!saved)ui.message+=" History not saved.";break;}
                    case 10:ui.trimPreview=false;ui.compression=compressionEvidence();health=collectHealth();ui.message="Evidence refreshed.";break;
                    case 11:review(routineAction(Operation::ApplyUpgrade,ui.packagePreview==1&&std::chrono::steady_clock::now()<=ui.packageExpires));break;case 12:review(Operation::PreviewRepair);break;case 13:review(routineAction(Operation::ApplyRepair,ui.packagePreview==2&&std::chrono::steady_clock::now()<=ui.packageExpires));break;case 14:ui.toolsPage=false;ui.advancedPage=true;ui.trimPreview=false;ui.message="Network, power and logs.";break;case 15:launch(Operation::CompositorStatus);break;case 16:review(Operation::CompositorEnable);break;case 17:review(Operation::CompositorDisable);break;case 18:launch(Operation::TrimTimerStatus);break;case 19:review(Operation::TrimTimerEnable);break;case 20:review(Operation::TrimTimerDisable);break;case 35:ui.message=ui.desktop.launchCacheCleaner()?"BleachBit opened as ordinary user. Preview exact cleaners; review before deleting.":"BleachBit unavailable; install the distribution package if desired.";break;case 29:case 30:ui.message=ui.desktop.launchSoftware(index==29)?"Distribution software manager opened; review and authorize changes there.":"Distribution software manager unavailable. Install Synaptic or Mint Software Manager through your trusted distribution.";break;case 33:ui.technologyChoice=0;ui.technologyPath.clear();ui.technologyEditor.reset(ui.technologyPath);ui.applicationForm=true;ui.technologyFormVisible=true;break;case 31:case 32:case 34:{navigate(GuiPage::Reports,false);try{ui.deepReading=std::async(std::launch::async,[index]{return index==31?applicationInventory():index==32?applicationDependencyReview():selfApplicationLeftovers();});ui.report="Collecting application-management evidence...\n";ui.message="Read-only package review.";}catch(...){ui.message="Application review unavailable.";}break;}case 28:{navigate(GuiPage::Reports,false);try{ui.deepReading=std::async(std::launch::async,[]{auto r=technologyOperation({"lynis-audit","REVIEW"});return r.report;});ui.report="Running restricted local Lynis audit...\n";ui.message="Ordinary-user audit; sockets restricted.";}catch(...){ui.message="Audit unavailable.";}break;}case 27:ui.applicationForm=false;ui.technologyChoice=0;ui.technologyPath.clear();ui.technologyEditor.reset(ui.technologyPath);ui.technologyFormVisible=true;break;case 26:ui.technologyChoice=0;ui.technologyManager=true;ui.technologyFormVisible=true;break;case 21:case 22:case 23:case 24:case 25:{const std::string group=std::array<const char*,6>{"inventory","performance","storage","security","cleanup","packages"}[index-21];navigate(GuiPage::Reports,false);try{ui.deepReading=std::async(std::launch::async,[group]{return technologyReport(group);});ui.report="Collecting local open-source tool evidence...\n";ui.message="Read-only technology inspection running.";}catch(...){ui.message="Technology inspection unavailable.";}break;}default:break;}}
                dirty=true;break;}
            if(ui.maintenancePage){const int mw=(width-100)/3;int col=-1;for(int i=0;i<3;++i)if(x>=38+i*(mw+8)&&x<38+i*(mw+8)+mw)col=i;
                if(col>=0&&y>=188&&y<218){ui.cancel();if(col==0)launch(Operation::Audit);else if(col==1)review(Operation::PreviewClean);else review(Operation::Refresh);}
                else if(col>=0&&y>=225&&y<255){if(col==0)review(routineAction(Operation::Clean,ui.cleanPreview&&std::chrono::steady_clock::now()<=ui.previewExpires));else if(ui.serviceListFresh&&std::chrono::steady_clock::now()<=ui.serviceExpires&&ui.selectedService)review(ui.systemServices?(col==1?Operation::StartSystemService:Operation::StopSystemService):(col==1?Operation::StartService:Operation::StopService),ui.selectedService->name);else ui.message="Refresh services and select a current row.";}
                else if(x>=width-162&&x<width-38&&y>=153&&y<183){ui.cancel();ui.failedServicesOnly=!ui.failedServicesOnly;ui.services.clear();ui.serviceListFresh=false;ui.selectedService.reset();ui.page=0;launch(ui.serviceInventory());}
                else {const MaintenanceLayout ml{width,height};const auto n=static_cast<std::size_t>(ml.rows());int action=-1;
                    for(int i=0;i<5;++i)if(ml.action(i).contains(x,y))action=i;
                    if(action>=0){ui.cancel();if(action==4){if(ui.serviceListFresh&&std::chrono::steady_clock::now()<=ui.serviceExpires&&ui.selectedService){const auto unit=ui.selectedService->name;const bool system=ui.systemServices;try{ui.serviceReading=std::async(std::launch::async,[unit,system]{return selectedServiceEvidence(system,unit);});ui.message="Reading selected unit state and journal; no changes.";}catch(...){ui.message="Evidence worker could not start.";}}else ui.message="Refresh services and select a current row.";}
                    else if(action==3){if(ui.serviceListFresh&&std::chrono::steady_clock::now()<=ui.serviceExpires&&ui.selectedService)review(ui.systemServices?Operation::RestartSystemService:Operation::RestartUserService,ui.selectedService->name);else ui.message="Refresh services and select a current row.";}
                    else{ui.selectedService.reset();if(action==0&&ui.page)--ui.page;else if(action==1&&ui.page<lastPage(ui.services.size(),n))++ui.page;else if(action==2){ui.systemServices=!ui.systemServices;ui.services.clear();ui.serviceListFresh=false;ui.page=0;launch(ui.serviceInventory());}}}
                    else if(ml.consoleAction(0).contains(x,y)){if(ui.outputPage)--ui.outputPage;}
                    else if(ml.consoleAction(1).contains(x,y)){if(ui.outputPage<lastPage(commandDisplayRows(c,ui.output,ml.output().w-28).size(),ml.outputRows()))++ui.outputPage;}
                    else if(ml.consoleAction(2).contains(x,y)){std::string text;for(const auto& line:ui.output){text+=line;text+='\n';}ui.message=clipboard.copyReport(text,ev.xbutton.time)?"Output copied. Review private details before sharing.":"Output unavailable or exceeds clipboard limit.";}
                    else for(std::size_t i=0;i<n;++i)if(ml.row(static_cast<int>(i)).contains(x,y)){ui.cancel();const auto k=ui.page*n+i;if(k<ui.services.size()){ui.selectedService=ui.services[k];ui.message="Selected "+ui.selectedService->name;}break;}}
                dirty=true;break;}
            if(ui.startupPage&&x>=30&&x<width-30){const WorkspaceTable list{height,232};if(y>=list.top&&y<list.end()){auto i=ui.page*list.rows()+static_cast<std::size_t>((y-list.top)/list.rowHeight);if(i<ui.startupList.entries.size()){ui.cancel();ui.startupSelected=ui.startupList.entries[i];ui.message="Selected "+ui.startupSelected->name;}}else if(y>=list.footer()&&y<list.footer()+30){ui.cancel();ui.startupSelected.reset();if(x>=40&&x<140&&ui.page)--ui.page;else if(x>=150&&x<250&&(ui.page+1)*static_cast<std::size_t>(list.rows())<ui.startupList.entries.size())++ui.page;}
                dirty=true;break;}
            if(ui.tasks&&x>=30&&x<width-30){const WorkspaceTable list{height,226};if(auto sort=TaskColumns{width}.sortHit(x,y)){ui.cancel();ui.selected.reset();ui.page=0;ui.taskSort=*sort;ui.taskRows=filterTasks(ui.taskModel,ui.taskQuery,ui.taskSort);ui.message="Process table sorted. Select a process to review.";dirty=true;break;}
            if(y>=164&&y<194){ui.cancel();ui.selected.reset();ui.page=0;if(x>=38&&x<160){ui.taskSort=static_cast<TaskSort>((static_cast<unsigned>(ui.taskSort)+1)%5);}else if(x>=170&&x<270){ui.taskSearch=!ui.taskSearch;ui.taskEditor.reset(ui.taskQuery);ui.message=ui.taskSearch?"Type name, PID or pid:123 for exact PID; Enter finishes.":"Search retained. Clear removes the filter.";}else if(x>=width-112&&x<width-38){ui.taskQuery.clear();ui.taskSearch=false;ui.taskEditor.reset(ui.taskQuery);ui.message="Search cleared.";}ui.taskRows=filterTasks(ui.taskModel,ui.taskQuery,ui.taskSort);dirty=true;break;}
            if(y>=list.top&&y<list.end()){auto i=ui.page*list.rows()+static_cast<std::size_t>((y-list.top)/list.rowHeight);ui.cancel();ui.selected.reset();ui.taskSearch=false;if(i<ui.taskRows.size()&&!ui.taskRows[i].contextOnly&&ui.taskRows[i].process.startTicks){ui.selected=ui.taskRows[i].process;ui.message="Selected PID "+std::to_string(ui.selected->pid)+(ui.taskFrozen?". Paused; resume to review.":". Review end task to continue.");}else ui.message="No actionable process selected.";}
            else if(y>=list.footer()&&y<list.footer()+30){ui.cancel();if(x>=width-152&&x<width-38){if(ui.samplingPaused){toggleMonitor();ui.taskFrozen=false;}else ui.taskFrozen=!ui.taskFrozen;resetMonitor();ui.selected.reset();if(!ui.taskFrozen)refreshTasks(true);ui.message=ui.taskFrozen?"Process list paused. Review disabled until resumed.":"Live process list resumed. Select a process to review.";}else{ui.selected.reset();if(x>=40&&x<140&&ui.page) --ui.page;else if(x>=150&&x<250&&(ui.page+1)*static_cast<std::size_t>(list.rows())<ui.taskRows.size())++ui.page;ui.message="Select a process to review.";}}
            dirty=true;}break;}
            case KeyPress:{auto key=XLookupKeysym(&ev.xkey,0);
            const bool modal=ui.technologyFormVisible||ui.recoveryFormVisible||ui.repairCatalog||ui.reviewVisible;
            if(modal&&c.frameReady&&(key==XK_Tab||key==XK_ISO_Left_Tab)){
                c.focus=nextGuiFocus(c.focus,static_cast<int>(c.targets.size()),(ev.xkey.state&ShiftMask)||key==XK_ISO_Left_Tab);
                if(ui.recoveryFormVisible){for(std::size_t i=0;i<ui.recoveryForm.count();++i)if(c.focusLabel()=="Input: "+std::to_string(i))ui.recoveryForm.selected=i;}
                dirty=true;break;
            }
            if(modal&&!c.modalField()&&(key==XK_Return||key==XK_KP_Enter||key==XK_space)){
                if(c.frameReady&&c.focus>=0&&static_cast<std::size_t>(c.focus)<c.targets.size()&&!(ev.xkey.state&(ControlMask|Mod1Mask))){const auto r=c.targets[static_cast<std::size_t>(c.focus)];XEvent click{};click.xbutton.type=ButtonPress;click.xbutton.display=d;click.xbutton.window=w;click.xbutton.button=Button1;click.xbutton.x=physicalPixels(r.x+r.w/2,activeScale);click.xbutton.y=physicalPixels(r.y+r.h/2,activeScale);XPutBackEvent(d,&click);}break;
            }
            // A focused action is not a text field. Escape, lock and page keys retain their original meaning.
            if(modal&&!c.modalField()&&key!=XK_Escape&&key!=XK_Page_Up&&key!=XK_Page_Down&&!((ev.xkey.state&ControlMask)&&key==XK_l))break;
            if(ui.technologyFormVisible){if(key==XK_Escape||((ev.xkey.state&ControlMask)&&key==XK_l))ui.closeTechnologyForm();else if(!(ev.xkey.state&ControlMask)||key==XK_a)editKey(ui.technologyEditor,ui.technologyPath,key,ev.xkey,ui.applicationForm?128:4096);c.frameReady=false;dirty=true;break;}
            if(ui.recoveryFormVisible){if(key==XK_Escape||((ev.xkey.state&ControlMask)&&key==XK_l))ui.closeRecoveryForm();else if(key==XK_Tab||key==XK_ISO_Left_Tab){}else if(key==XK_BackSpace)ui.recoveryForm.erase();else if(!(ev.xkey.state&(ControlMask|Mod1Mask)))ui.recoveryForm.append(typedText(ev.xkey));c.frameReady=false;dirty=true;break;}
            if(ui.repairCatalog){if(key==XK_Escape||((ev.xkey.state&ControlMask)&&key==XK_l)){ui.repairCatalog=false;ui.repairHost.clear();}else if(key==XK_BackSpace&&!ui.repairHost.empty())ui.repairHost.pop_back();else if(!(ev.xkey.state&(ControlMask|Mod1Mask))){auto t=typedText(ev.xkey);if(t.size()<=128-ui.repairHost.size()&&std::all_of(t.begin(),t.end(),[](unsigned char ch){return (ch>='a'&&ch<='z')||(ch>='0'&&ch<='9')||ch=='.'||ch=='-';}))ui.repairHost+=t;}c.frameReady=false;dirty=true;break;}
            if(ui.hubPage&&!ui.busy()&&!ui.pending&&!ui.palette.active()&&!ui.reviewVisible&&(ev.xkey.state&ControlMask)&&key==XK_r){ui.cancel();if(ui.job.lockAdmin()){ui.repairCatalog=true;ui.repairHost.clear();}else ui.message="Existing administrator session could not be locked.";c.frameReady=false;dirty=true;break;}
            if(ui.reviewVisible){if(key==XK_Escape||((ev.xkey.state&ControlMask)&&key==XK_l)){if(ui.repairReview.active())ui.repairReview.cancel();else{ui.report=ui.reviewView.transcript;ui.outputPage=0;ui.reviewVisible=false;}}else if(key==XK_Page_Up&&ui.reviewPage)--ui.reviewPage;else if(key==XK_Page_Down&&ui.reviewPage+1<ui.reviewPages)++ui.reviewPage;else if(ui.reviewView.waiting&&c.frameReady){if(key==XK_Return||key==XK_KP_Enter){}else if(key==XK_BackSpace&&!ui.reviewAnswer.empty())ui.reviewAnswer.pop_back();else if(!(ev.xkey.state&(ControlMask|Mod1Mask))){auto t=typedText(ev.xkey);if(t.size()<=64-ui.reviewAnswer.size()&&std::all_of(t.begin(),t.end(),[](unsigned char ch){return ch>=32&&ch<=126;}))ui.reviewAnswer+=t;}}c.frameReady=false;dirty=true;break;}

            // A lock request is permitted even during an in-flight action. It
            // revokes authorization at completion, without cancelling mutation.
            if((ev.xkey.state&ControlMask)&&key==XK_l){ui.requestAdminLock();dirty=true;break;}
            if(ui.hubPage&&ui.aiPage&&ui.reportSearchEditing&&!ui.pending&&!ui.busy()){
                if(key==XK_Escape||key==XK_Tab||key==XK_ISO_Left_Tab){ui.reportSearchEditing=false;}
                else if(key==XK_Return||key==XK_KP_Enter){ui.reportSearchEditing=false;const auto cw=GuiLayout(width).content;const auto rows=reportRows(c,ui.report,cw-76);auto page=nextReportPage(rows,ui.reportSearch,aiReportRows(height,ui.reportFocus),ui.outputPage,true);if(page){ui.outputPage=*page;ui.message="Matching report page. Find next to continue.";}else ui.message="No matching text in report.";}
                else editKey(ui.reportEditor,ui.reportSearch,key,ev.xkey,128);
                c.frameReady=false;dirty=true;break;
            }
            if(ui.busy()){ui.palette.close();if(!ui.pending&&(key==XK_Page_Up||key==XK_Page_Down)&&(ui.hubPage||ui.maintenancePage)){const int cw=GuiLayout(width).content;const MaintenanceLayout ml{cw,height};const auto count=ui.hubPage?reportRows(c,ui.report,cw-76).size():ui.toolsPage?ui.output.size():commandDisplayRows(c,ui.output,ui.advancedPage?cw-76:ml.output().w-28).size();const auto rows=ui.hubPage?static_cast<unsigned>(ui.aiPage?aiReportRows(height,ui.reportFocus):desktopReportRows(height)):static_cast<unsigned>(ui.toolsPage?toolOutputRows(cw,height,ui.toolGroup):ui.advancedPage?networkOutputRows(height):ml.outputRows());if(key==XK_Page_Up&&ui.outputPage)--ui.outputPage;else if(key==XK_Page_Down&&ui.outputPage<lastPage(count,rows))++ui.outputPage;dirty=true;break;}if(key==XK_q){ui.message="Operation in progress; close after it finishes.";dirty=true;}break;}
            const bool shortcut=(ev.xkey.state&ControlMask)&&!(ev.xkey.state&Mod1Mask)&&(key==XK_k||key==XK_f);
            if(ui.palette.active()){
                if(ui.pending||shortcut||key==XK_Escape)ui.palette.close();
                else if(key==XK_Up)ui.palette.move(-1);
                else if(key==XK_Down)ui.palette.move(1);
                else if(key==XK_Return||key==XK_KP_Enter){if(auto page=ui.palette.accept())navigate(*page);}
                else if(key==XK_BackSpace)ui.palette.backspace();
                else if(!(ev.xkey.state&(ControlMask|Mod1Mask))){ui.palette.append(typedText(ev.xkey));}
                c.frameReady=false;dirty=true;break;
            }
            if(!ui.pending&&(ev.xkey.state&ControlMask)&&key==XK_comma){openSettings();c.frameReady=false;dirty=true;break;}
            if(shortcut){if(ui.palette.open(!ui.pending&&width>=700&&height>=620)){c.focus=-1;c.frameReady=false;dirty=true;}break;}
            if(!ui.pending&&key==XK_F12){c.artwork=!c.artwork;if(!saveAppearance({c.theme,c.artwork}))ui.message="Artwork changed for this session; preference could not be saved.";dirty=true;break;}
            if(!ui.pending&&key==XK_F11){c.cycleTheme();if(!saveAppearance({c.theme,c.artwork}))ui.message="Appearance changed for this session; preference could not be saved.";dirty=true;break;}
            if(!ui.pending&&!ui.taskSearch&&!ui.backupEditing&&key>=XK_F1&&key<=XK_F10){c.frameReady=false;navigate(guiPages[static_cast<std::size_t>(key-XK_F1)].page);dirty=true;break;}
            if(c.frameReady&&(ui.pending||(!(ui.backupPage&&ui.backupEditing)&&!ui.taskSearch))&&(key==XK_Tab||key==XK_ISO_Left_Tab)){if(!c.targets.empty()){const int n=static_cast<int>(c.targets.size());c.focus=(ev.xkey.state&ShiftMask)?(c.focus<0?n-1:(c.focus+n-1)%n):(c.focus+1)%n;}dirty=true;break;}
            if(c.frameReady&&(ui.pending||(!(ui.backupPage&&ui.backupEditing)&&!ui.taskSearch))&&(key==XK_Return||key==XK_space)&&c.focus>=0&&static_cast<std::size_t>(c.focus)<c.targets.size()){const auto r=c.targets[static_cast<std::size_t>(c.focus)];XEvent click{};click.xbutton.type=ButtonPress;click.xbutton.display=d;click.xbutton.window=w;click.xbutton.button=Button1;click.xbutton.x=physicalPixels(r.x+r.w/2,activeScale);click.xbutton.y=physicalPixels(r.y+r.h/2,activeScale);XPutBackEvent(d,&click);break;}
            if(ui.pending&&key!=XK_Escape)break;
            if(ui.tasks&&!ui.taskSearch&&!ui.pending&&!(ev.xkey.state&(ControlMask|Mod1Mask|ShiftMask))&&(key==XK_Up||key==XK_Down||key==XK_Page_Up||key==XK_Page_Down||key==XK_Home||key==XK_End)){
                const auto move=key==XK_Up?TaskMove::Up:key==XK_Down?TaskMove::Down:key==XK_Page_Up?TaskMove::PageUp:key==XK_Page_Down?TaskMove::PageDown:key==XK_Home?TaskMove::First:TaskMove::Last;
                const auto cursor=moveTaskCursor(ui.taskRows,ui.selected,ui.page,move,WorkspaceTable{height,226}.rows());ui.selected=cursor.selection;ui.page=cursor.page;c.focus=-1;ui.message=ui.selected?"Selected PID "+std::to_string(ui.selected->pid)+(ui.taskFrozen?". Paused; resume to review.":". Review end task separately."):"No matching actionable process.";dirty=true;break;
            }
            c.focus=-1;
            if(ui.tasks&&ui.taskSearch&&!ui.pending){if(key==XK_Return||key==XK_Escape||key==XK_Tab||key==XK_ISO_Left_Tab){ui.taskSearch=false;c.restoreFocus("Search",false);}else editKey(ui.taskEditor,ui.taskQuery,key,ev.xkey,128);ui.selected.reset();ui.page=0;ui.taskRows=filterTasks(ui.taskModel,ui.taskQuery,ui.taskSort);dirty=true;break;}if(ui.backupPage&&ui.backupEditing){ui.cancel();if(key==XK_Escape||key==XK_Return||key==XK_Tab||key==XK_ISO_Left_Tab){ui.backupEditing=false;c.restoreFocus(ui.backupField?"New destination absolute path":"Source absolute path",false);ui.message="Path editing finished. Tab to review or edit another field.";dirty=true;break;}else{auto& field=ui.backupField?ui.backupDestination:ui.backupSource;editKey(ui.backupEditor(),field,key,ev.xkey,240);}ui.message="Edit paths, then Review copy.";dirty=true;break;}if(ui.hubPage&&key==XK_Page_Down){if((ui.outputPage+1)*static_cast<std::size_t>(ui.aiPage?aiReportRows(height,ui.reportFocus):desktopReportRows(height))<reportRows(c,ui.report,GuiLayout(width).content-76).size())++ui.outputPage;dirty=true;break;}if(ui.hubPage&&key==XK_Page_Up){if(ui.outputPage)--ui.outputPage;dirty=true;break;}if(ui.maintenancePage&&key==XK_Page_Down){const int cw=GuiLayout(width).content;const MaintenanceLayout ml{cw,height};const auto count=ui.toolsPage?ui.output.size():commandDisplayRows(c,ui.output,ui.advancedPage?cw-76:ml.output().w-28).size();if(ui.outputPage<lastPage(count,ui.toolsPage?toolOutputRows(cw,height,ui.toolGroup):ui.advancedPage?networkOutputRows(height):ml.outputRows()))++ui.outputPage;dirty=true;break;}if(ui.maintenancePage&&key==XK_Page_Up){if(ui.outputPage)--ui.outputPage;dirty=true;break;}if(key==XK_Escape&&ui.pending){c.frameReady=false;ui.cancel();ui.offlineTarget.reset();ui.offlineChecked.reset();ui.packagePreview=0;ui.trimPreview=false;ui.cleanPreview=false;ui.message="Review cancelled. No further changes made.";dirty=true;}else if(key==XK_Escape){ui.message="No pending review. Use the window close button to exit.";dirty=true;}else if(key==XK_q){if(ui.closeAllowed())running=false;else{ui.message="Operation in progress; close after it finishes.";dirty=true;}}else if(key==XK_r){ui.cancel();ui.offlineTarget.reset();ui.offlineChecked.reset();ui.packagePreview=0;ui.trimPreview=false;ui.cleanPreview=false;if(ui.startupPage){ui.startupList=ui.startup.scan();ui.packages=auditPackages();ui.startupSelected.reset();}ui.selected.reset();ui.page=0;health=collectHealth();if(ui.tasks){ui.taskFrozen=ui.samplingPaused;refreshTasks(true);}else inventory=inspect(256);ui.message="Evidence refreshed. Pending action cancelled.";dirty=true;}break;}default:break;}}
#if defined(SYSPULSE_GUI_CAIRO)
        if(displayRefresh&&!ui.busy()){displayRefresh=false;const bool pending=ui.pending!=0;adjustDisplay(false);if(pending&&!ui.pending)ui.message="Review cancelled after display change. Review again.";}
#endif
        const auto now=Sample::Clock::now();
        if(!smoke&&!ui.reviewVisible&&!ui.repairCatalog&&!ui.updateChecking.valid()&&ui.updateSchedule.due(now,ui.autoUpdates,mapped,!ui.busy()&&!ui.pending&&!ui.palette.active())){
            ui.autoUpdates=automaticUpdateEnabled();if(ui.autoUpdates)checkUpdates(true);else dirty=true;
        }
        // One bounded read-only worker. Never poll /proc or /sys on the GUI thread
        // for periodic monitoring; discard observations from a previous page/epoch.
        const auto visiblePage=pageOf(ui);
        const int desiredMode=(!mapped||ui.samplingPaused||ui.settingsPage||ui.busy()||ui.pending||ui.palette.active()||ui.reviewVisible||ui.repairCatalog||ui.recoveryFormVisible||ui.technologyFormVisible)?0:
            visiblePage==GuiPage::Overview?1:visiblePage==GuiPage::Performance?2:(ui.tasks&&!ui.taskFrozen)?3:0;
        if(desiredMode!=monitorMode){monitorMode=desiredMode;resetMonitor();if(desiredMode==1||desiredMode==2){rates.reset();ui.deviceRows.clear();ui.transferHistory.clear();ui.history.push({});dirty=true;}}
        if(monitorRead.valid()&&monitorRead.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            try{auto result=monitorRead.get();if(result.epoch==monitorEpoch&&result.mode==monitorMode&&monitorMode){
                if(result.sample){auto& current=*result.sample;if(previous){rates=sampleRates(*previous,current);if(rates)ui.history.push(*rates);else ui.history.push({});}previous=std::move(current);health.memory=previous->system.memory;dirty=true;}
                if(result.devices){auto& sample=*result.devices;if(ui.deviceBaseline){auto measured=deviceRates(*ui.deviceBaseline,sample);ui.deviceRows=measured?std::move(*measured):std::vector<DeviceRate>{};
                    ui.deviceRows.erase(std::remove_if(ui.deviceRows.begin(),ui.deviceRows.end(),[](const DeviceRate& r){return r.kind==DeviceKind::Disk&&(r.name.rfind("loop",0)==0||r.name.rfind("ram",0)==0);}),ui.deviceRows.end());
                    std::sort(ui.deviceRows.begin(),ui.deviceRows.end(),[](const DeviceRate& a,const DeviceRate& b){if(a.kind!=b.kind)return a.kind<b.kind;return a.name<b.name;});}
                    ui.transferHistory.sample(sample,ui.deviceRows);ui.deviceBaseline=std::move(sample);dirty=true;}
                if(result.tasks&&result.started>=lastTask){applyTasks(std::move(*result.tasks),result.started,false);dirty=true;}
            }}catch(...){resetMonitor();if(monitorMode==1||monitorMode==2){rates.reset();ui.deviceRows.clear();ui.transferHistory.clear();ui.history.push({});dirty=true;}next=now+std::chrono::seconds(5);}
        }
        if(monitorMode&&!monitorRead.valid()&&now>=next){
            const int seconds=smoke?1:monitorMode==1?5:monitorMode==2?ui.sampleSeconds:5;
            next=now+std::chrono::seconds(seconds);
            const bool devices=monitorMode!=3&&deviceSampleDue(ui.deviceBaseline.has_value(),now,lastDeviceLaunch,seconds);
            const auto epoch=monitorEpoch;const auto mode=monitorMode;
            try{monitorRead=std::async(std::launch::async,[epoch,mode,devices]{MonitorRead result;result.mode=mode;result.epoch=epoch;result.started=Sample::Clock::now();if(mode==3)result.tasks=inspect(1024);else{result.sample=captureSample();if(devices)result.devices=captureDevices();}return result;});if(devices)lastDeviceLaunch=now;}catch(...){next=now+std::chrono::seconds(5);}
        }
        if(mapped&&now>=controlTick){controlTick=now+std::chrono::seconds(1);
            // Keep security/authorization timers independent of monitoring pause.
            const auto adminStatus=ui.job.adminStatus();if(ui.pending||ui.packagePreview||ui.trimPreview||ui.cleanPreview||ui.serviceListFresh||ui.offlineChecked||adminStatus!=ui.lastAdminStatus)dirty=true;ui.lastAdminStatus=adminStatus;}
        if(ui.performancePage){const auto last=detailCount(ui,rates,GuiLayout(width).content,height)-1;if(ui.page>last){ui.page=last;dirty=true;}}
        if(mapped&&dirty){if(!buffer||bufferWidth!=physicalW||bufferHeight!=physicalH){if(buffer){c.endFrame();XFreePixmap(d,buffer);}buffer=XCreatePixmap(d,w,physicalW,physicalH,DefaultDepth(d,s));bufferWidth=physicalW;bufferHeight=physicalH;}c.beginFrame(buffer,physicalW,physicalH,activeScale);
#if defined(SYSPULSE_GUI_CAIRO)
        if(!c.context&&activeScale!=100){activeScale=wantedScale=100;width=physicalW;height=physicalH;c.beginFrame(buffer,physicalW,physicalH,100);}
#endif
        render(c,width,height,rates,health,inventory,ui);c.flushFrame();XCopyArea(d,buffer,w,gc,0,0,physicalW,physicalH,0,0);XFlush(d);dirty=false;++draws;}
        if(smoke&&draws>=2&&rates&&rates->cpu&&(!narrowRequested||(width==700&&height==620))){
            XSync(d,False);auto* image=XGetImage(d,w,GuiLayout(width).sidebar+10,2,1,1,AllPlanes,ZPixmap);const bool ok=image&&XGetPixel(image,0,0)==c.accent;if(image)XDestroyImage(image);if(!ok)return 3;
            if(!narrowRequested){narrowRequested=true;XResizeWindow(d,w,700,620);XFlush(d);}
            else if(width==700&&height==620){auto* cardPixel=XGetImage(d,w,GuiLayout(width).sidebar+35,248,1,1,AllPlanes,ZPixmap);const bool wrapped=cardPixel&&XGetPixel(cardPixel,0,0)==c.card;if(cardPixel)XDestroyImage(cardPixel);if(!wrapped)return 5;std::cout<<"X11 wide/narrow rendering and live sampling smoke passed\n";break;}
        }
        if(smoke&&now>=deadline)return 4;
        pollfd fd{ConnectionNumber(d),POLLIN,0};const auto wake=monitorMode?std::min(next,controlTick):controlTick;const auto wait=std::chrono::duration_cast<std::chrono::milliseconds>(wake-Sample::Clock::now()).count();poll(&fd,1,monitorRead.valid()?25:(smoke||ui.busy()||ui.updateChecking.valid())?100:mapped?static_cast<int>(std::clamp<long long>(wait,1,1000)):-1);
    }
    clipboard.cancel();
    c.endFrame();
    if(buffer)XFreePixmap(d,buffer);
    if(c.titleFont)XFreeFont(d,c.titleFont);
    if(normal)XFreeFont(d,normal);
    if(heading)XFreeFont(d,heading);
    if(ic)XDestroyIC(ic);
    if(im)XCloseIM(im);
    XFreeGC(d,gc);XDestroyWindow(d,w);XCloseDisplay(d);return 0;
}
