# SPDX-License-Identifier: GPL-3.0-or-later
# Real ordinary-user GUI regression: no installed package or network fixture needed.
import os, subprocess, time
from pathlib import Path
from Xlib import X, XK, display, protocol
from PIL import Image, ImageChops
home=Path.home()
assert os.getuid()!=0 and home.parent==Path('/tmp') and home.name.startswith('sp-guiverify-') and not any(home.iterdir())
flag=home/'.syspulse-native-auto-update'
d=display.Display(); root=d.screen().root; app=None; w=None

def start():
    global app,w
    app=subprocess.Popen([os.environ['APP']]); w=None
    for _ in range(100):
        for child in root.query_tree().children:
            if (child.get_wm_name() or '').startswith('SysPulse Native - Linux Administration'):
                w=child;break
        if w:break
        time.sleep(.05)
    assert w;time.sleep(.5)
def stop():
    global app,w
    app.terminate();app.wait(timeout=5);app=None;w=None;time.sleep(.1)
def click(x,y,delay=.25):
    w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x+30,root_y=y+30,event_x=x,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(delay)
def snap(name=None):
    g=w.get_geometry();im=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);img=Image.frombytes('RGB',(g.width,g.height),im.data,'raw','BGRX')
    if name:img.save(home/(name+'.png'))
    return img
def nav(i):
    y=83+i*43+(20 if i>=4 else 0)+(20 if i>=8 else 0);click(100,y+18,.6)
    rgb=snap().getpixel((210,y+18));assert all(abs(a-b)<4 for a,b in zip(rgb,(251,233,237))),(i,rgb)
def toggle():
    click(w.get_geometry().width-150,170)
try:
    start();time.sleep(1.5);snap('overview');nav(1);snap('performance');nav(2);snap('task-manager');nav(9);snap('reports-default-off');assert not flag.exists()
    toggle();assert flag.read_bytes()==b'SPAUTO1\n' and flag.stat().st_mode&0o777==0o600;snap('reports-enabled');stop()
    start();nav(9);before=snap('reports-persisted');assert flag.exists();nav(1)
    # On an uninstalled source build, discovery returns a safe refusal without contacting a feed.
    time.sleep(11);nav(9);after=snap('reports-automatic-result');assert ImageChops.difference(before.crop((266,402,1100,430)),after.crop((266,402,1100,430))).getbbox(), 'automatic result did not render'
    toggle();assert not flag.exists();snap('reports-disabled');nav(5);snap('services');nav(9)
    # Manual discovery is still available after opting out.
    click(228+270,395,1);snap('reports-manual');assert app.poll() is None and not flag.exists()
    print('PASS: ordinary-account opt-in, persisted restart, automatic result, navigation, opt-out and manual check')
finally:
    if app is not None:stop()
    d.close()
