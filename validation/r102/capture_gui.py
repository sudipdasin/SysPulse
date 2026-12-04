# SPDX-License-Identifier: GPL-3.0-or-later
import sys, subprocess, time
from pathlib import Path
from Xlib import X, display, protocol
from PIL import Image
out=Path(sys.argv[2]); d=display.Display(); root=d.screen().root; app=subprocess.Popen([sys.argv[1]]); w=None
try:
    for _ in range(100):
        for ch in root.query_tree().children:
            if (ch.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r102+preview1'): w=ch; break
        if w: break
        time.sleep(.05)
    assert w is not None
    w.configure(width=1400,height=850);d.sync();time.sleep(1.5)
    def snap(name):
        g=w.get_geometry(); im=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff); i=Image.frombytes('RGB',(g.width,g.height),im.data,'raw','BGRX');i.save(out/(name+'.png'));return i
    for idx,name in [(0,'overview'),(1,'performance'),(2,'task-manager'),(4,'startup')]:
        y=83+idx*43+(20 if idx>=4 else 0)+18
        w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=100,root_y=y,event_x=100,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync()
        for j in range(60):
            time.sleep(.10); im=snap(name); rgb=im.getpixel((210,y))
            if all(abs(a-b)<4 for a,b in zip(rgb,(251,233,237))):break
        else:raise RuntimeError((name,rgb))
        print(name,im.size,'active selection verified',flush=True)
    assert app.poll() is None
finally:
    app.terminate();app.wait(timeout=10);d.close()
