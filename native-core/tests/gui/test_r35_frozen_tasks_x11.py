#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Actual X11 pause/review interlock and compact layout, no confirmed process termination."""
import ctypes,os,sys,time,subprocess
from pathlib import Path
from Xlib import X,XK,display,protocol
from PIL import Image
assert os.getuid()!=0
out=Path(sys.argv[2]);out.mkdir(parents=True,exist_ok=True)
d=display.Display();root=d.screen().root
app=subprocess.Popen([sys.argv[1],'--scale=100']);w=None
child=subprocess.Popen([sys.executable,'-c',"import ctypes,time; ctypes.CDLL(None).prctl(15,b'sp35fixture',0,0,0); time.sleep(120)"])
def wait(fn,msg):
 for _ in range(100):
  if fn():return
  assert app.poll() is None
  time.sleep(.08)
 raise AssertionError(msg)
def find():
 global w
 w=next((c for c in root.query_tree().children if (c.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r35+preview1')),None);return w is not None
def image():
 g=w.get_geometry();return Image.frombytes('RGB',(g.width,g.height),w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff).data,'raw','BGRX')
def snap(name):image().save(out/(name+'.png'))
def key(k):
 w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=0,detail=d.keysym_to_keycode(XK.string_to_keysym(k)),same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(.32)
def click(x,y):
 w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x,root_y=y,event_x=x,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(.4)
def selected():
 i=image();off=228 if i.width>=1100 else 52
 return [j for j in range(10) if i.getpixel((off+33,236+22*j))==(251,233,237)]
def review():
 im=image();off=228 if im.width>=1100 else 52;return im.getpixel((off+250,im.height-24))==(200,16,46)
def search_fixture(off):
 click(off+200,177)
 for k in 'pid':key(k)
 # X11 colon uses Shift+semicolon; use ordinary keyboard events.
 w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=X.ShiftMask,detail=d.keysym_to_keycode(XK.string_to_keysym('semicolon')),same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(.32)
 for k in str(child.pid):key(k)
 key('Tab');key('Home');wait(lambda:len(selected())==1,'fixture selection')
try:
 wait(find,'window');w.set_input_focus(X.RevertToParent,X.CurrentTime);d.sync();wait(lambda:image().getpixel((238,2))==(200,16,46),'first frame')
 snap('overview');key('F2');snap('performance');key('F9');snap('recovery');key('F3');time.sleep(.5)
 search_fixture(228);snap('live-selection');width=image().width-228;bw=(width-110)//4
 click(228+width-95,472);key('Home');wait(lambda:len(selected())==1,'frozen selection');snap('paused');before=image().crop((258,226,image().width-30,446)).tobytes();time.sleep(2.8);assert image().crop((258,226,image().width-30,446)).tobytes()==before,'frozen table changed'
 click(228+40+bw+10+bw//2,123);assert not review(),'frozen review opened';assert child.poll() is None;snap('paused-review-refused')
 click(228+width-95,472);wait(lambda:not selected(),'resume clears selection');key('Home');wait(lambda:len(selected())==1,'fresh selection');click(228+40+bw+10+bw//2,123);wait(review,'live review');snap('live-review');key('Escape');wait(lambda:not review(),'cancel review');assert child.poll() is None
 w.configure(width=700,height=620);d.sync();wait(lambda:image().size==(700,620),'compact dimensions');time.sleep(.7);key('Home');wait(lambda:len(selected())==1,'compact selection');snap('compact-live');click(700-95,472);key('Home');wait(lambda:len(selected())==1,'compact frozen selection');snap('compact-paused');bw=(648-110)//4;click(52+40+bw+10+bw//2,123);assert not review(),'compact frozen review opened';assert child.poll() is None
 print('PASS: live and compact selection, immutable paused table, paused review refusal, resume clears selection, live review and cancel, fixture alive',flush=True)
finally:
 app.terminate();app.wait(timeout=5);child.terminate();child.wait(timeout=5);d.close()
