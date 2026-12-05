// SPDX-License-Identifier: GPL-3.0-or-later
// Read-only synthetic qualification. Boundary mode never submits admitted evidence.
import {pathToFileURL} from 'node:url';
import {ADVISOR_MODEL,admittedPanel,relevantAdvisory,validVersionId} from './worker.mjs';
const approvedConfigs=new WeakSet();
export const ORIGIN='https://syspulse-ai-intelligence-r88.sudipdasin.workers.dev';
const states=()=>['hold','not-flagged','not-flagged','flagged','not-flagged','unknown','not-flagged'];
const evidence=votes=>({consent:true,states:states(),votes});
export function fixture(name){switch(name){
 case 'zero':return evidence([null,null,null,null,null]);
 case 'single':return evidence([[0,3,5],null,null,null,null]);
 case 'panel':return evidence([[0,3],[0,3],[0,3],null,null]);
 case 'advisory':return {consent:true,states:states()};
 default:throw Error('unknown fixture');
}}
const exact=(x,keys)=>x!==null&&typeof x==='object'&&!Array.isArray(x)&&Object.keys(x).length===keys.length&&keys.every(k=>Object.hasOwn(x,k));
const error=(r,status,name)=>r.status===status&&exact(r.value,['error'])&&r.value.error===name;
export function config(argv,env,now=new Date()){
 const [mode='public',operation='boundary',scenario,...extra]=argv;
 const origin=env.SYSPULSE_TEST_ORIGIN||ORIGIN;
 const token=env.SYSPULSE_OWNER_TEST_TOKEN||'';
 const version=env.SYSPULSE_VERIFIED_WORKER_VERSION;
 if(!validVersionId(version))throw Error('provider-verified version ID required');
 if(origin!==ORIGIN||!['qualification','public'].includes(mode)||extra.length||!['boundary','inference','quota-fixture'].includes(operation))throw Error('invalid configuration');
 if(mode==='qualification'&&!/^[\x21-\x7e]{32,128}$/.test(token))throw Error('qualification token required');
 if(operation==='boundary'&&scenario!==undefined)throw Error('unexpected scenario');
 if(operation==='quota-fixture'&&(mode!=='qualification'||scenario!==undefined||env.SYSPULSE_CONFIRM_QUOTA_FIXTURE!=='yes'))throw Error('quota fixture not authorized');
 if(operation==='inference'&&(!['zero','single','panel','advisory','invalid-panel'].includes(scenario)||env.SYSPULSE_CONFIRM_INFERENCE!=='one-reservation'||env.SYSPULSE_QUOTA_DAY!==now.toISOString().slice(0,10)))throw Error('inference not authorized for current UTC day');
 const c=Object.freeze({origin,version,token:mode==='qualification'?token:'',mode,operation,scenario,...(operation==='inference'?{day:env.SYSPULSE_QUOTA_DAY}:{})});approvedConfigs.add(c);return c;
}
export async function boundedJson(r,limit=4096){
 if(!r.headers.get('content-type')?.split(';')[0].trim().toLowerCase().match(/^application\/json$/))throw Error('non-json response');
 const reader=r.body?.getReader();if(!reader)throw Error('missing response');const chunks=[];let n=0;
 try{for(;;){const {done,value}=await reader.read();if(done)break;n+=value.byteLength;if(n>limit){await reader.cancel();throw Error('oversize response');}chunks.push(value);}}finally{reader.releaseLock();}
 const bytes=new Uint8Array(n);let offset=0;for(const c of chunks){bytes.set(c,offset);offset+=c.length;}return JSON.parse(new TextDecoder('utf-8',{fatal:true}).decode(bytes));
}
export async function run(c,{fetcher=fetch,emit=()=>{}}={}){
 // Recheck origin even when called through the exported API. No redirects or forwarded client headers.
 if(!approvedConfigs.has(c)||c.origin!==ORIGIN||!['public','qualification'].includes(c.mode))throw Error('invalid configuration');
 approvedConfigs.delete(c); // Every approved configuration admits at most one run.
 let calls=0,attempts=0;const results=[];
 const check=(name,ok)=>{const item={name,pass:!!ok};results.push(item);emit(item);if(!ok)throw Error(name);};
 async function call(path,body,auth=true){const headers={Accept:'application/json','X-SysPulse-Expected-Version':c.version};if(body!==undefined)headers['Content-Type']='application/json';if(auth&&c.mode==='qualification')headers.Authorization='Bearer '+c.token;
  calls++;const r=await fetcher(c.origin+path,{method:body===undefined?'GET':'POST',headers,body:body===undefined?undefined:JSON.stringify(body),redirect:'error',cache:'no-store',signal:AbortSignal.timeout(35000)});if(r.status>=300&&r.status<400)throw Error('redirect response');if(r.headers.get('X-SysPulse-Worker-Version')!==c.version)throw Error('runtime version mismatch');return {status:r.status,value:await boundedJson(r)};}
 const health=await call('/health',undefined,false);check('health',health.status===200&&exact(health.value,['service','protocol','mode'])&&health.value.service==='SysPulse'&&health.value.protocol===1&&health.value.mode===c.mode);
 if(c.operation==='boundary'){
  if(c.mode==='qualification')check('owner-only',error(await call('/api/synthesize',{...fixture('panel'),raw:'synthetic-invalid'},false),401,'unauthorized'));
  else check('quota fixture disabled',error(await call('/api/qualify-quota',{},false),404,'route'));
  const f=fixture('panel');
  check('raw evidence rejected',error(await call('/api/synthesize',{...f,raw:'synthetic-invalid'}),400,'invalid-evidence'));
  check('zero evidence rejected',error(await call('/api/synthesize',{consent:true,states:Array(7).fill('unknown'),votes:Array(5).fill(null)}),422,'insufficient-evidence'));
  check('irrelevant single vote rejected',error(await call('/api/synthesize',{...f,votes:[[3],null,null,null,null]}),422,'insufficient-evidence'));
  check('duplicate evidence rejected',error(await call('/api/synthesize',{...f,votes:[[0,0,3],null,null,null,null]}),400,'invalid-evidence'));
  check('out-of-range evidence rejected',error(await call('/api/synthesize',{...f,votes:[[0,3,7],null,null,null,null]}),400,'invalid-evidence'));
  check('synthesis consent rejected',error(await call('/api/synthesize',{...f,consent:false}),400,'invalid-evidence'));
  check('advisory consent rejected',error(await call('/api/advisory',{consent:false,states:states()}),400,'invalid-evidence'));
 }else if(c.operation==='quota-fixture'){
  const q=await call('/api/qualify-quota',{});check('isolated quota fixture',q.status===200&&exact(q.value,['pass','globalAccepted','perClientAccepted','overflowRejected'])&&q.value.pass===true&&q.value.globalAccepted===10&&q.value.perClientAccepted===2&&q.value.overflowRejected===true);
 }else if(c.operation==='inference'){
  if(c.day!==new Date().toISOString().slice(0,10))throw Error('UTC day changed');
  // The older R97 deployment admits some irrelevant multi-vote panels. Only run this
  // negative probe under the same one-reservation budget as an inference attempt.
  if(c.scenario==='invalid-panel'){const f=fixture('panel');attempts++;check('irrelevant multi-vote rejected',error(await call('/api/synthesize',{...f,votes:[[0,3],[0,1,3],null,null,null]}),422,'insufficient-evidence'));return {status:'PASS',operation:c.operation,scenario:c.scenario,calls,attempts,results};}
  const f=fixture(c.scenario),advisory=c.scenario==='advisory';
  if(!advisory&&!admittedPanel(f))throw Error('local fixture rejected');
  attempts++;const r=await call(advisory?'/api/advisory':'/api/synthesize',f);
  if(error(r,429,'quota-limit')||error(r,429,'provider-quota'))return {status:'BLOCKED',reason:r.value.error,calls,attempts,results};
  const valid=advisory?exact(r.value,['model','checks','advisoryOnly'])&&r.value.model===ADVISOR_MODEL&&relevantAdvisory(f,{checks:r.value.checks}):exact(r.value,['checks','successfulTiers','advisoryOnly'])&&r.value.successfulTiers===f.votes.filter(v=>v!==null).length&&JSON.stringify(r.value.checks)==='[0,3]';
  check('live typed inference',r.status===200&&valid&&r.value.advisoryOnly===true);
 }else throw Error('invalid operation');
 return {status:'PASS',operation:c.operation,scenario:c.scenario??null,calls,attempts,results};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
 try{const c=config(process.argv.slice(2),process.env);const r=await run(c,{emit:x=>console.log(JSON.stringify(x))});console.log(JSON.stringify(r));if(r.status!=='PASS')process.exitCode=3;}
 catch{console.log(JSON.stringify({status:'FAIL',reason:'configuration, transport or contract failure; no retry'}));process.exitCode=1;}
}
