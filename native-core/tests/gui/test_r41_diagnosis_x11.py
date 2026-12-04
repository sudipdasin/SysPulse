# SPDX-License-Identifier: GPL-3.0-or-later
# Disposable Xvfb, ordinary account. No browser launch or mutation confirmed.
import os, subprocess, time, sys
from pathlib import Path
from Xlib import X,XK,display,protocol
from PIL import Image
assert os.getuid()!=0 and Path.home().name.startswith('sp41home')
app_path=sys.argv[1];out=Path(sys.argv[2]);out.mkdir(exist_ok=True);d=display.Display();root=d.screen().root
app=subprocess.Popen([app_path]);w=None
try:
    for _ in range(150):
        for ch in root.query_tree().children:
            if (ch.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r41+preview1'):w=ch;break
        if w:break
        time.sleep(.05)
    assert w;time.sleep(1)
    def snap(name):
        g=w.get_geometry();im=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);i=Image.frombytes('RGB',(g.width,g.height),im.data,'raw','BGRX');i.save(out/(name+'.png'));return i
    def click(x,y):
        w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x+30,root_y=y+30,event_x=x,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(.45)
    def key(name,state=0):
        w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=state,detail=d.keysym_to_keycode(XK.string_to_keysym(name)),same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(.3)
    def run(size,sidebar,prefix):
        if w.get_geometry().width!=size[0]:w.configure(width=size[0],height=size[1]);d.sync();time.sleep(.65)
        click(25 if sidebar==52 else 100,83+9*43+40+18);time.sleep(.8)
        width=size[0]-sidebar;bw=(width-110)//4
        click(sidebar+40+bw+10+20,122)
        # Collect can take several seconds if session or journal commands stall.
        # Wait for report and export enabled by checking exact saved private report.
        before=set(Path.home().glob('SysPulse-health-*.txt'))
        for _ in range(35):
            click(sidebar+38+(width-108)//4+8+15,355)
            saved=set(Path.home().glob('SysPulse-health-*.txt'))-before
            if saved and any('SysPulse intelligent diagnosis' in p.read_text() and 'Coverage limits' in p.read_text() for p in saved):break
            time.sleep(.5)
        else:raise AssertionError('no completed private diagnosis export')
        reports=[p for p in saved if 'SysPulse intelligent diagnosis' in p.read_text()];assert reports and all(p.stat().st_mode&0o777==0o600 for p in reports)
        snap(prefix+'-diagnosis');key('Page_Down');snap(prefix+'-diagnosis-page2');key('Page_Up')
        click(sidebar+40+2*(bw+10)+20,122);im=snap(prefix+'-research-review');assert im.getpixel((sidebar+250,size[1]-24))==(200,16,46)
        click(sidebar+325,size[1]-24);im=snap(prefix+'-research-cancel');assert im.getpixel((sidebar+250,size[1]-24))!=(200,16,46)
        click(sidebar+40+3*(bw+10)+20,122);time.sleep(2);snap(prefix+'-pointer-review-unknown');assert app.poll() is None
        # No live XFCE settings daemon in this fixture, so no setting transaction is authorized.
        key('Escape')
    run((1366,760),228,'normal');run((700,620),52,'compact')
    key('q');assert app.wait(timeout=5)==0
    print('PASS: normal and compact diagnosis, exact private report export, page navigation, web review/cancel and pointer review without live XFCE settings')
finally:
    if app.poll() is None:app.terminate();app.wait(timeout=5)
    d.close()
