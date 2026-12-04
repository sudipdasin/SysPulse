#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Packaged X11 acceptance: controlled process fixtures, no termination requests confirmed."""
import os,sys,time,subprocess,ctypes
from pathlib import Path
from Xlib import X,XK,display,protocol
from PIL import Image
assert os.getuid()!=0 and Path.home().name.startswith('sp31home')
binary,out=sys.argv[1],Path(sys.argv[2]);out.mkdir(parents=True,exist_ok=True)
libc=ctypes.CDLL(None);assert libc.prctl(15,b'sp34parent',0,0,0)==0
childcode="import ctypes,time; assert ctypes.CDLL(None).prctl(15,b'sp34worker',0,0,0)==0; time.sleep(120)"
children=[subprocess.Popen([sys.executable,'-c',childcode]) for _ in range(2)]
d=display.Display();root=d.screen().root;app=subprocess.Popen([binary,'--scale=100']);w=None

def wait(fn,msg):
 for _ in range(120):
  if fn():return
  assert app.poll() is None
  time.sleep(.05)
 if w is not None:
  try:snap('failure-frame')
  except Exception:pass
 raise AssertionError(msg)
def find():
 global w
 w=next((c for c in root.query_tree().children if (c.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r34+preview1')),None);return w is not None
def image():
 g=w.get_geometry();return Image.frombytes('RGB',(g.width,g.height),w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff).data,'raw','BGRX')
def snap(name):
 i=image();i.save(out/(name+'.png'));return i
def key(k,state=0):
 w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=state,detail=d.keysym_to_keycode(XK.string_to_keysym(k)),same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(.18)
def click(x,y):
 w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x,root_y=y,event_x=x,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(.25)
def selected():
 i=image();off=228 if i.width>=1100 else 52
 return [j for j in range(10) if i.getpixel((off+33,236+22*j))==(251,233,237)]
def select_area():
 i=image();return i.crop((228+30,226,i.width-30,446)).tobytes()
try:
 wait(find,'window');w.set_input_focus(X.RevertToParent,X.CurrentTime);d.sync();wait(lambda:image().getpixel((238,2))==(200,16,46),'first frame');key('F3');time.sleep(.7)
 # Cycle to Tree. Enter filter by known process name; Tab returns to Search.
 for _ in range(4):click(228+80,177)
 click(228+200,177)
 for letter in 'sp34worker':key(letter)
 key('Tab');wait(lambda:image().getpixel((228+167,178))==(36,105,191),'search focus ring');snap('search-focus')
 key('Home');wait(lambda:len(selected())==1,'first matching process selected');first=selected()[0];snap('tree-first')
 key('Down');wait(lambda:len(selected())==1 and selected()[0]!=first,'next matching process selected');second=selected()[0];snap('tree-second')
 key('Up');wait(lambda:selected()==[first],'previous matching process selected');time.sleep(2.4);assert selected()==[first],'live refresh lost selection';snap('tree-retained')
 # Parent-only rows remain visible but must clear an existing action selection.
 assert first>0,'fixture hierarchy not visible on same page';click(228+55,236+(first-1)*22);wait(lambda:not selected(),'context parent not actionable');snap('context-refused')
 key('Home');wait(lambda:selected()==[first],'home selection restored');width=w.get_geometry().width-228;bw=(width-110)//4;click(228+40+bw+10+bw//2,123);wait(lambda:image().getpixel((478,736))==(200,16,46),'review opened');snap('review');key('Return');wait(lambda:image().getpixel((478,736))!=(200,16,46),'review cancelled');assert all(c.poll() is None for c in children);snap('cancelled')
 click(228+200,177);key('Tab');key('Home');wait(lambda:selected()==[first],'query retained on reopen');click(228+width-75,177);wait(lambda:not selected(),'clear deselects');snap('cleared')
 w.configure(width=700,height=620);d.sync();time.sleep(.7);key('End');wait(lambda:len(selected())==1,'compact End selection');snap('compact-end');key('Page_Up');wait(lambda:len(selected())==1,'compact paging');snap('compact-page-up')
 assert all(c.poll() is None for c in children)
 print('PASS tree search context, Tab focus, keyboard match navigation, refresh identity, parent refusal, review cancel, retained query, Clear, compact pagination; fixture children alive',flush=True)
finally:
 app.terminate();app.wait(timeout=5)
 for c in children:c.terminate();c.wait(timeout=5)
 d.close()
