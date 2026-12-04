// SPDX-License-Identifier: GPL-3.0-or-later
import {admittedPanel,accept} from '../../cloud/cloudflare-gemini/worker.mjs';
import {spawnSync} from 'node:child_process';
import assert from 'node:assert/strict';
const names=['hold','flagged','unknown','not-flagged'];let cases=0,admitted=0,limited=0,denied=0;let rows=[],expected=[];
function flush(){if(!rows.length)return;const r=spawnSync(process.argv[2],[],{input:rows.join('\n')+'\n',encoding:'utf8',maxBuffer:4*1024*1024});assert.equal(r.status,0,r.stderr);const actual=r.stdout.trimEnd().split('\n');assert.equal(actual.length,expected.length);for(let i=0;i<actual.length;i++)assert.equal(actual[i],expected[i],rows[i]);rows=[];expected=[];}
for(let n=0;n<4**7;n++){
 const states=Array.from({length:7},(_,i)=>names[(n>>(i*2))&3]);const mandatory=states.flatMap((s,i)=>s==='hold'||s==='flagged'?[i]:[]);const unknown=states.flatMap((s,i)=>s==='unknown'?[i]:[]);const valid=[...mandatory,...unknown.slice(0,2)];
 for(let m=0;m<32;m++){const votes=Array.from({length:5},(_,i)=>m&(1<<i)?valid:null);const count=votes.filter(v=>v!==null).length;const input={consent:true,states,votes};const want=count>=2||mandatory.length>0;assert.equal(admittedPanel(input),want);const result=accept(input,{checks:mandatory});if(want){assert.deepEqual(result,{checks:mandatory,successfulTiers:count,advisoryOnly:true});admitted++;if(count<=1){limited++;if(unknown.length)assert.equal(accept(input,{checks:[...mandatory,unknown[0]]}),null);}}else{assert.equal(result,null);denied++;}rows.push(JSON.stringify(input));expected.push(want?'1':'0');cases++;if(rows.length===8192)flush();}
}flush();console.log(JSON.stringify({cases,admitted,limited,denied,mismatches:0}));
