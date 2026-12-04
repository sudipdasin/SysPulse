// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#if defined(SYSPULSE_GUI_RANDR)
#include <X11/Xlib.h>
#include <X11/extensions/randr.h>
// XRandR 1.5 public ABI, runtime-only build hosts.
extern "C" {
struct XRRMonitorInfo { Atom name; Bool primary,automatic; int noutput,x,y,width,height,mwidth,mheight; XID* outputs; };
Bool XRRQueryExtension(Display*,int*,int*);
Status XRRQueryVersion(Display*,int*,int*);
void XRRSelectInput(Display*,Window,int);
XRRMonitorInfo* XRRGetMonitors(Display*,Window,Bool,int*);
void XRRFreeMonitors(XRRMonitorInfo*);
}
#endif
