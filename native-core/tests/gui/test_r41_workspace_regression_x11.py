# SPDX-License-Identifier: GPL-3.0-or-later
import os,subprocess,time,sys
from pathlib import Path
from Xlib import X,XK,display,protocol
from PIL import Image
assert os.getuid()!=0 and Path.home().name.startswith("sp41home")
out=Path(sys.argv[2]);d=display.Display();root=d.screen().root;app=None;w=None

def start():
 global app,w
 app=subprocess.Popen([sys.argv[1]]);w=None
 for _ in range(100):
  for ch in root.query_tree().children:
   if (ch.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r41+preview1'):w=ch;break
  if w:break
  time.sleep(.05)
 assert w;time.sleep(.6)
def close():
 global app
 if app:app.terminate();app.wait(timeout=5);app=None;time.sleep(.2)
def snap(name):
 g=w.get_geometry();im=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);i=Image.frombytes('RGB',(g.width,g.height),im.data,'raw','BGRX');i.save(out/(name+'.png'));return i
def click(x,y,button=1):
 w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x+30,root_y=y+30,event_x=x,event_y=y,state=0,detail=button,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(.35)
def key(name,state=0):
 k=d.keysym_to_keycode(XK.string_to_keysym(name));w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=state,detail=k,same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(.35)
def nav(i,name=None,compact=False,dark=False):
 y=83+i*43+(20 if i>=4 else 0)+(20 if i>=8 else 0);click(25 if compact else 100,y+18);expected=(73,44,64) if dark else (251,233,237)
 # A report refresh may still be reading kernel data after the original fixed delay.
 for _ in range(60):
  im=snap(name or 'temp');rgb=im.getpixel((41 if compact else 210,y+18))
  if all(abs(a-b)<4 for a,b in zip(rgb,expected)):break
  assert app.poll() is None
  time.sleep(.05)
 else:raise AssertionError((i,rgb,expected))
def review(name):
 im=snap(name);g=w.get_geometry();off=228 if g.width>=1100 else 52;p=im.getpixel((off+250,g.height-24));assert p==(200,16,46),(name,p)
def cancel():
 g=w.get_geometry();off=228 if g.width>=1100 else 52;click(off+325,g.height-24);assert app.poll() is None
try:
 start();time.sleep(1.8);snap('overview');nav(1,'performance');click(228+65,124);snap('paused-performance');click(228+65,124);click(228+40+((w.get_geometry().width-228-110)//4+10)+15,124);snap('sampling-2sec');nav(2,'task-manager');nav(3,'storage');nav(4,'startup');nav(5,'services');nav(6,'package-tools');
 # Package group slot 5 is Repair packages (index 13), distinct from its preview.
 width=w.get_geometry().width-228;tw=(width-76-16)//3;tabw=(width-92)//3
 click(228+38+2*(tw+8)+12,226+54+12);review('repair-review');key('l',X.ControlMask);im=snap('lock-cancelled-review');g=w.get_geometry();assert im.getpixel((228+250,g.height-24))!=(200,16,46), 'Lock must cancel pending review';assert app.poll() is None
 click(228+38+tabw+8+10,203);snap('storage-tools');click(228+38+2*(tabw+8)+10,203);snap('desktop-optimization');nav(7,'network');nav(8,'recovery');nav(9,'desktop-catalog');dw=(width-84)//2;click(228+38+dw+8+10,203);snap('system-catalog');
 # overview quick tile is real navigation
 nav(0);qw=(width-76-24)//4;click(228+38+qw+8+15,420);snap('quick-services');
 y=83+5*43+20+18;assert snap('quick-services').getpixel((210,y))==(251,233,237)
 key('F11');key('F11');nav(0,'dark-overview',dark=True);nav(6,'dark-tools',dark=True);key('F12');snap('dark-flat');pref=Path.home()/'.syspulse-native-appearance';assert pref.read_text()=='SPUI120\n' and pref.stat().st_mode&0o777==0o600
 close();start();im=snap('persisted-dark');assert im.getpixel((230,160))[0]<100;key('F12');key('F11');assert pref.read_text()=='SPUI101\n'
 # narrow group layouts and action routing
 w.configure(width=700,height=620);d.sync();time.sleep(.5);nav(6,'compact-package-tools',compact=True);tabw=(648-92)//3;click(52+38+tabw+8+15,203);snap('compact-storage-tools');click(52+38+2*(tabw+8)+15,203);snap('compact-desktop-tools');nav(9,'compact-desktop-catalog',compact=True);nav(0,'compact-overview',compact=True);assert app.poll() is None
 key('q');assert app.wait(timeout=5)==0;app=None
 print('PASS: all ten destinations, all three routine groups, both desktop tool groups, repair review/lock cancellation, idle keyboard quit, quick link, private appearance persistence and relaunch, compact 700x620; no maintenance mutation executed')
finally:close();d.close()
