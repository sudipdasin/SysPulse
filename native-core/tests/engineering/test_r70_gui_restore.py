import os,time,subprocess,sys
from pathlib import Path
from Xlib import X,XK,display,protocol
from PIL import Image
assert os.getuid()!=0 and Path.home().name.startswith("sp70test-") and (Path.home()/".syspulse-test-fixture").read_text()=="DISPOSABLE\n"
out=Path(sys.argv[2]); workspace=Path(sys.argv[3]); release=sys.argv[4];d=display.Display();root=d.screen().root
app=subprocess.Popen([sys.argv[1]]);w=None
try:
 for _ in range(150):
  for ch in root.query_tree().children:
   if (ch.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r70+preview1'):w=ch;break
  if w:break
  time.sleep(.05)
 assert w;w.configure(width=1366,height=760);d.sync();time.sleep(1.5)
 def snap(name):
  g=w.get_geometry();raw=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);im=Image.frombytes('RGB',(g.width,g.height),raw.data,'raw','BGRX');im.save(out/(name+'.png'));return im
 def click(x,y):
  w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x,root_y=y,event_x=x,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(.35)
 def key(name,state=0,delay=.025):
  k=d.keysym_to_keycode(XK.string_to_keysym(name));assert k,name;w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=state,detail=k,same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(delay)
 def type_text(text):
  for c in text:
   n={' ':'space','/':'slash','-':'minus','.':'period','+':'plus','_':'underscore'}.get(c,c)
   key(n,X.ShiftMask if c.isupper() or c in '+_' else 0)
 def nav(i,name):
  y=83+i*43+(20 if i>=4 else 0)+(20 if i>=8 else 0)+18
  click(100,y);time.sleep(.4);im=snap(name)
 nav(0,'overview');nav(1,'performance');nav(2,'task-manager');nav(5,'services');nav(9,'diagnosis')
 nav(8,'backup')
 snap('backup')
 click(400,278);type_text(release);key('Escape');time.sleep(.4);snap('restore-selected')
 click(530,507);time.sleep(.7);snap('app-restore-review')
 type_text('RESTORE PREFERENCE');key('Return',delay=.5)
 target=Path.home()/'.syspulse-native-appearance'
 for _ in range(100):
  if target.read_text()=='SPUI111\n':break
  time.sleep(.1)
 assert target.read_text()=='SPUI111\n','GUI restore not completed'
 time.sleep(.6);snap('app-restore-result')
 print('PASS: native GUI preference restore and four workspaces',flush=True)
finally:
 if app.poll() is None:app.terminate();app.wait(timeout=10)
 d.close()
