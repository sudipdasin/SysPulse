# SPDX-License-Identifier: GPL-3.0-or-later
# Run in a disposable Xvfb, as an ordinary user, from a private fixture directory.
import os,subprocess,sys,time
from pathlib import Path
from Xlib import X,display,XK
from Xlib.ext import xtest
from PIL import Image
D=display.Display(); root=D.screen().root; out=Path(sys.argv[2]);out.mkdir(exist_ok=True)
p=subprocess.Popen([sys.argv[1],'--scale=100'],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
try:
 w=None
 for _ in range(120):
  for q in root.query_tree().children:
   if (q.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r160+preview1'):w=q;break
  if w:break
  time.sleep(.1)
 assert w,'exact version window unavailable';w.configure(width=1366,height=760);D.sync();time.sleep(1)
 def snap(n):
  g=w.get_geometry();im=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);Image.frombytes('RGB',(g.width,g.height),im.data,'raw','BGRX').save(out/(n+'.png'))
 def click(x,y):
  t=root.translate_coords(w,0,0);xtest.fake_input(D,X.MotionNotify,x=t.x+x,y=t.y+y);xtest.fake_input(D,X.ButtonPress,1);xtest.fake_input(D,X.ButtonRelease,1);D.sync();time.sleep(.35);xtest.fake_input(D,X.MotionNotify,x=0,y=0);D.sync();time.sleep(.35)
 def nav(i):click(25,83+i*39+20*(i>=4)+20*(i>=8)+15)
 snap('01-overview');nav(1);snap('02-performance');nav(2);snap('03-task-manager');nav(0)
 side=228; width=1366-side; bw=(width-110)//4; action=(width-108)//4
 click(side+40+bw//2,122);time.sleep(2);snap('03c-after-start')
 # Actual overview default action must complete without a network consent dialog.
 before=set(Path.cwd().glob('SysPulse-health-*.txt'))
 for _ in range(8):
  click(side+54+2*action+action//2,355)
  rs=set(Path.cwd().glob('SysPulse-health-*.txt'))-before
  if any('HYBRID INTELLIGENCE' in r.read_text() and 'Online providers: not contacted.' in r.read_text() and 'FULL LOCAL REPORT' in r.read_text() for r in rs):break
  time.sleep(.5)
 else:
  snap('04-failure');raise AssertionError('default offline diagnosis did not export a complete report')
 snap('04-hybrid-diagnosis');print('PASS: overview Analyze health produces native hybrid report without online consent',flush=True)
 click(side+40+bw+10+bw//2,122);snap('05-online-consent')
 # A consent prompt must be separately cancellable. No online call authorized.
 click(side+325,760-24);snap('06-online-cancelled')
 assert p.poll() is None
 print('PASS: separate optional online review opened and cancelled',flush=True)
finally:
 p.terminate()
 try:p.wait(timeout=5)
 except subprocess.TimeoutExpired:p.kill();p.wait()
 D.close()
