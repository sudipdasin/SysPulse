# SPDX-License-Identifier: GPL-3.0-or-later
import os,subprocess,time,sys
from pathlib import Path
from Xlib import X,XK,display,protocol
from PIL import Image
assert os.getuid()!=0 and Path.home().name.startswith('sp41home')
d=display.Display();root=d.screen().root;app=subprocess.Popen([sys.argv[1],'--pointer-test'],stdout=subprocess.PIPE,text=True);w=None
try:
    for _ in range(100):
        for ch in root.query_tree().children:
            if (ch.get_wm_name() or '').startswith('SysPulse pointer test'):w=ch;break
        if w:break
        time.sleep(.05)
    assert w;time.sleep(.3)
    def button(kind,t,state):
        cls=protocol.event.ButtonPress if kind else protocol.event.ButtonRelease
        w.send_event(cls(time=t,root=root,window=w,child=X.NONE,root_x=90,root_y=310,event_x=60,event_y=280,state=state,detail=1,same_screen=1),event_mask=X.ButtonPressMask if kind else X.ButtonReleaseMask)
    button(True,100,0);w.send_event(protocol.event.MotionNotify(time=400,root=root,window=w,child=X.NONE,root_x=190,root_y=320,event_x=160,event_y=290,state=X.Button1Mask,detail=0,same_screen=1),event_mask=X.PointerMotionMask);button(False,3100,X.Button1Mask);button(True,3150,0);button(False,3210,X.Button1Mask);d.sync();time.sleep(.6)
    g=w.get_geometry();im=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);Image.frombytes('RGB',(g.width,g.height),im.data,'raw','BGRX').save(sys.argv[2]);
    w.send_event(protocol.event.KeyPress(time=3300,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=0,detail=d.keysym_to_keycode(XK.string_to_keysym('Escape')),same_screen=1),event_mask=X.KeyPressMask);d.sync();report=app.communicate(timeout=5)[0];assert app.returncode==0;assert 'Presses 2, releases 2' in report and 'Rapid press after release (<80ms): 1' in report and 'held drag motion events 1' in report and '3000 ms' in report,report
    print(report);print('PASS: delivered synthetic X11 event pairs and 3-second hold, no raw input capture')
finally:
    if app.poll() is None:app.terminate();app.wait(timeout=5)
    d.close()
