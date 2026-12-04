#!/usr/bin/env python3
"""Isolated Xvfb acceptance test; must run in a disposable account home."""
import os,sys,time,subprocess,math,stat
from pathlib import Path
from Xlib import X,XK,display,protocol,Xatom
from PIL import Image
binary,out=sys.argv[1],Path(sys.argv[2]); home=Path.home();pref=home/'.syspulse-native-scale';appearance=home/'.syspulse-native-appearance'
assert os.getuid()!=0 and home.name.startswith('sp28home') and not pref.exists()
d=display.Display();root=d.screen().root;app=None;w=None

def wait_for(fn,desc):
 for _ in range(100):
  if fn():return
  if app and app.poll() is not None:raise RuntimeError(f'app exited {app.returncode}')
  time.sleep(.08)
 raise AssertionError(desc)
def geom():
 g=w.get_geometry();return g.width,g.height
def shot():
 g=w.get_geometry();im=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);return Image.frombytes('RGB',(g.width,g.height),im.data,'raw','BGRX')
def snap(name):
 i=shot();i.save(out/(name+'.png'));return i
def dpi(n):
 root.change_property(d.intern_atom('RESOURCE_MANAGER'),Xatom.STRING,8,f'Xft.dpi: {n}\n'.encode());d.sync()
def start(size,args=()):
 global app,w
 w=None;app=subprocess.Popen([binary,*args],env={**os.environ,'LC_ALL':'C.UTF-8','XMODIFIERS':'@im=none'})
 def find():
  global w
  w=next((c for c in root.query_tree().children if (c.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r28+preview1')),None);return w is not None
 wait_for(find,'window missing');w.set_input_focus(X.RevertToParent,X.CurrentTime);d.sync()
 wait_for(lambda:geom()==size,'unexpected window size: '+str(geom()))
 # crimson header stripe in full sidebar: wait for first actual rendered frame
 wait_for(lambda:shot().getpixel((math.ceil(238*size[0]/1366),2))==(200,16,46),'initial frame not rendered')
 time.sleep(.2)
def close():
 global app,w
 if app:app.terminate();app.wait(timeout=5);app=None;w=None;time.sleep(.1)
def keycode(kc,state=0,delay=.12):
 w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=state,detail=kc,same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(delay)
def key(k,state=0,delay=.12):
 kc=d.keysym_to_keycode(XK.string_to_keysym(k));assert kc,k;keycode(kc,state,delay)
def click(x,y,s=100):
 x,y=math.ceil(x*s/100),math.ceil(y*s/100)
 w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x+30,root_y=y+30,event_x=x,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(.25)
def text(s):
 for c in s:
  if ord(c)<128:key({'/':'slash','-':'minus','.':'period'}.get(c,c),delay=.015)
  else:
   assert c in ("é","\u0301");keycode(free if c=="é" else combining,delay=.05)
 time.sleep(.2)
try:
 appearance.write_text('SPUI111\n');appearance.chmod(0o600)
 dpi(96);start((1366,760));key('comma',X.ControlMask);snap('auto-100')
 dpi(144);wait_for(lambda:geom()==(2049,1140),'live DPI resize failed');time.sleep(.4);snap('auto-live-150');print('PASS live global Xft.dpi 96 -> 144 without restart',flush=True)
 # cycle Auto -> 100 -> 125, save, and prove changed desktop DPI does not override
 click(228+56+521+30,297,150);wait_for(lambda:geom()==(1366,760),'manual 100 failed');time.sleep(.4)
 click(228+56+521+30,297);wait_for(lambda:geom()==(1708,950),'manual 125 failed');time.sleep(.3)
 assert pref.read_text()=='SPUS1:125\n' and stat.S_IMODE(pref.stat().st_mode)==0o600
 assert appearance.read_text()=='SPUI111\n';snap('manual-125');dpi(192);time.sleep(.8);assert geom()==(1708,950)
 close();start((1708,950));key('comma',X.ControlMask);snap('persisted-125');print('PASS manual 125 persists across restart, ignores desktop DPI, retains appearance bytes, private 0600',flush=True)
 close();start((1366,760),('--scale=100',));assert pref.read_text()=='SPUS1:125\n';print('PASS CLI temporary scale override does not rewrite persistent preference',flush=True)
 # Actual Unicode file path entry and reversible byte-exact review. Choose accented e, use
 # existing keycode or temporarily assign a free keycode to Latin-1 e-acute before relaunch.
 close();mapping=d.get_keyboard_mapping(8,248);free=next(i+8 for i,row in enumerate(mapping) if not any(row));d.change_keyboard_mapping(free,[(0xe9,)]);combining=next(i+8 for i,row in enumerate(mapping) if not any(row) and i+8!=free);d.change_keyboard_mapping(combining,[(0x01000301,)]);d.sync()
 try:
  start((1366,760),('--scale=100',));source=home/'cafe\u0301.txt';dest=home/'café-copy.txt';assert not source.exists() and not dest.exists();source.write_text('isolated Unicode verification\n')
  key('F9');click(228+70,278);text('wrong');key('a',X.ControlMask);im=snap('selection-highlight');assert any(p[2]>130 and p[0]<80 and p[1]>60 for p in im.crop((274,262,500,293)).getdata()),'selection highlight missing';text(str(source)+'x');key('Left');key('Delete');key('End');text('e\u0301');key('BackSpace');key('Escape');snap('unicode-source');click(228+70,348);text(str(dest)+'é');key('BackSpace');key('Return');snap('unicode-fields');click(228+90,395);im=snap('unicode-exact-review');assert im.getpixel((228+250,760-24))==(200,16,46),'review did not recognize Unicode source path'
  key('Return');snap('unicode-cancel');assert not dest.exists() and source.read_text()=='isolated Unicode verification\n';source.unlink();print('PASS selection replacement, middle Delete, composed grapheme backspace, exact file review and default Cancel; no copy',flush=True)
 finally:
  close();d.change_keyboard_mapping(free,[mapping[free-8]]);d.change_keyboard_mapping(combining,[mapping[combining-8]]);d.sync()
 # Unsafe preference path must not be overwritten or followed.
 pref.unlink();target=home/'untouched';target.write_text('do not change');pref.symlink_to(target);dpi(96);start((1366,760));key('comma',X.ControlMask);click(228+56+521+30,297);time.sleep(.3);assert target.read_text()=='do not change' and pref.is_symlink();close();pref.unlink();target.unlink();print('PASS symlink preference fails closed, target unchanged',flush=True)
finally:close();d.close()
