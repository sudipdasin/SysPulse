import {reserveQuota} from '../quota.js';
// SysPulse qualification-only synthesis adapter. No desktop credentials.
const MODEL = 'gemini-3.5-flash-lite';
const LABELS = ['storage integrity','capacity','failed services','package consistency','CPU and memory pressure','thermal evidence','graphics and drivers'];
const STATES = new Set(['flagged','hold','unknown','not-flagged']);
const json = (body,status=200) => Response.json(body,{status,headers:{'Cache-Control':'no-store'}});
function validIds(x) {return Array.isArray(x)&&x.length<=7&&x.every(v=>Number.isInteger(v)&&v>=0&&v<7)&&new Set(x).size===x.length;}
export function validate(input) {
  if(!input||Object.getPrototypeOf(input)!==Object.prototype||Object.keys(input).sort().join(',')!=='consent,states,votes'||input.consent!==true) return false;
  return Array.isArray(input.states)&&input.states.length===7&&input.states.every(s=>STATES.has(s))&&Array.isArray(input.votes)&&input.votes.length===5&&input.votes.every(v=>v===null||validIds(v));
}
export function buildPrompt(input) {
  if(!validate(input)) throw Error('invalid input');
  return 'Linux system diagnostic review. Only select read-only diagnostic check IDs. No commands or modifications. Never override a local hold. Unknown evidence is not proof of health. Return exactly JSON {"checks":[integer IDs]} without other keys. Fixed categories: '+JSON.stringify(LABELS)+'; local states: '+JSON.stringify(input.states)+'; independent advisory votes (null means unavailable): '+JSON.stringify(input.votes);
}
export function accept(input,output) {
  if(!validate(input)||!output||Object.keys(output).join(',')!=='checks'||!validIds(output.checks)) return null;
  const support=LABELS.map((_,i)=>input.votes.filter(v=>v?.includes(i)).length);
  const accepted=input.votes.filter(v=>v!==null).length;
  const eligible=i=>['hold','flagged'].includes(input.states[i])||(input.states[i]==='unknown'&&support[i]>=2&&support[i]*2>accepted);
  const mandatory=LABELS.map((_,i)=>i).filter(i=>['hold','flagged'].includes(input.states[i]));
  return {checks:[...new Set([...mandatory,...output.checks.filter(eligible)])],successfulTiers:input.votes.filter(v=>v!==null).length,advisoryOnly:true};
}
export async function run(request,env=process.env,fetcher=fetch,reserve=reserveQuota) {
  if(request.method==='GET')return json({mode:'qualification-only',configured:Boolean(env.GEMINI_API_KEY),enabled:env.VERCEL_ENV==='preview'&&env.SYSPULSE_GEMINI_ENABLED==='true'});
  if(request.method!=='POST')return json({error:'method'},405);
  // Never enable a production or unrestricted public relay with this prototype.
  if(env.VERCEL_ENV!=='preview'||env.SYSPULSE_GEMINI_ENABLED!=='true'||!env.GEMINI_API_KEY)return json({error:'qualification-disabled'},503);
  if(request.headers.get('content-type')?.split(';')[0]!=='application/json')return json({error:'content-type'},415);
  const reader=request.body?.getReader();if(!reader)return json({error:'missing-body'},400);
  let length=0;const chunks=[];try{for(;;){const {done,value}=await reader.read();if(done)break;length+=value.byteLength;if(length>2048){await reader.cancel();return json({error:'too-large'},413);}chunks.push(value);}}catch{return json({error:'body'},400);}
  let input;try{input=JSON.parse(Buffer.concat(chunks).toString('utf8'));}catch{return json({error:'json'},400);}
  if(!validate(input))return json({error:'invalid-evidence'},400);
  if(input.votes.filter(v=>v!==null).length<2)return json({error:'insufficient-evidence'},422);
  // Reserve quota BEFORE inference, never refund uncertain/failed requests.
  let admission;try{admission=await reserve(request,env);}catch{return json({error:'quota-unavailable'},503);}
  if(admission!=='allowed')return json({error:admission==='limited'?'quota-limit':'quota-unavailable'},admission==='limited'?429:503);
  // The operator must verify the Google project is on free tier with billing disabled.
  // Fixed model, no tools, no paid fallback, one request, bounded output and time.
  try {
    const r=await fetcher('https://generativelanguage.googleapis.com/v1beta/models/'+MODEL+':generateContent',{method:'POST',redirect:'error',headers:{'x-goog-api-key':env.GEMINI_API_KEY,'content-type':'application/json'},body:JSON.stringify({contents:[{parts:[{text:buildPrompt(input)}]}],generationConfig:{maxOutputTokens:1024,responseMimeType:'application/json',responseSchema:{type:'OBJECT',properties:{checks:{type:'ARRAY',items:{type:'INTEGER'}}},required:['checks']}}}),signal:AbortSignal.timeout(20000)});
    if(!r.ok)return json({error:r.status===429?'quota':'provider-unavailable'},503);
    const text=await r.text();if(text.length>65536)return json({error:'response-size'},502);
    const c=JSON.parse(text).candidates?.[0];if(c?.finishReason!=='STOP')return json({error:'incomplete'},502);
    const parts=c.content?.parts?.filter(p=>p.thought!==true);if(parts?.length!==1||typeof parts[0].text!=='string')return json({error:'unstructured'},502);
    const result=accept(input,JSON.parse(parts[0].text));return result?json(result):json({error:'invalid-advice'},502);
  }catch{return json({error:'provider-unavailable'},503);}
}
export default {fetch:request=>run(request)};
