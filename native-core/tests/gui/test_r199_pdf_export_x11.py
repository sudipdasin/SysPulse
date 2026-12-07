import os,sys,time,subprocess
from pathlib import Path
from Xlib import X,XK,display,protocol
from PIL import Image
assert os.getuid()!=0
out=Path.cwd();d=display.Display();root=d.screen().root;app=subprocess.Popen([sys.argv[1],'--scale=100'],stdout=(out/'stdout.log').open('w'),stderr=(out/'stderr.log').open('w'));w=None
try:
 for _ in range(120):
  for ch in root.query_tree().children:
   if (ch.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r200+preview1'):w=ch;break
  if w:break
  assert app.poll() is None;time.sleep(.1)
 assert w is not None
 def snap(name):
  g=w.get_geometry();im=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);Image.frombytes('RGB',(g.width,g.height),im.data,'raw','BGRX').save(out/(name+'.png'))
 def click(x,y):
  w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x,root_y=y,event_x=x,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(.4)
 def key(name):
  k=d.keysym_to_keycode(XK.string_to_keysym(name));w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=0,detail=k,same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(.6)
 def export(x,y,needle,name):
  before=set(out.glob('SysPulse-health-*.pdf'))
  for _ in range(60):
   click(x,y)
   for p in set(out.glob('SysPulse-health-*.pdf'))-before:
    text=subprocess.check_output(['/usr/bin/pdftotext',str(p),'-'],text=True)
    if needle in text:
     assert p.stat().st_mode&0o777==0o600
     snap(name);print('PASS',name,flush=True);return
   time.sleep(.5)
  raise AssertionError('Missing exported '+name)
 w.configure(width=1366,height=760);d.sync();time.sleep(1);key('F10');time.sleep(2)
 export(228+175,462,'SysPulse local system health report','reports-normal')
 click(100,83+10*39+40+16);time.sleep(.5);click(228+100,190)
 export(1366-92,655,'FULL LOCAL REPORT','diagnosis-normal')
 w.configure(width=700,height=620);d.sync();time.sleep(1)
 export(700-92,515,'FULL LOCAL REPORT','diagnosis-compact')
 # Expand report and confirm the export remains present and functional.
 click(700-108,392);time.sleep(.5)
 export(700-92,515,'FULL LOCAL REPORT','diagnosis-expanded')
finally:
 app.terminate();app.wait(timeout=10);d.close()
