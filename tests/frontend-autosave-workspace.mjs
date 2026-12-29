import {createRequire} from 'node:module';
import assert from 'node:assert/strict';
process.on('uncaughtException',e=>{console.error(e.message);process.exit(1)});
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));const {build}=require('esbuild');
let slots=[],cursor=0,effects=[],dirty=true,ws;
const hooks={
 useState(init){const i=cursor++;if(!(i in slots))slots[i]=typeof init==='function'?init():init;return [slots[i],value=>{const next=typeof value==='function'?value(slots[i]):value;if(!Object.is(next,slots[i])){slots[i]=next;dirty=true}}]},
 useRef(init){const i=cursor++;return slots[i]??(slots[i]={current:init})},
 useEffect(fn,deps){const i=cursor++,old=slots[i];if(!old||deps.some((x,j)=>!Object.is(x,old.deps[j]))){effects.push(()=>{old?.cleanup?.();slots[i]={deps,cleanup:fn()}})}}
};globalThis.__hooks=hooks;
let now=0,nextTimer=0;const timers=new Map();globalThis.setTimeout=(fn,delay)=>{const id=++nextTimer;timers.set(id,{fn,at:now+delay});return id};globalThis.clearTimeout=id=>timers.delete(id);const intervals=new Map();globalThis.setInterval=(fn,ms)=>{const id=++nextTimer;intervals.set(id,{fn,ms});return id};globalThis.clearInterval=id=>intervals.delete(id);
const memory=new Map();globalThis.localStorage={getItem:k=>memory.get(k)??null,setItem:(k,v)=>memory.set(k,v)};globalThis.location={search:'?live-test'};const events=new Map();globalThis.window={dispatchEvent:()=>true,addEventListener:(name,fn)=>events.set(name,fn),removeEventListener:name=>events.delete(name)};globalThis.confirm=()=>true;
const calls=[],pending=[],pendingDeletes=[];let entries=[],holdDeletes=false,failDelete=false,holdProfileReads=false;const pendingProfileReads=[];
let cancelLiveApply=false,retainedLiveDraft=null;
let testControls=[{id:'Cross',label:'Cross',kind:'digital'}];
globalThis.__request=async(method,params)=>{calls.push({method,params});if(method==='service.profiles'){const snapshot=structuredClone(entries);if(holdProfileReads)return new Promise(resolve=>pendingProfileReads.push({resolve,snapshot}));return snapshot;}if(method==='service.devices')return [{Key:'controller',Id:'1',Driver:'ps5-hid',Raw:' gyro=1 accel=1 ',Controls:testControls}];if(method==='service.delete'){if(failDelete)throw Error('delete failed');if(holdDeletes)return new Promise(resolve=>pendingDeletes.push({params,resolve}));const row=entries.find(x=>x.id===params.id);assert.equal(params.revision,row?.revision,'delete must use latest completed save revision');entries=entries.filter(x=>x.id!==params.id);return {deleted:params.id}}if(method==='service.save')return new Promise((resolve,reject)=>pending.push({params,resolve,reject}));if(method==='service.apply')return cancelLiveApply?{cancelled:true,draft:retainedLiveDraft,deviceKey:'controller',feedback:false}:{state:'running',deviceKey:'controller',appliedRevision:params.revision,log:[]};if(method==='service.stop')return {state:'preview',deviceKey:'controller',log:[]};if(method==='service.start')return {state:'running',outputName:'Xbox One',appliedRevision:params.revision,log:[]};return {state:'idle',log:[]}};
const mock={name:'hook-environment',setup(b){b.onResolve({filter:/^(react|.*\/bridge|.*\/OutputMonitor|.*\/InputMonitor|.*\/settings)$/},args=>({path:args.path,namespace:'mock'}));b.onLoad({filter:/.*/,namespace:'mock'},args=>({loader:'js',contents:args.path==='react'?'export const {useState,useRef,useEffect}=globalThis.__hooks':args.path.endsWith('/bridge')?'export const request=globalThis.__request':args.path.endsWith('/settings')?'export function useAutoSaveSetting(){const [autoSave,setAutoSave]=globalThis.__hooks.useState(true);return {autoSave,setAutoSave}}':'export function publishInputSnapshot(){};export function publishOutputSnapshot(){}'}))}};
const result=await build({stdin:{contents:`export {useRealWorkspace} from './frontend/spike/src/product/realWorkspace';export {initial} from './frontend/spike/src/product/model';`,resolveDir:process.cwd(),loader:'ts'},define:{'import.meta.env.MODE':'"production"'},bundle:true,write:false,format:'esm',platform:'node',plugins:[mock]});
const m=await import('data:text/javascript;base64,'+Buffer.from(result.outputFiles[0].text).toString('base64'));
entries=[{id:'profile-b',revision:'b1',document:{draft:{...structuredClone(m.initial),buttons:{},gyroEnabled:false,touch:false,touchPassthrough:false,device:'controller',name:'Profile B'},deviceKey:'controller'}}];
async function flush(){for(let pass=0;pass<30;pass++){if(dirty){dirty=false;cursor=0;effects=[];ws=m.useRealWorkspace();for(const e of effects)e()}await Promise.resolve()}}
async function advance(ms){now+=ms;for(const [id,t] of [...timers])if(t.at<=now){timers.delete(id);t.fn()}await flush()}
function complete(revision){const task=pending.shift();const row={id:task.params.id,revision,document:{draft:task.params.draft,deviceKey:task.params.deviceKey}};entries=[...entries.filter(x=>x.id!==row.id),row];task.resolve(row)}
await flush();assert.equal(ws.selectedDevice,'controller');
ws.edit(d=>{d.name='first'});await flush();await advance(400);ws.edit(d=>{d.name='latest'});await flush();await advance(799);assert.equal(pending.length,0);await advance(1);assert.equal(pending[0].params.draft.name,'latest');
ws.edit(d=>{d.name='edited during compile'});await flush();complete('a1');await flush();assert.equal(ws.draft.name,'edited during compile');assert.equal(ws.dirty,true);await advance(800);assert.equal(pending[0].params.revision,'a1');assert.equal(pending[0].params.draft.name,'edited during compile');
ws.selectProfile('profile-b');await flush();complete('a2');await flush();assert.equal(ws.id,'profile-b');assert.equal(ws.draft.name,'Profile B');assert.equal(ws.dirty,false);
ws.edit(d=>{d.name=''});await flush();ws.setNotice('');await flush();await advance(799);assert.equal(ws.notice,'');await advance(1);assert.equal(ws.notice,'');assert.equal(pending.length,0);ws.setNotice('');await flush();await advance(1600);assert.equal(ws.notice,'');
ws.edit(d=>{d.name='valid again'});await flush();await advance(800);pending.shift().reject(Error('compile failure'));await flush();assert.match(ws.notice,/保存失败/);await advance(5000);assert.equal(pending.length,0);
ws.edit(d=>{d.name='retry revised'});await flush();await advance(800);assert.equal(pending[0].params.revision,'b1');complete('b2');await flush();
assert.equal(calls.some(x=>['service.start','service.stop','service.preview'].includes(x.method)),false);
console.log('PASS real workspace: debounced latest edit, edit during compile, returned revision chaining, profile switch isolation, debounced invalid toast once, failed compile no retry loop, revised retry, no automatic apply/restart');

// Explicit deletion retains an actually-unsaved draft without automatically replacing it.
ws.edit(d=>{d.name='unsaved edit deleted before debounce'});await flush();
const deletedId=ws.id,retained=JSON.stringify(ws.draft),savesBeforeDelete=calls.filter(x=>x.method==='service.save').length;
holdProfileReads=true;events.get('mapper:profiles-changed')();await flush();
const deletingCurrent=ws.deleteProfile(deletedId);await flush();assert.equal(pendingProfileReads.length,2);
// Resolve the post-delete refresh first, then the older response containing the deleted row.
const freshRead=pendingProfileReads.pop();freshRead.resolve(freshRead.snapshot);await deletingCurrent;await flush();
const staleRead=pendingProfileReads.pop();assert(staleRead.snapshot.some(x=>x.id===deletedId));staleRead.resolve(staleRead.snapshot);await flush();holdProfileReads=false;
assert(!ws.library.some(x=>x.id===deletedId));
assert.notEqual(ws.id,deletedId);assert.equal(JSON.stringify(ws.draft),retained);assert.equal(ws.dirty,true);assert.equal(ws.autoSaveState,'paused');
await advance(5000);assert.equal(calls.filter(x=>x.method==='service.save').length,savesBeforeDelete);assert(!entries.some(x=>x.id===deletedId));
ws.setAutoSave(false);await flush();ws.setAutoSave(true);await flush();await advance(5000);assert.equal(pending.length,0);
// The pause survives reload; only a real user edit or explicit save opts into creation.
for(const slot of slots)slot?.cleanup?.();slots=[];dirty=true;await flush();await advance(5000);
assert.equal(ws.dirty,true);assert.equal(ws.autoSaveState,'paused');assert.equal(pending.length,0);
const recreatedId=ws.id,manual=ws.save();await flush();assert.equal(pending[0].params.id,recreatedId);assert.equal(pending[0].params.revision,null);complete('new1');await manual;await flush();assert.equal(ws.dirty,false);
await ws.deleteProfile(recreatedId);await flush();ws.edit(d=>{d.name='intentional new draft'});await flush();await advance(800);assert.notEqual(pending[0].params.id,recreatedId);complete('edited1');await flush();
// Deletion waits for an already-dispatched save, cancels a queued save, then deletes its latest revision.
const racingId=ws.id;ws.edit(d=>{d.name='in flight at delete'});await flush();await advance(800);
const queuedSave=ws.save();await flush();const deleteCallStart=calls.length;
const racingDelete=ws.deleteProfile(racingId);await flush();
assert.equal(calls.slice(deleteCallStart).some(x=>x.method==='service.delete'),false);
complete('racing2');await flush();await queuedSave;await racingDelete;await flush();
assert.equal(pending.length,0);assert(!entries.some(x=>x.id===racingId));assert.equal(ws.dirty,true);assert.equal(ws.autoSaveState,'paused');
await advance(5000);assert.equal(pending.length,0);
// A deletion in flight must not reset a newly selected profile; its queued save still works.
const otherId=entries[0].id;ws.selectProfile(otherId);await flush();
ws.edit(d=>{d.name='other profile survives'});await flush();await advance(800);complete('other2');await flush();
const toDelete=ws.id;
ws.replace({...structuredClone(ws.draft),name:'separate profile'});await flush();await advance(800);complete('separate1');await flush();const separateId=ws.id;
holdDeletes=true;const backgroundDelete=ws.deleteProfile(toDelete);await flush();
ws.edit(d=>{d.name='separate edited during deletion'});await flush();
const separateSave=ws.save();await flush();assert.equal(pending.length,0);
const deletion=pendingDeletes.shift();entries=entries.filter(x=>x.id!==deletion.params.id);deletion.resolve({deleted:deletion.params.id});
await backgroundDelete;await flush();assert.equal(ws.id,separateId);assert.equal(pending[0].params.id,separateId);complete('separate2');await separateSave;await flush();assert.equal(ws.dirty,false);holdDeletes=false;
// Failed deletion never detaches the current profile or suppresses an explicit retry.
failDelete=true;await ws.deleteProfile(separateId);await flush();assert.equal(ws.id,separateId);assert.match(ws.notice,/删除失败/);assert(entries.some(x=>x.id===separateId));failDelete=false;
console.log('PASS delete: retained unsaved draft, cancelled debounce, late profile-list response, persisted pause, toggle cannot recreate, explicit save/edit resumes with new ID, in-flight revision deletion, queued save cancellation, background delete isolation, delete failure retention');

const closingProfile={id:ws.id,name:ws.draft.name,body:JSON.stringify(ws.draft)};
for(const slot of slots)slot?.cleanup?.();slots=[];dirty=true;await flush();
assert.equal(ws.id,closingProfile.id);assert.equal(ws.draft.name,closingProfile.name);assert.equal(JSON.stringify(ws.draft),closingProfile.body);assert.equal(ws.dirty,false);
ws.edit(d=>{d.name='unsaved last-session edit'});await flush();
for(const slot of slots)slot?.cleanup?.();slots=[];dirty=true;await flush();
assert.equal(ws.id,closingProfile.id);assert.equal(ws.draft.name,'unsaved last-session edit');assert.equal(ws.dirty,true);
console.log('PASS reopen last selected profile, compiled revision, and latest unsaved edit');

// A newly initialized receiver declaration unblocks saving without another edit.
const discover=async()=>{await [...intervals.values()].find(t=>t.ms===5000).fn();await flush()};
testControls=[];await discover();ws.edit(d=>{d.name='awaiting descriptor'});await flush();await advance(800);
assert.equal(ws.autoSaveState,'waiting');assert.equal(pending.length,0);
testControls=[{id:'Cross',label:'Cross',kind:'digital'}];await discover();await advance(800);
assert.equal(pending.length,1);complete('descriptor-ready');await flush();assert.equal(ws.autoSaveState,'saved');
ws.edit(d=>{d.buttons.BackL=[{id:'missing-back',type:'press',ms:200,target:'key:Q'}]});await flush();await advance(800);
assert.equal(ws.autoSaveState,'invalid');assert.equal(pending.length,0);assert.equal(await ws.save(),false);await flush();assert.match(ws.notice,/处理不兼容输入/);
console.log('PASS runtime descriptor arrival resumes autosave; missing input blocked before backend, explicit repair entry');

ws.edit(d=>{delete d.buttons.BackL});await flush();await advance(800);if(pending.length)complete('ready-start');await flush();
const beforeStart=calls.length;
const firstStart=ws.apply(),duplicateStart=ws.apply();await flush();await firstStart;await duplicateStart;await flush();
assert.equal(calls.slice(beforeStart).filter(c=>c.method==='service.start').length,1);
assert.equal(calls.slice(beforeStart).some(c=>c.method==='service.save'||c.method==='service.stop'),false,'unchanged compiled profile goes directly to Host consent');
assert.equal(ws.session.state,'running');assert.equal(ws.launching,false);
ws.edit(d=>{d.name='edited during running session'});await flush();assert.equal(ws.applied,false);
await ws.apply();await flush();assert.equal(calls.slice(beforeStart).filter(c=>c.method==='service.start').length,1,'dirty draft does not allow starting over running session');
await ws.stop();await flush();
const startEdited=ws.apply();await flush();assert.equal(pending.length,1,'changed draft still compiles');assert.equal(ws.launching,true);
ws.edit(d=>{d.name='changed again during compile'});await flush();complete('changed-before-start');await flush();await startEdited;await flush();
assert.equal(calls.slice(beforeStart).filter(c=>c.method==='service.start').length,1,'edit during compilation invalidates start intent');
assert.equal(ws.launching,false);assert.match(ws.notice,/配置已更改/);
console.log('PASS start: cached exact revision, no premature monitor stop, duplicate-click guard, running-dirty guard, changed draft compiled, concurrent edit aborts and releases launch state');

// Running edits use the existing runtime, and cancellation restores the active selection.
await advance(800);if(pending.length)complete('live-base');await flush();
await ws.apply();await flush();assert.equal(ws.session.state,'running');
retainedLiveDraft=structuredClone(ws.draft);
let liveStart=calls.length;
ws.edit(d=>{d.name='live edit'});await flush();await advance(800);complete('live1');await flush();
assert(calls.slice(liveStart).some(c=>c.method==='service.apply'));
assert(!calls.slice(liveStart).some(c=>c.method==='service.start'||c.method==='service.stop'));
assert.equal(ws.applied,true);
retainedLiveDraft=structuredClone(ws.draft);cancelLiveApply=true;
ws.edit(d=>{d.output='none'});await flush();await advance(800);complete('cancelled-resource');await flush();
assert.equal(ws.draft.output,retainedLiveDraft.output);assert.equal(ws.session.state,'running');
cancelLiveApply=false;
await ws.stop();await flush();assert.equal(ws.session.state,'preview');
console.log('PASS live changes use apply without restart; resource cancellation restores draft; stop keeps monitoring state');// Incomplete running edits retain the old revision and explain the pending fields.
ws.edit(d=>{d.name='ready for pending test'});await flush();await advance(800);if(pending.length)complete('pending-base');await flush();
await ws.apply();await flush();const appliedBefore=ws.session.appliedRevision;
ws.edit(d=>{d.name=''});await flush();await advance(800);
assert.match(ws.notice,/原映射继续运行，补全后自动替换/);assert(!ws.notice.includes('失败'));
assert.equal(ws.session.appliedRevision,appliedBefore);assert.equal(pending.length,0);
console.log('PASS unfinished draft stays quiet before starting; running draft explains missing fields and keeps previous mapping');