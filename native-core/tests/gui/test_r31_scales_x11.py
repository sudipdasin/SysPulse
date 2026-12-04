#!/usr/bin/env python3
"""X11 interaction tests. Run as a disposable ordinary account on Xvfb."""
import os,sys,time,subprocess,math
from pathlib import Path
from Xlib import X,XK,display,protocol,Xatom,error
from PIL import Image
assert os.getuid()!=0 and Path.home().name.startswith("sp31home")
binary,out=sys.argv[1],Path(sys.argv[2]); d=display.Display();root=d.screen().root
app=None; w=None;scale=100

def start(s,auto=False):
 global app,w,scale
 scale=s;w=None
 if auto:
  root.change_property(d.intern_atom('RESOURCE_MANAGER'),Xatom.STRING,8,b'Xft.dpi: 144\n');d.sync()
 app=subprocess.Popen([binary]+([] if auto else ['--scale='+str(s)]))
 for _ in range(100):
  for ch in root.query_tree().children:
   if (ch.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r31+preview1'):w=ch;break
  if w:break
  time.sleep(.05)
 assert w
 for _ in range(100):
  g=w.get_geometry()
  if g.width==math.ceil(1366*s/100) and g.height==math.ceil(760*s/100) and w.get_attributes().map_state==X.IsViewable:
   try:
    im=w.get_image(math.ceil(240*s/100),2,1,1,X.ZPixmap,0xffffffff)
    if Image.frombytes('RGB',(1,1),im.data,'raw','BGRX').getpixel((0,0))==(200,16,46):break
   except error.BadMatch:pass
  time.sleep(.1)
 else:raise AssertionError('first actual frame missing')

def close():
 global app
 if app:app.terminate();app.wait(timeout=5);app=None;time.sleep(.1)
def px(v):return math.ceil(v*scale/100)
def snap(name,save=True):
 g=w.get_geometry();im=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);i=Image.frombytes('RGB',(g.width,g.height),im.data,'raw','BGRX')
 if save:i.save(out/(name+'.png'))
 return i

def click(x,y):
 x,y=px(x),px(y);w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x+30,root_y=y+30,event_x=x,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(.25)
def key(k,state=0):
 keycode=d.keysym_to_keycode(XK.string_to_keysym(k));assert keycode,k
 w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=state,detail=keycode,same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(.22)
def check_pixel(im,x,y,expected):
 a=im.getpixel((px(x),px(y)));assert all(abs(a[i]-expected[i])<5 for i in range(3)),(scale,x,y,a,expected)
def nav(i,name=None):
 y=83+i*43+(20 if i>=4 else 0)+(20 if i>=8 else 0);click(100,y+18);im=snap(name or 'check',bool(name));check_pixel(im,210,y+18,(251,233,237))
def review():
 # package-group tile 5, the dependency repair simulation review
 tw=(1138-76-16)//3;click(228+38+2*(tw+8)+12,226+54+12)
 im=snap(f'{scale}-review-cancel-focus');check_pixel(im,228+250,760-24,(200,16,46))
 # Cancel is focused on entry; pressing Enter must dismiss, not run the action.
 key('Return');im=snap(f'{scale}-keyboard-cancelled');assert im.getpixel((px(228+250),px(760-24)))!=(200,16,46)

try:
 p=Path.home()/'.syspulse-native-appearance';p.write_text('SPUI101\n');p.chmod(0o600)
 for s in (100,125,150,175,200):
  start(s);nav(0,f'{s}-overview');nav(1,f'{s}-performance');nav(2,f'{s}-task-manager');nav(6,f'{s}-tools');review();key('Escape');assert app.poll() is None
  key('comma',X.ControlMask);snap(f'{s}-settings');key('F11');key('F11');snap(f'{s}-settings-dark');key('F11');close();print(f'PASS: {s}% actual render, mouse navigation, keyboard cancel, settings and theme',flush=True)
 start(100);key('comma',X.ControlMask);half=(1138-96)//2;click(228+56+half+20,297);time.sleep(.5);scale=125;g=w.get_geometry();assert (g.width,g.height)==(1708,950),(g.width,g.height);snap('settings-scale-control');close();print('PASS: GUI scale control changes actual window and rendering dimensions',flush=True)
 (Path.home()/".syspulse-native-scale").unlink(missing_ok=True);start(150,True);nav(6,'auto-dpi-150');close();print('PASS: automatic Xft.dpi startup detection',flush=True)
finally:close();d.close()
