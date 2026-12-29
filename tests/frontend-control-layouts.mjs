import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
import {writeFileSync,mkdirSync} from 'node:fs';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url)),{build}=require('esbuild');
const result=await build({stdin:{contents:`export * from './frontend/spike/src/product/controlLayouts';export * from './frontend/spike/src/product/axisComposition';export {presentInput} from './frontend/spike/src/product/inputPresentation';export {inputConversionRows} from './frontend/spike/src/product/inputConversion';export {blankProfile} from './frontend/spike/src/product/blankProfile';export {devices} from './frontend/spike/src/product/model';`,resolveDir:process.cwd()},bundle:true,write:false,format:'esm',platform:'node',define:{'import.meta.env.MODE':'"production"'}});
mkdirSync('build/control-layout-tests',{recursive:true});writeFileSync('build/control-layout-tests/bundle.mjs',result.outputFiles[0].text);
const m=await import('../build/control-layout-tests/bundle.mjs');
const storage=new Map();globalThis.localStorage={getItem:k=>storage.get(k)??null,setItem:(k,v)=>storage.set(k,v)};globalThis.window=new EventTarget();
const raw=[...Array.from({length:8},(_,i)=>({id:'button_'+(i+1),kind:'digital',label:'按键 '+(i+1),source:'button',channel:i})),...Array.from({length:6},(_,i)=>({id:'axis_'+(i+1),label:'轴 '+(i+1),kind:'axis',source:'axis',channel:i}))];
const device={id:'test-layout',name:'Test',layout:'generic',family:'generic',controls:raw,gyro:false,touch:false,back:false};m.devices.push(device);
const original=JSON.stringify(raw),id=m.pairId('axis_2','axis_1');
m.changeLayout(device,p=>{p.name='八爪鱼 2';p.controls.button_6={label:'肩键 LB',role:'shoulder'};p.controls.button_7={label:'扳机 LT',role:'trigger'};p.groups=[{id,type:'stick',label:'左摇杆',members:['axis_2','axis_1']},{id:'dpad',type:'dpad',label:'方向',members:['button_1','button_2','button_3','button_4']}];p.offsets.dpad=[30,-20]});
const preset=m.activeLayout(device),controls=m.layoutControls(device,raw);
assert.equal(controls.find(c=>c.id==='button_6').role,'shoulder');assert.equal(controls.find(c=>c.id==='button_7').kind,'digital');
assert.equal(JSON.stringify(raw),original,'HID descriptor must remain unmodified');
const pair=controls.find(c=>c.id===id);assert.equal(pair.channel,1);assert.equal(pair.channelY,0);
const snapshot=m.presentInput(device.id,controls,{axes:[-16384,16384],buttons:[1],presses:[],hats:[],gyro:[0,0,0],accel:[0,0,0],touches:[]});assert.deepEqual(snapshot.sticks[id],[.5,.5]);
const profile=m.blankProfile(device.id,'Xbox One');profile.buttons[id]=[{id:'binding',type:'press',target:'pad:right-stick',ms:200}];
assert.deepEqual(m.inputConversionRows(profile,device),[]);
m.selectLayout(device,'');assert.deepEqual(m.layoutControls(device,raw),raw);assert.deepEqual(m.inputConversionRows(profile,device),[],'existing pair survives default layout');
m.selectLayout(device,preset.id);assert.deepEqual(m.activeLayout(device).offsets.dpad,[30,-20]);
const second={...device,id:'second-device'};assert.equal(m.compatibleLayouts(second).length,2);assert.equal(m.activeLayout(second),undefined);m.selectLayout(second,preset.id);assert.equal(m.activeLayout(second).name,'八爪鱼 2');
const different={...device,id:'different',controls:raw.slice(0,-1)};assert.equal(m.compatibleLayouts(different).length,1);assert.throws(()=>m.selectLayout(different,preset.id));
for(const members of [['axis_1','axis_1'],['button_1','axis_1'],['axis_1','unknown']])assert.throws(()=>m.changeLayout(device,p=>{p.groups=[{id:m.pairId(...members),type:'stick',label:'bad',members}]}));
assert.throws(()=>m.changeLayout(device,p=>p.groups.push({id:'duplicate',type:'face',label:'重复',members:['button_1','button_5','button_6','button_7']})));
assert.equal(m.activeLayout(device).groups.length,2,'failed edit is atomic');
m.changeLayout(device,p=>{p.name='备用'},true);assert.equal(m.compatibleLayouts(device).length,3);m.deleteLayout(device);assert.equal(m.activeLayout(device),undefined);assert.equal(m.compatibleLayouts(device).length,2);
assert.deepEqual(m.inputConversionRows(profile,device),[],'deleted visual layout never rebinds a saved pair');
console.log('PASS named layouts: auto-save, reload, device defaults, compatible-device sharing, categories, immutable source IDs, live composite XY, duplicate/type rejection, preset deletion retains mapping identity');

const known={...device,id:'known',family:'sony',layout:'sony',controls:[
 {id:'LS',kind:'stick',label:'L',source:'axis',channel:0,channelY:1},
 {id:'L2',kind:'trigger',label:'L2',source:'axis',channel:4},
 {id:'L3',kind:'digital',label:'L3',source:'button',channel:7}]};
m.selectLayout(known,'builtin:raw-hid');
const base=m.layoutBaseControls(known),shown=m.layoutControls(known,known.controls);
assert.deepEqual(shown.map(c=>[c.id,c.kind,c.channel]),[['LSX','axis',0],['LSY','axis',1],['L2','axis',4],['L3','digital',7]]);
assert.deepEqual(m.presentInput(known.id,shown,{axes:[16384,-16384,0,0,32767],buttons:Array(8).fill(1),presses:[],hats:[],gyro:[],accel:[],touches:[]}).sticks.LSY,[-.5,0]);
m.changeLayout(known,p=>{p.name='Raw customized';p.controls.LSY={label:'Vertical'};p.groups.push({id:m.pairId('LSY','LSX'),type:'stick',label:'Reversed',members:['LSY','LSX']});});
assert.equal(m.activeLayout(known).mode,'raw');assert.equal(m.layoutControls(known,known.controls).at(-1).channel,1);
m.selectLayout(known,'');assert.deepEqual(m.layoutControls(known,known.controls),known.controls);
assert.equal(m.resolvePair(m.pairId('LSY','LSX'),known.controls).channelY,0);
console.log('PASS raw HID preset, independent channels/live values, persistent customization, original layout restoration');

const mixed=[{id:'L2',label:'LT',kind:'trigger',source:'axis',channel:0},{id:'R2',label:'RT',kind:'trigger',source:'axis',channel:1},{id:'axis_y',label:'Y',kind:'axis',source:'axis',channel:2}];
const parts=[{id:'L2',direction:'left'},{id:'R2',direction:'right'},{id:'axis_y',direction:'y'}];
const combined=m.resolvePair(m.composedId(parts),mixed);assert.ok(combined);
const live=axes=>m.presentInput('mixed',[combined],{axes,buttons:[],presses:[],hats:[],gyro:[],accel:[],touches:[]}).sticks[combined.id];
assert.deepEqual(live([-32768,-32768,0]),[0,-0]);assert.deepEqual(live([32767,-32768,0]),[-1,-0]);assert.deepEqual(live([32767,32767,-32768]),[0,1]);
assert.equal(m.resolvePair(m.composedId([{id:'L2',direction:'x'},{id:'axis_y',direction:'y'}]),mixed),undefined);
console.log('PASS mixed three-axis composition stays centered, directions cancel, invalid unipolar whole-axis rejected');

const partial=m.resolvePair(m.composedId(parts.slice(0,2)),mixed);assert.ok(partial,'horizontal-only group remains a valid stick');
const partialState=m.presentInput('partial',[partial],{axes:[32767,-32768,0],buttons:[],presses:[],hats:[],gyro:[],accel:[],touches:[]});assert.deepEqual(partialState.sticks[partial.id],[-1,-0]);
m.changeLayout(device,p=>{p.name='delete without selecting'},true);const deleteId=m.activeLayout(device).id;
m.changeLayout(device,p=>{p.name='keep selected'},true);const keepId=m.activeLayout(device).id;
m.deleteLayout(device,deleteId);assert.equal(m.activeLayout(device).id,keepId);assert.ok(!m.compatibleLayouts(device).some(p=>p.id===deleteId));
m.deleteLayout(device,'builtin:raw-hid');assert.ok(m.compatibleLayouts(device).some(p=>p.id==='builtin:raw-hid'));
console.log('PASS partial directional coverage and deleting unselected layouts without switching active layout');

const bipolarId=m.composedId([{id:'axis_1',direction:'left'},{id:'axis_2',direction:'right'}],'bipolar');
const bipolar=m.resolvePair(bipolarId,raw.map(c=>({...c,unipolar:c.source==='axis'})));
assert.equal(bipolar.kind,'axis');assert.equal(bipolar.unipolar,false);
assert.deepEqual(m.composedValue(bipolar.axisSources,[-32768,-32768]),[0,0]);
assert.deepEqual(m.composedValue(bipolar.axisSources,[-32768,32767]),[1,0]);
console.log('PASS bipolar control identity and neutral directional composition');
