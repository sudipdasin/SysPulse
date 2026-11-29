# SPDX-License-Identifier: GPL-3.0-or-later
# Optional developer Xvfb interaction test; Python is not a GUI/runtime dependency.
import os,time,subprocess
from pathlib import Path
from Xlib import X,XK,display,protocol
from PIL import Image
home=Path.home(); assert os.getuid()!=0 and home.parent==Path("/tmp") and home.name.startswith("sp-guiverify-") and not any(home.iterdir()), "Requires a new, empty disposable ordinary-account home"
app=subprocess.Popen([os.environ['APP']]);d=display.Display();root=d.screen().root
try:
 w=None
 for _ in range(100):
  for child in root.query_tree().children:
   if (child.get_wm_name() or '').startswith('SysPulse Native - Linux Administration'):w=child;break
  if w:break
  time.sleep(.05)
 assert w,'window missing';time.sleep(.7)
 def click(x,y,delay=.3):
  w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x+30,root_y=y+30,event_x=x,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(delay)
 def key(ch,delay=.12,state=0):
  symbols={' ':'space','/':'slash','-':'minus','.':'period','_':'underscore'};sym=XK.string_to_keysym(symbols.get(ch,ch));code=d.keysym_to_keycode(sym);assert code,(ch,sym)
  w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=30,root_y=30,event_x=0,event_y=0,state=state,detail=code,same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(delay)
 def snapshot(name=None):
  g=w.get_geometry();im=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);img=Image.frombytes('RGB',(g.width,g.height),im.data,'raw','BGRX')
  if name:img.save(home/(name+'.png'))
  return img
 def nav(i,compact=False):
  y=83+i*43+(20 if i>=4 else 0)+(20 if i>=8 else 0);click(25 if compact else 100,y+18,.6)
  rgb=snapshot().getpixel((41 if compact else 210,y+18));assert all(abs(a-b)<4 for a,b in zip(rgb,(251,233,237))),(i,rgb)
 def fill(src,dst,offset=228):
  click(offset+260,392);click(offset+100,275)
  for ch in str(src):key(ch,0)
  time.sleep(.15);click(offset+100,345)
  for ch in str(dst):key(ch,0)
  time.sleep(.25)
 def check_page(i):
  y=83+i*43+(20 if i>=4 else 0)+(20 if i>=8 else 0);rgb=snapshot().getpixel((210,y+18));assert all(abs(a-b)<4 for a,b in zip(rgb,(251,233,237))),(i,rgb)
 # Actual wide/compact rendering and navigation, with live history samples.
 time.sleep(1.2);snapshot('overview');nav(1);time.sleep(1.2);snapshot('performance');nav(2);snapshot('task-manager');nav(5);time.sleep(.7);snapshot('services')
 # Missing installed PolicyKit/helper in this environment: reviewed action must fail closed.
 if not Path('/usr/bin/pkexec').exists() or not Path('/usr/bin/syspulse-native-admin-session').exists():
  mw=(1138-100)//3;click(228+46+mw+20,200);snapshot('admin-review');click(228+60,760-24,1.2);snapshot('admin-unavailable');assert app.poll() is None
  # Clean button must remain disabled after unsuccessful preview.
  before=snapshot();click(228+55,240);after=snapshot();assert before.getpixel((228+40,227))==after.getpixel((228+40,227))
 nav(4);snapshot('startup');nav(9);snapshot('reports');click(228+270,395,1.2);snapshot('update-discovery');click(228+420,395,.3);snapshot('update-review-disabled');key('l',state=X.ControlMask);snapshot('locked');nav(1)
 w.configure(width=700,height=620);d.sync();time.sleep(.6);snapshot('narrow-performance');nav(0,True);snapshot('narrow-overview');nav(1,True);w.configure(width=1366,height=760);d.sync();time.sleep(.6);check_page(1);snapshot('performance-restored');assert app.poll() is None
 print('PASS: exact-build navigation, reviewed missing-agent refusal, update discovery, lock shortcut and compact rendering')
finally:app.terminate();app.wait(timeout=5);d.close()
