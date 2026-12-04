// SPDX-License-Identifier: GPL-3.0-or-later
// Durable atomic request reservation; one hash per UTC day. No raw client IP stored.
import {createHmac} from 'node:crypto';
import {isIP} from 'node:net';
export const LIMITS=Object.freeze({daily:10,perClient:2,expirySeconds:172800});
export const RESERVE_LUA=`local key=KEYS[1]
local client=ARGV[1]
local total=tonumber(redis.call('HGET',key,'total') or '0')
local personal=tonumber(redis.call('HGET',key,client) or '0')
if total>=tonumber(ARGV[2]) or personal>=tonumber(ARGV[3]) then return 0 end
redis.call('HINCRBY',key,'total',1)
redis.call('HINCRBY',key,client,1)
redis.call('EXPIRE',key,tonumber(ARGV[4]))
return 1`;
export async function reserveQuota(request,env=process.env,fetcher=fetch,now=new Date()){
  const base=env.UPSTASH_REDIS_REST_URL,token=env.UPSTASH_REDIS_REST_TOKEN,salt=env.SYSPULSE_QUOTA_SALT;
  if(!base||!token||typeof salt!=='string'||salt.length<32||env.VERCEL_ENV!=='preview'||!env.VERCEL)return 'unavailable';
  let url;try{url=new URL(base);}catch{return 'unavailable';}
  if(url.protocol!=='https:'||!url.hostname.endsWith('.upstash.io')||url.username||url.password||url.port||url.search||url.hash||url.pathname!=='/')return 'unavailable';
  const ip=request.headers.get('x-vercel-forwarded-for')||request.headers.get('x-forwarded-for')||'';
  if(!isIP(ip))return 'unavailable';
  const day=now.toISOString().slice(0,10);
  // Fixed namespace across deployments prevents a new deployment from resetting the daily budget.
  const client='c:'+createHmac('sha256',salt).update(day+'\0'+ip).digest('hex');
  try{
    const r=await fetcher(url.href,{method:'POST',redirect:'error',headers:{Authorization:'Bearer '+token,'Content-Type':'application/json'},body:JSON.stringify(['EVAL',RESERVE_LUA,'1','syspulse:gemini:quota:v1:'+day,client,String(LIMITS.daily),String(LIMITS.perClient),String(LIMITS.expirySeconds)]),signal:AbortSignal.timeout(5000)});
    if(!r.ok)return 'unavailable';const d=await r.json();return d.result===1?'allowed':d.result===0?'limited':'unavailable';
  }catch{return 'unavailable';}
}
