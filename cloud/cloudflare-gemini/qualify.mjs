// Owner-run test only. Never outputs credentials or raw provider responses.
const origin=process.env.SYSPULSE_TEST_ORIGIN??'';
const token=process.env.SYSPULSE_OWNER_TEST_TOKEN??'';
const mode=process.argv[2]??'qualification';
if(!/^https:\/\/syspulse-ai-intelligence-r88\.[a-z0-9-]+\.workers\.dev$/.test(origin)||!['qualification','public'].includes(mode)||token.length<32)process.exit(2);
const fixture={consent:true,states:['not-flagged','not-flagged','not-flagged','flagged','not-flagged','not-flagged','not-flagged'],votes:[[3],[0,3],[3],null,null]};
const line=(name,value)=>console.log(name+': '+JSON.stringify(value));
const check=(ok,name)=>{line(name,!!ok);if(!ok)throw Error(name);};
async function call(path,body,authorized=true,extra={}){const headers=body===undefined?{}:{'Content-Type':'application/json'};if(authorized)headers.Authorization='Bearer '+token;Object.assign(headers,extra);const r=await fetch(origin+path,{method:body===undefined?'GET':'POST',headers,body:body===undefined?undefined:JSON.stringify(body),redirect:'error',signal:AbortSignal.timeout(35000)});let value;try{value=await r.json();}catch{value=null;}return {status:r.status,value};}
try{
 const health=await call('/health',undefined,false);check(health.status===200&&health.value?.service==='SysPulse'&&health.value?.protocol===1&&health.value?.mode===mode,'mode verified');
 if(mode==='qualification'){
  const unauthorized=await call('/api/synthesize',fixture,false);check(unauthorized.status===401,'owner-only access');
  const q=await call('/api/qualify-quota',{},true);check(q.status===200&&q.value?.pass===true&&q.value?.globalAccepted===10&&q.value?.perClientAccepted===2&&q.value?.overflowRejected===true,'live Durable Object global and per-client limits');
  const invalid=await call('/api/synthesize',{...fixture,raw:'synthetic-invalid'},true);check(invalid.status===400,'invalid evidence rejected');
  for(let i=1;i<=2;i++){
   const result=await call('/api/synthesize',fixture,true);line('inference '+i+' HTTP',result.status);
   check(result.status===200&&result.value?.advisoryOnly===true&&result.value?.successfulTiers===3&&JSON.stringify(result.value?.checks)==='[3]','inference '+i+' native-compatible schema');
  }
  const excess=await call('/api/synthesize',fixture,true,{'CF-Connecting-IP':'192.0.2.250','X-Forwarded-For':'192.0.2.250'});check(excess.status===429&&excess.value?.error==='quota-limit','third request and spoofed forwarding header rejected');
 }else{
  const q=await call('/api/qualify-quota',{},false);check(q.status===404,'qualification fixture disabled');
  const excess=await call('/api/synthesize',fixture,false);check(excess.status===429&&excess.value?.error==='quota-limit','public access limited by persistent reservation');
 }
 line('qualification', 'PASS');line('worker origin',origin);
}catch(e){line('qualification','FAIL');line('failure',typeof e?.message==='string'&&/^[a-z0-9 -]+$/i.test(e.message)?e.message:'network or response failure');process.exitCode=1;}
