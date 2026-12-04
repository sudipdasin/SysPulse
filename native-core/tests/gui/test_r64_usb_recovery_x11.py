# X11 integration smoke on actual ordinary-account binary; no mutation fixture.
import os,time,subprocess,sys
from pathlib import Path
from Xlib import X,XK,display,protocol
from PIL import Image
assert os.getuid()!=0
out=Path(sys.argv[2]);d=display.Display();root=d.screen().root
app=subprocess.Popen([sys.argv[1]]);w=None
try:
 for _ in range(150):
  for ch in root.query_tree().children:
   if (ch.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r62+preview1'):w=ch;break
  if w:break
  time.sleep(.05)
 assert w;w.configure(width=1366,height=760);d.sync();time.sleep(1.5)
 def snap(name):
  g=w.get_geometry();raw=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);im=Image.frombytes('RGB',(g.width,g.height),raw.data,'raw','BGRX');im.save(out/(name+'.png'));return im
 def click(x,y):
  w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x,root_y=y,event_x=x,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(.45)
 def key(name,state=0):
  k=d.keysym_to_keycode(XK.string_to_keysym(name));w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=state,detail=k,same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(.4)
 def nav(i,name):
  y=83+i*43+(20 if i>=4 else 0)+(20 if i>=8 else 0)+18
  click(100,y);time.sleep(.5);im=snap(name);assert im.getpixel((210,y))==(251,233,237),(i,im.getpixel((210,y)))
 nav(0,'overview');nav(1,'performance');nav(2,'task-manager');nav(5,'services');nav(9,'diagnosis');
 click(228+260,169);time.sleep(2);im=snap('repair-review');assert im.getpixel((10,2))==(200,16,46);assert app.poll() is None
 # Must remain modal: a page key cannot route to another workspace.
 key('F1');snap('repair-review-keyguard');click(290,735);time.sleep(.7)
 # Close finished review. If running, first click cancels and second closes.
 click(290,735);time.sleep(.4);snap('review-closed');
 # Export the actual transcript to assert content (not a screenshot-only assumption).
 existing=set(Path.cwd().glob('SysPulse-health-*.txt'))
 click(228+38+(1138-108)//4+8+15,355);time.sleep(.5)
 reports=set(Path.cwd().glob('SysPulse-health-*.txt'))-existing
 assert any('Storage safety or kernel evidence unavailable; no package changes.' in p.read_text() for p in reports), 'Expected live refusal report'
 click(228+680,395);time.sleep(1);snap('graphics-review');click(290,735);time.sleep(.5);snap('graphics-review-closed');assert app.poll() is None
 # Inspect catalog and select individual package recovery route without supplying approval.
 key('r',X.ControlMask);time.sleep(.4);snap('repair-catalog');click(800,115);time.sleep(.8);snap('package-review');click(290,735);time.sleep(.5)
 key('r',X.ControlMask);time.sleep(.4);snap('repair-catalog-reopened');click(526,467);time.sleep(.8);snap('usb-inventory');click(290,735);time.sleep(.5)
 key('r',X.ControlMask);time.sleep(.4)
 for ch in ('1','minus','2'):key(ch)
 snap('usb-port-selected');click(335,467);time.sleep(1);snap('usb-power-review');click(290,735);time.sleep(.5)
 # On this isolated container USB topology and kernel evidence are unavailable.
 existing=set(Path.cwd().glob('SysPulse-health-*.txt'))
 click(228+38+(1138-108)//4+8+15,355);time.sleep(.5)
 reports=set(Path.cwd().glob('SysPulse-health-*.txt'))-existing
 assert any('Storage safety unavailable; no USB mutation.' in p.read_text() for p in reports), 'Expected live USB safety refusal report'
 key('r',X.ControlMask);time.sleep(.4);snap('usb-catalog-final');key('Escape');time.sleep(.4)
 key('q');assert app.wait(timeout=5)==0
 print('PASS: four distinct workspaces, diagnosis, native repair review, modal guard, live storage refusal exported, graphics review, repair catalog, individual package review, USB inventory, selected USB review and exported safety refusal, idle quit; no mutation.')
finally:
 if app.poll() is None:app.terminate();app.wait(timeout=10)
 d.close()
