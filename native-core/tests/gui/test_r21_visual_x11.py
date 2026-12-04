import subprocess,time,sys
from pathlib import Path
from Xlib import X,XK,display,protocol
from PIL import Image
out=Path(sys.argv[2]);d=display.Display();root=d.screen().root;app=subprocess.Popen([sys.argv[1]]);w=None
try:
 for _ in range(100):
  for ch in root.query_tree().children:
   if (ch.get_wm_name() or '').startswith('SysPulse Native - Linux Administration'):w=ch;break
  if w:break
  time.sleep(.05)
 assert w;time.sleep(2.5)
 def snap(name):
  g=w.get_geometry();im=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);i=Image.frombytes('RGB',(g.width,g.height),im.data,'raw','BGRX');i.save(out/(name+'.png'));return i
 def click(x,y):
  w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x+30,root_y=y+30,event_x=x,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(.5)
 def key(name):
  k=d.keysym_to_keycode(XK.string_to_keysym(name));w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=0,detail=k,same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(.4)
 def nav(i,name):
  y=83+i*43+(20 if i>=4 else 0)+(20 if i>=8 else 0);click(100,y+18);img=snap(name);rgb=img.getpixel((210,y+18));expected=(73,44,64) if name.startswith('dark') else (251,233,237);assert all(abs(a-b)<4 for a,b in zip(rgb,expected)),(i,rgb,expected)
 def review(name):
  im=snap(name);g=w.get_geometry();p=im.getpixel((228+250,g.height-24));assert p==(200,16,46),(name,p)
 def cancel():
  click(228+325,w.get_geometry().height-24);assert app.poll() is None
 snap('overview');g=w.get_geometry();mw=(g.width-228-100)//3;bw=(g.width-228-110)//4
 nav(1,'performance');nav(2,'task-manager');nav(6,'system-tools');click(228+38+(mw+8)+15,188+4*37+15);review('package-repair-review');cancel()
 nav(5,'services');nav(3,'storage');nav(9,'desktop-reports');nav(0,'overview-light')
 key('F11');key('F11');im=snap('dark-overview');assert im.getpixel((228+35,160))[0]<100
 nav(1,'dark-performance');nav(6,'dark-system-tools');nav(2,'dark-task-manager');key('F11');im=snap('auto-light');assert im.getpixel((228+35,160))[0]>150
 w.configure(width=700,height=620);d.sync();time.sleep(.7);key('F7');snap('compact-system-tools');assert app.poll() is None
 print('PASS: light and dark overview, performance, task manager, tools, services, storage, reports, exact routine repair preview, cancel, compact layout; no mutation executed')
finally:
 app.terminate();app.wait(timeout=5);d.close()
