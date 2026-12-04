#!/usr/bin/env python3
"""Real X11 clipboard acceptance. Run as an ordinary account in disposable Xvfb."""
import os,sys,time,subprocess,select
from pathlib import Path
from Xlib import X,XK,display,protocol
from PIL import Image
assert os.getuid()!=0 and Path.home().name.startswith('sp29home')
binary,out=sys.argv[1],Path(sys.argv[2]);out.mkdir(exist_ok=True,parents=True)
d=display.Display();root=d.screen().root;peer=root.create_window(0,0,1,1,0,d.screen().root_depth);clip=d.intern_atom('CLIPBOARD');utf8=d.intern_atom('UTF8_STRING');prop=d.intern_atom('SP29_TEST_CLIP');app=subprocess.Popen([binary,'--scale=100'],env={**os.environ,'LC_ALL':'C.UTF-8','XMODIFIERS':'@im=none'});w=None

def wait(fn,msg):
 for _ in range(100):
  if fn():return
  assert app.poll() is None,'app exited'
  time.sleep(.05)
 raise AssertionError(msg)
def find():
 global w
 w=next((c for c in root.query_tree().children if (c.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r29+preview1')),None);return w is not None
def image():
 g=w.get_geometry();return Image.frombytes('RGB',(g.width,g.height),w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff).data,'raw','BGRX')
def snap(name):
 i=image();i.save(out/(name+'.png'));return i
def key(k,state=0):
 w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=state,detail=d.keysym_to_keycode(XK.string_to_keysym(k)),same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(.16)
def click(x,y):
 w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x,root_y=y,event_x=x,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(.2)
def ev(kind):
 deadline=time.monotonic()+3
 while time.monotonic()<deadline:
  while d.pending_events():
   e=d.next_event()
   if e.type==kind:return e
  select.select([d.fileno()],[],[],.1)
 raise AssertionError('event missing '+str(kind))
def paste(text,respond=True):
 peer.set_selection_owner(clip,X.CurrentTime);d.sync();key('v',X.ControlMask);r=ev(X.SelectionRequest)
 if respond:
  r.requestor.change_property(r.property,utf8,8,text);r.requestor.send_event(protocol.event.SelectionNotify(time=r.time,requestor=r.requestor,selection=r.selection,target=r.target,property=r.property),event_mask=0);d.sync();time.sleep(.25)
 return r
def read_clip():
 peer.convert_selection(clip,utf8,prop,X.CurrentTime);d.flush();r=ev(X.SelectionNotify);assert r.property==prop;value=peer.get_full_property(prop,utf8).value;return value.encode("utf-8") if isinstance(value,str) else bytes(value)
def copy_field(expected):
 key('a',X.ControlMask);key('c',X.ControlMask);assert read_clip()==expected
source=Path.home()/'café.txt';dest=Path.home()/'café-copy.txt';source.write_text('isolated clipboard fixture\n')
try:
 wait(find,'window');w.set_input_focus(X.RevertToParent,X.CurrentTime);d.sync();wait(lambda:image().getpixel((238,2))==(200,16,46),'first frame');key('F9');click(298,278)
 paste(os.fsencode(source));copy_field(os.fsencode(source));snap('source-copy');key('x',X.ControlMask);assert read_clip()==os.fsencode(source);key('z',X.ControlMask);copy_field(os.fsencode(source));key('y',X.ControlMask);key('v',X.ControlMask);time.sleep(.4);copy_field(os.fsencode(source));snap('undo-redo-paste')
 paste(b'bad\npath');copy_field(os.fsencode(source));paste(b'x'*241);copy_field(os.fsencode(source));paste(b'\xff');copy_field(os.fsencode(source));print('PASS actual external UTF-8 paste, copy, cut, undo, redo, self-paste and invalid payload refusal',flush=True)
 r=paste(b'not-used',False);click(298,348);d.sync();# request window must have been destroyed, so a delayed reply cannot reach another field
 from Xlib import error
 try:r.requestor.get_geometry();raise AssertionError('old request window survived field change')
 except error.BadDrawable:pass
 paste(os.fsencode(dest));copy_field(os.fsencode(dest));key('Return');click(318,395);im=snap('exact-review');assert im.getpixel((478,736))==(200,16,46),'review not open';key('Return');snap('cancelled');assert not dest.exists() and source.read_text()=='isolated clipboard fixture\n';print('PASS field-switch cancellation, byte-exact recovery review, default Cancel; no copy',flush=True)
finally:
 app.terminate();app.wait(timeout=5);source.unlink(missing_ok=True);d.close()
