// SPDX-License-Identifier: GPL-3.0-or-later
import {admittedPanel} from '../../cloud/cloudflare-gemini/worker.mjs';
import {spawnSync} from 'node:child_process';
import assert from 'node:assert/strict';
const names=['hold','flagged','unknown','not-flagged'];
const rows=[],expected=[];let admitted=0;
function check(states,votes){const x={consent:true,states,votes};rows.push(JSON.stringify(x));const v=admittedPanel(x);const present=votes.filter(z=>z!==null);const required=states.flatMap((s,i)=>s==='hold'||s==='flagged'?[i]:[]);const oracle=present.every(z=>required.every(i=>z.includes(i))&&z.every(i=>states[i]!=='not-flagged')&&z.filter(i=>states[i]==='unknown').length<=2)&&(present.length>=2||(present.length===1&&votes[4]!==null&&required.length>0));assert.equal(v,oracle,JSON.stringify(x));expected.push(v?'1':'0');admitted+=v?1:0;}
for(let n=0;n<4**7;n++){
 const states=Array.from({length:7},(_,i)=>names[(n>>(i*2))&3]);
 const mandatory=states.flatMap((s,i)=>s==='hold'||s==='flagged'?[i]:[]);
 const unknown=states.flatMap((s,i)=>s==='unknown'?[i]:[]);
 const clear=states.flatMap((s,i)=>s==='not-flagged'?[i]:[]);
 const valid=[...mandatory,...unknown.slice(0,2)];
 check(states,[valid,valid,null,null,null]);check(states,[null,null,null,null,valid]);check(states,[valid,null,null,null,null]);check(states,[null,null,null,null,null]);
 check(states,[valid,mandatory.slice(1),null,null,null]);check(states,[valid,[...mandatory,...clear.slice(0,1)],null,null,null]);check(states,[valid,[...mandatory,...unknown.slice(0,3)],null,null,null]);
}
const r=spawnSync(process.argv[2],[],{input:rows.join('\n')+'\n',encoding:'utf8',maxBuffer:4*1024*1024});assert.equal(r.status,0,r.stderr);const actual=r.stdout.trimEnd().split('\n');assert.equal(actual.length,expected.length);for(let i=0;i<actual.length;i++)assert.equal(actual[i],expected[i],rows[i]);console.log(JSON.stringify({cases:rows.length,admitted,rejected:rows.length-admitted,mismatches:0}));
