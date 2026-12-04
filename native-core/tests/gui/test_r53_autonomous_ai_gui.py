# SPDX-License-Identifier: GPL-3.0-or-later
# Ordinary-account X11 + loopback fixture, not model-quality or Mint qualification.
import os,sys,json,time,subprocess,threading
from pathlib import Path
from http.server import HTTPServer,BaseHTTPRequestHandler
from Xlib import X,display,protocol
from PIL import Image
assert os.getuid()!=0 and Path.home().name.startswith('sp53home')
requests=[]
class Fixture(BaseHTTPRequestHandler):
    def do_POST(self):
        raw=self.rfile.read(int(self.headers['Content-Length']));req=json.loads(raw);requests.append(req)
        assert self.path=='/api/generate' and req['model']=='fixture-local' and req['format']=='json' and req['stream'] is False
        reply=json.dumps({'done':True,'response':json.dumps({'observations':['Fixture observation only.'],'hypotheses':['Hardware or software remains possible.'],'missing_evidence':['Real device evidence.'],'read_only_tests':['Compare input devices.']})}).encode()
        self.send_response(200);self.send_header('Content-Length',str(len(reply)));self.end_headers();self.wfile.write(reply)
    def log_message(self,*args):pass
server=HTTPServer(('127.0.0.1',11434),Fixture);thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
out=Path(sys.argv[2]);out.mkdir(exist_ok=True);d=display.Display();root=d.screen().root
app=subprocess.Popen([sys.argv[1]],env={**os.environ,'SYSPULSE_LOCAL_AI_MODEL':'fixture-local'});w=None
try:
    for _ in range(150):
        for ch in root.query_tree().children:
            if (ch.get_wm_name() or '').startswith('SysPulse 3.0.0~native.r53+preview1'):w=ch;break
        if w:break
        time.sleep(.05)
    assert w;w.configure(width=1366,height=760);d.sync();time.sleep(1)
    def snap(name):
        g=w.get_geometry();im=w.get_image(0,0,g.width,g.height,X.ZPixmap,0xffffffff);image=Image.frombytes('RGB',(g.width,g.height),im.data,'raw','BGRX');image.save(out/(name+'.png'));return image
    def click(x,y):
        w.send_event(protocol.event.ButtonPress(time=X.CurrentTime,root=root,window=w,child=X.NONE,root_x=x+30,root_y=y+30,event_x=x,event_y=y,state=0,detail=1,same_screen=1),event_mask=X.ButtonPressMask);d.sync();time.sleep(.4)
    width=1138;sidebar=228;bw=(width-110)//4
    click(100,83+9*43+40+18);click(sidebar+40+bw+10+20,122)
    def export_matching(needle):
        before=set(Path.cwd().glob('SysPulse-health-*.txt'))
        for _ in range(25):
            click(sidebar+38+(width-108)//4+8+15,355)
            saved=set(Path.cwd().glob('SysPulse-health-*.txt'))-before
            for p in saved:
                if needle in p.read_text():return p.read_text()
            time.sleep(.5)
        raise AssertionError('Expected report not exported: '+needle)
    report=export_matching('SysPulse intelligent diagnosis');assert 'WHOLE-SYSTEM TRIAGE' in report and 'XFCE keyboard accessibility' in report and 'Autonomous audio-service recovery' in report and 'systemd-resolved.service' in report and 'autonomous-repair-all' in report;snap('diagnosis')
    ai=sidebar+width-338+35;click(ai,169);snap('ai-exact-preview');assert not requests
    click(ai,169);im=snap('ai-send-review');assert im.getpixel((sidebar+250,736))==(200,16,46)
    click(sidebar+325,736);assert not requests;snap('ai-cancelled')
    click(ai,169);assert not requests;click(ai,169);assert snap('ai-review-again').getpixel((sidebar+250,736))==(200,16,46)
    click(sidebar+250,736)
    report=export_matching('UNVERIFIED AI ADVICE');assert 'Fixture observation only' in report and 'no AI text is executable' in report and len(requests)==1 and 'WHOLE-SYSTEM TRIAGE' in requests[0]['prompt']
    snap('ai-structured-result');assert app.poll() is None
    print('PASS: diagnosis, exact preview, cancel/no request, explicit approved single request, structured report and repair handoff; no repair performed')
finally:
    if app.poll() is None:app.terminate();app.wait(timeout=8)
    d.close();server.shutdown();thread.join();server.server_close()
