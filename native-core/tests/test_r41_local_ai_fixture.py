# SPDX-License-Identifier: GPL-3.0-or-later
# Run only in a disposable environment with unused loopback port 11434.
import json, os, subprocess, sys, threading
from http.server import BaseHTTPRequestHandler, HTTPServer
assert os.getuid()==0 and sys.argv[1]=='--disposable-test'
requests=[]
class Fixture(BaseHTTPRequestHandler):
    def do_POST(self):
        assert self.path=='/api/generate'
        assert self.headers['Content-Type']=='application/json'
        body=self.rfile.read(int(self.headers['Content-Length']));data=json.loads(body)
        requests.append(body.decode());assert data['model']=='fixture-local' and data['stream'] is False and data['keep_alive']==0 and 'SysPulse intelligent diagnosis' in data['prompt']
        reply=json.dumps({'response':json.dumps({'observations':['Fixture advice: compare the physical mouse and the touchpad.'],'hypotheses':['Hardware or software'],'missing_evidence':['Physical test'],'read_only_tests':['Compare devices']}),'done':True}).encode();self.send_response(200);self.send_header('Content-Type','application/json');self.send_header('Content-Length',str(len(reply)));self.end_headers();self.wfile.write(reply)
    def log_message(self,*args):pass
with HTTPServer(('127.0.0.1',11434),Fixture) as server:
    thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
    def run(consent):return subprocess.run(['runuser','-u',sys.argv[2],'--',sys.argv[3],'--ai-pointer-advice','fixture-local'],input=consent,text=True,capture_output=True,timeout=90)
    cancelled=run('NO\n');assert cancelled.returncode==1 and not requests
    accepted=run('SEND LOCAL\n');assert accepted.returncode==0,accepted.stdout+accepted.stderr;assert len(requests)==1 and requests[0] in accepted.stdout and 'UNVERIFIED AI ADVICE' in accepted.stdout and 'Fixture advice' in accepted.stdout
    server.shutdown();thread.join()
print('PASS: consent refusal made no request; approved exact preview matched transmitted JSON; fixture response remained unverified text')
