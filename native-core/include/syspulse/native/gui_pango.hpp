// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Stable public Pango C ABI, as with gui_cairo.hpp, for runtime-only build hosts.
#if defined(SYSPULSE_GUI_PANGO)
extern "C" {
typedef struct _cairo cairo_t;
struct _PangoLayout; using PangoLayout=_PangoLayout;
struct PangoRectangle { int x,y,width,height; };
struct _PangoAttrList; using PangoAttrList=_PangoAttrList;
struct _PangoAttrClass;
struct PangoAttribute { const _PangoAttrClass* klass; unsigned start_index,end_index; };
PangoAttrList* pango_attr_list_new();
void pango_attr_list_insert(PangoAttrList*,PangoAttribute*);
void pango_attr_list_unref(PangoAttrList*);
PangoAttribute* pango_attr_background_new(unsigned short,unsigned short,unsigned short);
PangoAttribute* pango_attr_foreground_new(unsigned short,unsigned short,unsigned short);
void pango_layout_set_attributes(PangoLayout*,PangoAttrList*);
void pango_layout_get_cursor_pos(PangoLayout*,int,PangoRectangle*,PangoRectangle*);
void pango_layout_move_cursor_visually(PangoLayout*,int,int,int,int,int*,int*);
struct _PangoContext; struct _PangoFontMap;
_PangoFontMap* pango_cairo_font_map_get_default();
_PangoContext* pango_font_map_create_context(_PangoFontMap*);
PangoLayout* pango_layout_new(_PangoContext*);
struct _PangoFontDescription; using PangoFontDescription=_PangoFontDescription;
PangoLayout* pango_cairo_create_layout(cairo_t*);
void pango_cairo_show_layout(cairo_t*,PangoLayout*);
PangoFontDescription* pango_font_description_from_string(const char*);
void pango_font_description_set_absolute_size(PangoFontDescription*,double);
void pango_font_description_free(PangoFontDescription*);
void pango_layout_set_font_description(PangoLayout*,const PangoFontDescription*);
void pango_layout_set_text(PangoLayout*,const char*,int);
void pango_layout_get_pixel_size(PangoLayout*,int*,int*);
int pango_layout_get_baseline(PangoLayout*);
void g_object_unref(void*);
}
#endif
