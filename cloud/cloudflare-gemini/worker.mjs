// SPDX-License-Identifier: GPL-3.0-or-later
// Dedicated Cloudflare qualification gateway. All data is advisory-only.
const MODEL='gemini-3.5-flash-lite';
const LABELS=['storage integrity','capacity','failed services','package consistency','CPU and memory pressure','thermal evidence','graphics and drivers'];
const STATES=new Set(['flagged','hold','unknown','not-flagged']);
export const LIMITS=Object.freeze({global:10,client:2});
const response=(body,status=200)=>Response.json(body,{status,headers:{'Cache-Control':'no-store','X-Content-Type-Options':'nosniff'}});
const plain=x=>x!==null&&typeof x==='object'&&Object.getPrototypeOf(x)===Object.prototype;
const validIds=x=>Array.isArray(x)&&x.length<=7&&x.every(v=>Number.isInteger(v)&&v>=0&&v<7)&&new Set(x).size===x.length;
export function validate(x){return plain(x)&&Object.keys(x).sort().join(',')==='consent,states,votes'&&x.consent===true&&Array.isArray(x.states)&&x.states.length===7&&x.states.every(s=>STATES.has(s))&&Array.isArray(x.votes)&&x.votes.length===5&&x.votes.every(v=>v===null||validIds(v));}
function exact(x,keys){return plain(x)&&Object.keys(x).length===keys.length&&keys.every(k=>Object.hasOwn(x,k));}
function bitcount(n){let c=0;while(n){n&=n-1;c++;}return c;}
function ids(v){if(!Array.isArray(v)||v.length>7)return -1;let m=0;for(const i of v){if(!Number.isInteger(i)||i<0||i>6||m&(1<<i))return -1;m|=1<<i;}return m;}
function evidence(s){if(!Array.isArray(s)||s.length!==7)return null;let mandatory=0,unknown=0,clear=0;for(let i=0;i<7;i++){const b=1<<i;switch(s[i]){case 'hold':case 'flagged':mandatory|=b;break;case 'unknown':unknown|=b;break;case 'not-flagged':clear|=b;break;default:return null;}}return {mandatory,unknown,clear};}
function relevant(m,e){return m>=0&&(m&e.mandatory)===e.mandatory&&!(m&e.clear)&&bitcount(m&e.unknown)<=2;}
function panel(x){if(!exact(x,['consent','states','votes'])||x.consent!==true||!Array.isArray(x.votes)||x.votes.length!==5)return null;const e=evidence(x.states);if(!e)return null;const masks=[];for(const v of x.votes){if(v===null)continue;const m=ids(v);if(!relevant(m,e))return null;masks.push(m);}if(masks.length<2&&!e.mandatory)return null;return {e,masks};}
export function admittedPanel(x){return panel(x)!==null;}
export function relevantAdvisory(x,y){if(!exact(x,['consent','states'])||x.consent!==true||!exact(y,['checks']))return false;const e=evidence(x.states);return !!e&&relevant(ids(y.checks),e);}
export function accept(x,y){const p=panel(x);if(!p||!exact(y,['checks']))return null;const m=ids(y.checks);if(m<0)return null;const {e,masks}=p,n=masks.length;if(n<=1&&m!==e.mandatory)return null;const checks=[];for(let i=0;i<7;i++)if(e.mandatory&(1<<i))checks.push(i);for(const i of y.checks){const b=1<<i;if(!(e.unknown&b))continue;let k=0;for(const v of masks)if(v&b)k++;if(k>=2&&k*2>n)checks.push(i);}return {checks,successfulTiers:n,advisoryOnly:true};}

async function boundedText(message,limit){
 const reader=message.body?.getReader();if(!reader)throw Error('missing');
 const chunks=[];let size=0;try{for(;;){const {done,value}=await reader.read();if(done)break;size+=value.byteLength;if(size>limit){await reader.cancel();throw Error('oversize');}chunks.push(value);}}finally{reader.releaseLock();}
 const bytes=new Uint8Array(size);let offset=0;for(const c of chunks){bytes.set(c,offset);offset+=c.length;}return new TextDecoder('utf-8',{fatal:true}).decode(bytes);
}
const encoder=new TextEncoder();
async function sameSecret(a,b){
 if(typeof a!=='string'||typeof b!=='string'||a.length>256||b.length<32||b.length>128)return false;
 const [x,y]=await Promise.all([crypto.subtle.digest('SHA-256',encoder.encode(a)),crypto.subtle.digest('SHA-256',encoder.encode(b))]);let diff=0;const p=new Uint8Array(x),q=new Uint8Array(y);for(let i=0;i<p.length;i++)diff|=p[i]^q[i];return diff===0;
}
async function clientHash(ip,salt,day){const key=await crypto.subtle.importKey('raw',encoder.encode(salt),{name:'HMAC',hash:'SHA-256'},false,['sign']);return [...new Uint8Array(await crypto.subtle.sign('HMAC',key,encoder.encode(day+'\0'+ip)))].map(x=>x.toString(16).padStart(2,'0')).join('');}
// Stable singleton object. Transactions persist across restarts and deployments.
// No IP address, prompt, user evidence, or response is stored in quota state.
export class Quota {
 constructor(ctx){this.storage=ctx.storage;this.sql=ctx.storage.sql;this.sql.exec('CREATE TABLE IF NOT EXISTS quota (day TEXT NOT NULL, client TEXT NOT NULL, used INTEGER NOT NULL, PRIMARY KEY(day, client))');}
 async fetch(request){
  if(request.method!=='POST'||new URL(request.url).pathname!=='/reserve')return response({error:'route'},404);
  let input;try{input=JSON.parse(await boundedText(request,256));}catch{return response({error:'invalid'},400);}
  if(!plain(input)||Object.keys(input).sort().join(',')!=='client,day'||typeof input.day!=='string'||!/^\d{4}-\d{2}-\d{2}$/.test(input.day)||typeof input.client!=='string'||!/^[0-9a-f]{64}$/.test(input.client))return response({error:'invalid'},400);
  const day=new Date().toISOString().slice(0,10);if(day!==input.day)return response({error:'day-mismatch'},503);
  try{const allowed=this.storage.transactionSync(()=>{
   this.sql.exec('DELETE FROM quota WHERE day < ?',day);
   const read=(client)=>[...this.sql.exec('SELECT used FROM quota WHERE day=? AND client=?',day,client)][0]?.used??0;
   if(read('global')>=LIMITS.global||read(input.client)>=LIMITS.client)return false;
   const increment=client=>this.sql.exec('INSERT INTO quota(day,client,used) VALUES(?,?,1) ON CONFLICT(day,client) DO UPDATE SET used=used+1',day,client);
   increment('global');increment(input.client);return true;
  });return response({allowed},allowed?200:429);}catch{return response({error:'quota-unavailable'},503);}
 }
}
export async function reserve(request,env){
 if(!env.QUOTA||typeof env.QUOTA_SALT!=='string'||env.QUOTA_SALT.length<32)return 'unavailable';
 // Only Cloudflare's trusted direct ingress address. Never accept user-supplied X-Forwarded-For.
 const ip=request.headers.get('CF-Connecting-IP');if(!ip||ip.length>45||!/^[0-9a-fA-F:.]+$/.test(ip))return 'unavailable';
 const day=new Date().toISOString().slice(0,10);
 try{const client=await clientHash(ip,env.QUOTA_SALT,day);const stub=env.QUOTA.get(env.QUOTA.idFromName('syspulse-gemini-quota-v1'));const r=await stub.fetch('https://quota.internal/reserve',{method:'POST',body:JSON.stringify({day,client})});if(r.status===429)return 'limited';if(!r.ok)return 'unavailable';const j=await r.json();return j.allowed===true?'allowed':'unavailable';}catch{return 'unavailable';}
}
async function ownerAuthorized(request,env){const auth=request.headers.get('Authorization')??'';return auth.startsWith('Bearer ')&&await sameSecret(auth.slice(7),env.OWNER_TEST_TOKEN);}
// Owner-only live Durable Object exercise. Separate random fixture, no provider calls.
async function qualifyQuota(env){
 if(!env.QUOTA)return response({error:'quota-unavailable'},503);
 try{
  const stub=env.QUOTA.get(env.QUOTA.idFromName('qualification-'+crypto.randomUUID()));
  const day=new Date().toISOString().slice(0,10);
  const send=async i=>(await stub.fetch('https://quota.internal/reserve',{method:'POST',body:JSON.stringify({day,client:i.toString(16).padStart(64,'0')})})).status;
  const first=await Promise.all(Array.from({length:4},()=>send(1)));
  const rest=await Promise.all(Array.from({length:10},(_,i)=>send(i+2)));
  const final=await send(99);
  const valid=(a,n)=>a.filter(s=>s===200).length===n&&a.every(s=>s===200||s===429);
  const pass=valid(first,2)&&valid(rest,8)&&final===429;
  return response({pass,perClientAccepted:first.filter(s=>s===200).length,globalAccepted:[...first,...rest].filter(s=>s===200).length,overflowRejected:final===429},pass?200:503);
 }catch{return response({error:'quota-unavailable'},503);}
}
export async function handle(request,env,fetcher=fetch,reserver=reserve){
 const path=new URL(request.url).pathname;
 if(request.method==='GET'&&path==='/health')return response({service:'SysPulse',protocol:1,mode:env.SYSPULSE_MODE==='qualification'?'qualification':env.SYSPULSE_MODE==='public'?'public':'disabled'});
 if(path==='/api/qualify-quota'){if(env.SYSPULSE_MODE!=='qualification'||request.method!=='POST')return response({error:'route'},404);if(!await ownerAuthorized(request,env))return response({error:'unauthorized'},401);return qualifyQuota(env);}
 if(path!=='/api/synthesize')return response({error:'route'},404);
 if(request.method!=='POST')return response({error:'method'},405);
 // Qualification is owner-only. Public mode requires a separate reviewed deployment; default disabled.
 if(!['qualification','public'].includes(env.SYSPULSE_MODE)||typeof env.GEMINI_API_KEY!=='string'||!env.GEMINI_API_KEY)return response({error:'disabled'},503);
 if(env.SYSPULSE_MODE==='qualification'&&!await ownerAuthorized(request,env))return response({error:'unauthorized'},401);
 if(request.headers.get('Content-Type')?.split(';')[0].trim().toLowerCase()!=='application/json')return response({error:'content-type'},415);
 let input;try{input=JSON.parse(await boundedText(request,2048));}catch{return response({error:'invalid-or-oversize'},400);}
 if(!validate(input))return response({error:'invalid-evidence'},400);
 if(!admittedPanel(input))return response({error:'insufficient-evidence'},422);
 let admission;try{admission=await reserver(request,env);}catch{return response({error:'quota-unavailable'},503);}
 if(admission!=='allowed')return response({error:admission==='limited'?'quota-limit':'quota-unavailable'},admission==='limited'?429:503);
 const limited=input.votes.filter(v=>v!==null).length<=1;
 const prompt=limited?'Linux Mint read-only corroboration. Return exactly JSON {"checks":[integer IDs]} containing each listed ID once. No other IDs are eligible. No commands or system modifications. Locally established review items: '+JSON.stringify(LABELS.map((label,i)=>[i,label,input.states[i]]).filter(x=>x[2]==='hold'||x[2]==='flagged')):'Linux read-only diagnostic review. Return exactly JSON {"checks":[integer IDs]}. No commands or system modifications. Preserve local holds; unknown is not healthy. Categories: '+JSON.stringify(LABELS)+'; local states: '+JSON.stringify(input.states)+'; advisory votes: '+JSON.stringify(input.votes);
 try{
  const r=await fetcher('https://generativelanguage.googleapis.com/v1beta/models/'+MODEL+':generateContent',{method:'POST',redirect:'manual',headers:{'x-goog-api-key':env.GEMINI_API_KEY,'Content-Type':'application/json'},body:JSON.stringify({contents:[{parts:[{text:prompt}]}],generationConfig:{temperature:0,maxOutputTokens:1024,responseMimeType:'application/json',responseSchema:{type:'OBJECT',properties:{checks:{type:'ARRAY',items:{type:'INTEGER'}}},required:['checks']}}}),signal:AbortSignal.timeout(20000)});
  if(r.status>=300&&r.status<400)return response({error:'provider-redirect'},502);
  if(!r.ok)return response({error:r.status===429?'provider-quota':'provider-unavailable'},r.status===429?429:503);
  const j=JSON.parse(await boundedText(r,65536));const c=j.candidates?.[0];if(c?.finishReason!=='STOP')return response({error:'incomplete'},502);
  const parts=c.content?.parts?.filter(p=>p.thought!==true);if(parts?.length!==1||typeof parts[0].text!=='string')return response({error:'unstructured'},502);
  const result=accept(input,JSON.parse(parts[0].text));return result?response(result):response({error:'invalid-advice'},502);
 }catch{return response({error:'provider-unavailable'},503);}
}
// R96: separate, strictly typed Workers AI advisory route; same persistent budget.
export const ADVISOR_MODEL='@cf/meta/llama-3.3-70b-instruct-fp8-fast';
export function validateAdvisory(x){return plain(x)&&Object.keys(x).sort().join(',')==='consent,states'&&x.consent===true&&Array.isArray(x.states)&&x.states.length===7&&x.states.every(s=>STATES.has(s));}
export async function handleAdvisory(request,env,reserver=reserve){
 if(request.method!=='POST')return response({error:'method'},405);
 if(env.ADVISORY_ENABLED!=='true'||!['qualification','public'].includes(env.SYSPULSE_MODE)||typeof env.AI?.run!=='function')return response({error:'disabled'},503);
 if(env.SYSPULSE_MODE==='qualification'&&!await ownerAuthorized(request,env))return response({error:'unauthorized'},401);
 if(request.headers.get('Content-Type')?.split(';')[0].trim().toLowerCase()!=='application/json')return response({error:'content-type'},415);
 let input;try{input=JSON.parse(await boundedText(request,512));}catch{return response({error:'invalid-or-oversize'},400);}
 if(!validateAdvisory(input))return response({error:'invalid-evidence'},400);
 let admission;try{admission=await reserver(request,env);}catch{return response({error:'quota-unavailable'},503);}
 if(admission!=='allowed')return response({error:admission==='limited'?'quota-limit':'quota-unavailable'},admission==='limited'?429:503);
 const prompt='Linux Mint XFCE read-only diagnostic triage. Return exactly JSON {"checks":[integer IDs]}. Include every hold and flagged item. Never select a not-flagged item. At most two unknown items may be selected for verification. No commands, prose or extra keys. Evidence: '+JSON.stringify(LABELS.map((label,i)=>[i,label,input.states[i]]));
 try{
  const result=await env.AI.run(ADVISOR_MODEL,{messages:[{role:'user',content:prompt}],max_tokens:128,temperature:0,stream:false,response_format:{type:'json_schema',json_schema:{type:'object',properties:{checks:{type:'array',items:{type:'integer',enum:[0,1,2,3,4,5,6]},maxItems:7}},required:['checks'],additionalProperties:false}}});
  if(!plain(result)||result.error||result.tool_calls?.length||result.finish_reason&&result.finish_reason!=='stop')return response({error:'invalid-advice'},502);
  const raw=result.response;if(typeof raw==='string'&&raw.length>1024)return response({error:'invalid-advice'},502);
  const parsed=typeof raw==='string'?JSON.parse(raw):raw;
  if(!relevantAdvisory(input,parsed))return response({error:'irrelevant-advice'},502);
  return response({model:ADVISOR_MODEL,checks:parsed.checks,advisoryOnly:true});
 }catch{return response({error:'provider-unavailable'},503);}
}
// Runtime identity is supplied by Cloudflare, never by request headers.
export const validVersionId=x=>typeof x==='string'&&/^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/.test(x);
export async function dispatch(request,env,fetcher=fetch,reserver=reserve){
 const version=env.CF_VERSION_METADATA?.id;
 const expected=request.headers.get('X-SysPulse-Expected-Version');
 const result=expected!==null&&(!validVersionId(version)||expected!==version)
  ?response({error:'version-mismatch'},409)
  :new URL(request.url).pathname==='/api/advisory'?await handleAdvisory(request,env,reserver):await handle(request,env,fetcher,reserver);
 if(validVersionId(version)){const headers=new Headers(result.headers);headers.set('X-SysPulse-Worker-Version',version);return new Response(result.body,{status:result.status,headers});}
 return result;
}
export default {fetch:(request,env)=>dispatch(request,env)};
