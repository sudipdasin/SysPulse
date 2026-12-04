#!/usr/bin/env python3
"""Disposable Xvfb 4480x1440 display, ordinary account, no real monitor changes."""
import ctypes as c, os, subprocess, sys, time
from pathlib import Path
from Xlib import X,Xatom,display
from PIL import Image
assert os.getuid()!=0 and Path.home().name.startswith("sp28home")
binary,out=sys.argv[1],Path(sys.argv[2]);out.mkdir(exist_ok=True)
X11=c.CDLL('libX11.so.6');R=c.CDLL('libXrandr.so.2')
class M(c.Structure):
 _fields_=[('name',c.c_ulong),('primary',c.c_int),('automatic',c.c_int),('noutput',c.c_int),('x',c.c_int),('y',c.c_int),('width',c.c_int),('height',c.c_int),('mwidth',c.c_int),('mheight',c.c_int),('outputs',c.POINTER(c.c_ulong))]
X11.XOpenDisplay.argtypes=[c.c_char_p];X11.XOpenDisplay.restype=c.c_void_p
X11.XDefaultRootWindow.argtypes=[c.c_void_p];X11.XDefaultRootWindow.restype=c.c_ulong
X11.XInternAtom.argtypes=[c.c_void_p,c.c_char_p,c.c_int];X11.XInternAtom.restype=c.c_ulong
X11.XSync.argtypes=[c.c_void_p,c.c_int];X11.XCloseDisplay.argtypes=[c.c_void_p]
R.XRRGetMonitors.argtypes=[c.c_void_p,c.c_ulong,c.c_int,c.POINTER(c.c_int)];R.XRRGetMonitors.restype=c.POINTER(M)
R.XRRFreeMonitors.argtypes=[c.POINTER(M)];R.XRRSetMonitor.argtypes=[c.c_void_p,c.c_ulong,c.POINTER(M)];R.XRRDeleteMonitor.argtypes=[c.c_void_p,c.c_ulong,c.c_ulong]
d=X11.XOpenDisplay(None);assert d;root=X11.XDefaultRootWindow(d);py=display.Display();r=py.screen().root
assert r.get_geometry().width==4480 and r.get_geometry().height==1440
assert not (Path.home()/'.syspulse-native-scale').exists()
a=M(X11.XInternAtom(d,b'SPTEST_LEFT',0),1,0,0,0,0,1920,1080,510,287,None)
b=M(X11.XInternAtom(d,b'SPTEST_RIGHT',0),0,0,0,1920,0,2560,1440,340,191,None)
R.XRRSetMonitor(d,root,c.byref(a));R.XRRSetMonitor(d,root,c.byref(b));X11.XSync(d,0)
n=c.c_int();p=R.XRRGetMonitors(d,root,1,c.byref(n));assert n.value>=2;R.XRRFreeMonitors(p)
r.change_property(py.intern_atom('RESOURCE_MANAGER'),Xatom.STRING,8,b'Xft.dpi: 96\n');py.sync()
app=None;w=None;removed=False
def wait(fn,label):
 for _ in range(100):
  if fn():return
  assert app is None or app.poll() is None, f'app exited {app.poll()}'
  time.sleep(.08)
 raise AssertionError(label)
def find():
 global w
 w=next((i for i in r.query_tree().children if (i.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r28+preview1')),None);return w is not None
def size():
 g=w.get_geometry();return g.width,g.height
def snap(name):
 def capture():
  g=w.get_geometry();im=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);return Image.frombytes('RGB',(g.width,g.height),im.data,'raw','BGRX')
 wait(lambda:capture().getpixel((int(size()[0]*.22),2))==(200,16,46),'frame not rendered');capture().save(out/(name+'.png'))
try:
 app=subprocess.Popen([binary]);wait(find,'window not found');wait(lambda:size()==(1366,760),'initial scale');snap('left-100');print('PASS left 100%',size(),flush=True)
 w.configure(x=1950,y=30);py.sync();wait(lambda:size()==(2520,1380),'right monitor 200% '+str(size()));snap('right-200');print('PASS move to higher-density monitor, 200% fit',size(),flush=True)
 w.configure(x=30,y=30);py.sync();wait(lambda:size()==(1260,690),'return to left '+str(size()));snap('left-return');print('PASS return to lower-density monitor, 100%',size(),flush=True)
 # Reconfigure root to single framebuffer and verify desktop fallback without restarting.
 R.XRRDeleteMonitor(d,root,a.name);R.XRRDeleteMonitor(d,root,b.name);X11.XSync(d,0);removed=True
 r.change_property(py.intern_atom('RESOURCE_MANAGER'),Xatom.STRING,8,b'Xft.dpi: 144\n');py.sync();wait(lambda:size()==(1890,1035),'single display fallback '+str(size()));snap('single-global-150');print('PASS virtual topology removal and global DPI fallback',size(),flush=True)
 assert not (Path.home()/'.syspulse-native-scale').exists();print('PASS automatic scale never wrote preference')
finally:
 if app:app.terminate();app.wait(timeout=5)
 if not removed:R.XRRDeleteMonitor(d,root,a.name);R.XRRDeleteMonitor(d,root,b.name);X11.XSync(d,0)
 py.close();X11.XCloseDisplay(d)
