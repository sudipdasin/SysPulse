#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Run against the extracted preview in an ordinary disposable Xvfb account."""
import os,sys,time,subprocess
from pathlib import Path
from Xlib import X,XK,display,protocol
from PIL import Image
assert os.getuid()!=0 and Path.home().name.startswith('sp31home')
binary,out=sys.argv[1],Path(sys.argv[2]);out.mkdir(parents=True,exist_ok=True)
d=display.Display();root=d.screen().root;app=subprocess.Popen([binary,'--scale=100']);w=None;exported=set()
def wait(f):
    for _ in range(100):
        if f(): return
        assert app.poll() is None
        time.sleep(.05)
    raise AssertionError('window or first frame unavailable')
def find():
    global w
    w=next((c for c in root.query_tree().children if (c.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r36+preview1')),None)
    return w is not None
def image():
    g=w.get_geometry();return Image.frombytes('RGB',(g.width,g.height),w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff).data,'raw','BGRX')
def snap(n):
    i=image();i.save(out/(n+'.png'));return i
def key(name):
    w.send_event(protocol.event.KeyPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=1,root_y=1,event_x=1,event_y=1,state=0,detail=d.keysym_to_keycode(XK.string_to_keysym(name)),same_screen=1),event_mask=X.KeyPressMask);d.sync();time.sleep(.3)
def click(x,y,button=1):
    w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x,root_y=y,event_x=x,event_y=y,state=0,detail=button,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(.35)
def crop(i):
    off=228 if i.width>=1100 else 52
    return i.crop((off+30,423,i.width-30,540)).tobytes()
try:
    wait(find);w.set_input_focus(X.RevertToParent,X.CurrentTime);d.sync();wait(lambda:image().getpixel((238,2))==(200,16,46));click(100,83+9*43+40+18)
    first=crop(snap('report-first'));key('Page_Down');second=crop(snap('report-second'));assert first!=second,'page did not change';key('Page_Up');assert crop(image())==first,'page up did not restore first page'
    seen={first};last=first
    for n in range(1,30):
        key('Page_Down');current=crop(snap('report-page-%02d'%n))
        if current==last:break
        assert current not in seen,'page repeated before end';seen.add(current);last=current
    else:raise AssertionError('page end not reached')
    assert len(seen)>=4
    # Save the exact underlying report: pagination is presentation only.
    before=set(Path.home().glob('SysPulse-health-*.txt'));width=w.get_geometry().width-228;mw=(width-100)//3;click(228+46+mw+10,360);exported=set(Path.home().glob('SysPulse-health-*.txt'))-before;assert len(exported)==1
    path=next(iter(exported));text=path.read_text();assert path.stat().st_mode&0o777==0o600
    for label in ('Kernel taint:','Transparent huge pages:','Multi-gen LRU:','Root inode','No kernel settings or process state changed.','CPU thermal evidence','Readable channels:','Resource contention and compression','Stall averages: 10 / 60 / 300 seconds.','Memory full:','I/O full:','Current cgroup v2','Group memory max:','Visible hierarchy memory max:','Visible hierarchy memory high:','No swap, cgroup or kernel settings changed.','Storage queue evidence','Network interface counters','No scheduler or read-ahead settings changed.'):
        assert label in text,label
    assert "Zram statistics:" in text or "Zram readable devices:" in text
    assert "CPU full:" not in text
    assert "/sys/fs/cgroup/" not in text
    (out/"exported-report.txt").write_text(text)
    # Compact geometry: refresh, browse to final page, and test scroll-up and return.
    w.configure(width=700,height=620);d.sync();time.sleep(.6);click(52+48,360);compactfirst=crop(snap('compact-report-first'));seen2={compactfirst};last=compactfirst
    for n in range(1,40):
        key('Page_Down');current=crop(snap('compact-page-%02d'%n))
        if current==last:break
        assert current not in seen2;seen2.add(current);last=current
    else:raise AssertionError('compact page end not reached')
    assert len(seen2)>=len(seen),'compact report lost pages';click(250,470,4);assert crop(image())!=last;click(250,470,5);assert crop(image())==last
    print(f'PASS normal {len(seen)} pages, compact {len(seen2)} pages; keyboard and wheel paging; exact private report export; no maintenance mutation')
finally:
    for path in exported:path.unlink(missing_ok=True)
    app.terminate();app.wait(timeout=5);d.close()
