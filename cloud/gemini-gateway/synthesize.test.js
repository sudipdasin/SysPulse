import {test} from 'node:test';
import assert from 'node:assert/strict';
import {validate,buildPrompt,accept,run} from './api/synthesize.js';
const input={consent:true,states:['hold','not-flagged','unknown','flagged','unknown','unknown','unknown'],votes:[[3,2],[2],[3],null,null]};
const allow=async()=> 'allowed';
const env={VERCEL_ENV:'preview',SYSPULSE_GEMINI_ENABLED:'true',GEMINI_API_KEY:'test-only'};
const req=(body=input)=>new Request('https://test.invalid/api/synthesize',{method:'POST',headers:{'content-type':'application/json'},body:JSON.stringify(body)});
const reply=(output)=>async(url,options)=>{assert.ok(url.startsWith('https://generativelanguage.googleapis.com/'));assert.equal(options.headers['x-goog-api-key'],'test-only');assert.equal(options.redirect,'error');return Response.json({candidates:[{finishReason:'STOP',content:{parts:[{text:JSON.stringify(output)}]}}]});};
test('strict typed request, consent, no extra fields',()=>{assert.equal(validate(input),true);for(const bad of [{...input,consent:false},{...input,log:'private'},{...input,votes:[[0,0],null,null,null,null]},{...input,states:['raw log']},{...input,votes:[[8],null,null,null,null]}])assert.equal(validate(bad),false);assert.ok(!buildPrompt(input).includes('test-only'));});
test('hold, local flags and independent corroboration preserved',()=>{assert.deepEqual(accept(input,{checks:[1,2,4]}),{checks:[0,3,2],successfulTiers:3,advisoryOnly:true});assert.equal(accept(input,{checks:[0],command:'sudo'}),null);});
test('disabled and production fail closed before network',async()=>{const no=()=>{throw Error('must not call');};for(const e of [{},{...env,VERCEL_ENV:'production'},{...env,SYSPULSE_GEMINI_ENABLED:'false'},{...env,GEMINI_API_KEY:''}])assert.equal((await run(req(),e,no)).status,503);});
test('invalid inputs rejected before network',async()=>{assert.equal((await run(req({...input,raw:'private'}),env,()=>{throw Error('must not call');})).status,400);assert.equal((await run(req({...input,raw:'a'.repeat(3000)}),env)).status,413);});
test('synthetic provider transport and native-style admission',async()=>{const r=await run(req(),env,reply({checks:[2,5]}),allow);assert.equal(r.status,200);assert.deepEqual((await r.json()).checks,[0,3,2]);});
test('quota and malformed provider replies do not invent advice',async()=>{assert.equal((await run(req(),env,async()=>new Response('',{status:429}),allow)).status,503);assert.equal((await run(req(),env,reply({checks:[9]}),allow)).status,502);assert.equal((await run(req(),env,reply({checks:[0],command:'sudo'}),allow)).status,502);});

test('quota reservation fail-closed, exhausted, error, no retry',async()=>{const no=()=>{throw Error('must not call');};for(const [gate,code] of [['limited',429],['unavailable',503],['wrong',503]])assert.equal((await run(req(),env,no,async()=>gate)).status,code);assert.equal((await run(req(),env,no,async()=>{throw Error('backend unavailable')})).status,503);assert.equal((await run(req({...input,votes:[[3],null,null,null,null]}),env,no,allow)).status,422);});
