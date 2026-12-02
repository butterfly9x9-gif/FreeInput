import React from 'react';
import {MotionPreview} from './MotionPreview';
import {GyroCalibrationStatus} from './GyroCalibrationStatus';
import {ControlLayout} from './ControlLayout';
import {createRoot} from 'react-dom/client';
import {request} from '../bridge';
import {OutputPicker} from './OutputPicker';
import {RelationNavigator} from './RelationNavigator';
import {DeviceVisual} from './DeviceVisual';
import {EntityList} from './EntityList';
import {padTargets,outputNames} from './capabilities';
import {outputAsset} from './deviceAssets';
import {devices,inputControls,mappingInputControls} from './model';
import {activeLayout,changeLayout,selectLayout,pairId,layoutStorageKey} from './controlLayouts';
import {publishInputSnapshot} from './InputMonitor';
import {presentInput} from './inputPresentation';
const wait=()=>new Promise(r=>setTimeout(r,80));
const checks:{name:string;pass:boolean}[]=[];
function check(name:string,pass:boolean){checks.push({name,pass});if(!pass)throw Error(name);}
async function run(){
 await wait();await request('test.viewport',{width:1400,height:1000,scale:1});
 document.getElementById('root')!.style.display='none';
 const element=document.createElement('div');element.style.cssText='width:720px;margin:24px auto';document.body.appendChild(element);const root=createRoot(element);
 let picked='';
 for(const output of outputNames.filter(n=>n!=='仅键鼠'))for(const onlyButtons of [false,true]){
  const controls=padTargets(output).filter(c=>!onlyButtons||c.kind==='digital').map(c=>({id:c.id,name:c.label,label:c.label,inputKind:c.kind,x:c.x??0,y:c.y??0}));
  root.render(<OutputPicker key={output+String(onlyButtons)} output={output} value="" onSelect={id=>picked=id}/>);await wait();if(onlyButtons){const btn=[...element.querySelectorAll<HTMLButtonElement>('button')].find(b=>b.textContent==='按键')!;btn.click();await wait();}
  for(const [id,side] of [['pad:ls','left'],['pad:rs','right']]){
   const target=element.querySelector<SVGGraphicsElement>(`[data-control="${id}"]`)!;
   check(output+': '+id+' exists '+onlyButtons,!!target);
   check(output+': click belongs to stick center '+onlyButtons,target.matches('circle.stick-cap')||!!target.querySelector('circle.stick-cap'));
   if(onlyButtons){check(output+': buttons filter introduces no axis '+id,!element.querySelector('[data-control="pad:'+side+'-stick"]'));check(output+': filtered click shares stick layout '+id,target.closest('[data-drag-group]')?.getAttribute('data-drag-group')==='pad:'+side+'-stick');}
   target.scrollIntoView({block:'center'});await wait();const b=target.getBoundingClientRect();
   const hit=document.elementFromPoint(b.x+b.width/2,b.y+b.height/2)!;
   picked='';hit.dispatchEvent(new MouseEvent('click',{bubbles:true}));await wait();
   check(output+': '+side+' center click '+onlyButtons,picked===id);
  }
  const l=element.querySelector('[data-control="pad:ls"]')!.getBoundingClientRect(),r=element.querySelector('[data-control="pad:rs"]')!.getBoundingClientRect();
  check(output+': left/right geometry '+onlyButtons,l.x<r.x);
 }
 for(const allowed of [undefined,['L3','R3']]){
  root.render(<DeviceVisual device="dse" allowed={allowed} onSelect={id=>picked=id}/>);await wait();
  for(const id of ['L3','R3']){const target=element.querySelector<SVGElement>(`[data-control="${id}"]`)!;check('input click stays in stick '+id+' '+!!allowed,target.matches('circle.stick-cap')||!!target.querySelector('circle.stick-cap'));picked='';target.dispatchEvent(new MouseEvent('click',{bubbles:true}));check('input stick click selects button '+id,picked===id)}
 }
 const d={id:'layout-fixture',name:'八爪鱼 2 · 布局测试',sub:'test',family:'generic',layout:'generic',gyro:false,touch:false,back:false,controls:[...Array.from({length:12},(_,i)=>({id:'button_'+(i+1),label:'按键 '+(i+1),kind:'digital',source:'button',channel:i})),...Array.from({length:6},(_,i)=>({id:'axis_'+(i+1),label:'轴 '+(i+1),kind:'axis',source:'axis',channel:i}))]};devices.push(d);
 changeLayout(d,p=>{p.name='八爪鱼 2';p.controls.button_6={label:'LB',role:'shoulder'};p.controls.button_7={label:'LT',role:'trigger'};p.groups=[{id:pairId('axis_2','axis_1'),type:'stick',label:'左摇杆',members:['axis_2','axis_1']},{id:'directions',type:'dpad',label:'方向键',members:['button_1','button_2','button_3','button_4']},{id:'face',type:'face',label:'面键',members:['button_8','button_9','button_10','button_11']}];});
 root.render(<><DeviceVisual device={d.id} onSelect={id=>picked=id}/><EntityList hierarchical label="输入列表" value="" items={mappingInputControls(d)} onSelect={id=>picked=id}/></>);await wait();
 check('named preset selector',element.querySelector<HTMLSelectElement>('[aria-label="选择布局"]')!.selectedOptions[0].text==='八爪鱼 2');
 check('shoulder list grouping',[...element.querySelectorAll('.entity-subgroup')].some(g=>g.querySelector('h4')?.textContent==='肩键'&&!!g.querySelector('[data-entity="button_6"]')));
 check('digital trigger grouping',[...element.querySelectorAll('.entity-subgroup')].some(g=>g.querySelector('h4')?.textContent==='扳机'&&!!g.querySelector('[data-entity="button_7"]')));
 check('raw paired axes hidden only in diagram',!element.querySelector('[data-control="axis_1"]')&&!!element.querySelector('[data-entity="axis_1"]'));
 const id=pairId('axis_2','axis_1');
 publishInputSnapshot(presentInput(d.id,inputControls(d),{instance:1,buttons:[1],presses:[],hats:[],axes:[-16384,16384,0,0,0,0],gyro:[0,0,0],accel:[0,0,0],touches:[]}));await wait();
 const pair=element.querySelector(`[data-control="${id}"]`)!;
 check('composite live XY',Number(pair.querySelector('.stick-cap')!.getAttribute('cx'))>Number(pair.querySelector('.stick-track')!.getAttribute('cx'))&&Number(pair.querySelector('.stick-cap')!.getAttribute('cy'))<Number(pair.querySelector('.stick-track')!.getAttribute('cy')));
 await request('test.capture',{name:'control-layout-custom'});
 const saved=localStorage.getItem(layoutStorageKey)!;selectLayout(d,'');await wait();check('device default restored',!!element.querySelector('[data-control="axis_1"]'));localStorage.setItem(layoutStorageKey,saved);selectLayout(d,JSON.parse(saved).selected[d.id]);await wait();check('saved layout restored',activeLayout(d)?.name==='八爪鱼 2');
 // Real UI editing actions, including shoulder reassignment and layout names.
 (element.querySelector('.layout-tools button') as HTMLButtonElement).click();await wait();
 check('customizer opens',!!element.querySelector('.layout-customizer'));
 const choose=async(label:string,value:string)=>{const el=element.querySelector<HTMLSelectElement>(`[aria-label="${label}"]`)!;Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype,'value')!.set!.call(el,value);el.dispatchEvent(new Event('change',{bubbles:true}));await wait();};
 await choose('编辑控件','button_12');await choose('控件分类','back');
 const name=element.querySelector<HTMLInputElement>('[aria-label="控件显示名称"]')!;name.value='背键 M1';name.dispatchEvent(new FocusEvent('focusout',{bubbles:true}));await wait();
 check('editor role and name auto-save',activeLayout(d)?.controls.button_12?.role==='back'&&activeLayout(d)?.controls.button_12?.label==='背键 M1');
 const movable=element.querySelector<SVGGElement>('[data-control="button_12"]')!;
 movable.dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowRight',bubbles:true}));await wait();
 check('position changes persist',activeLayout(d)?.offsets.button_12?.[0]===5);
 const details=element.querySelector<HTMLDetailsElement>('.layout-customizer details')!;details.open=true;
 const typeSelect=details.querySelector<HTMLSelectElement>('.layout-fields select')!;Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype,'value')!.set!.call(typeSelect,'face');typeSelect.dispatchEvent(new Event('change',{bubbles:true}));await wait();
 for(const width of [540,360]){element.style.width=width+'px';await wait();const fields=[...element.querySelectorAll<HTMLSelectElement>('.layout-members select')].map(s=>s.getBoundingClientRect());check('equal wrapped member widths '+width,fields.length===4&&fields.every(f=>Math.abs(f.width-fields[0].width)<1)&&fields[3].y>fields[0].y);}
 element.style.width='540px';details.scrollIntoView({block:'center'});await wait();
 await request('test.capture',{name:'control-layout-editor'});element.style.width='720px';

 root.render(<RelationNavigator device={d.id} side="input" input="" target="" output="DualShock 4" relations={[]} onSelect={()=>{}} onEdit={()=>{}} onRemove={()=>{}} onReplace={()=>{}}/>);await wait();
 element.querySelector<HTMLButtonElement>('.new-mapping-trigger')!.click();await wait();
 check('collapsed input uses custom categories',!!document.querySelector('[data-choice-group="按键 · 背键"]'));
 document.querySelector<HTMLButtonElement>('[aria-label="关闭选择"]')!.click();
 root.render(<RelationNavigator device={d.id} side="output" input="" target="" output="DualShock 4" relations={[]} onSelect={()=>{}} onEdit={()=>{}} onRemove={()=>{}} onReplace={()=>{}}/>);await wait();element.querySelector<HTMLButtonElement>('.new-mapping-trigger')!.click();await wait();
 for(const category of ['菜单键','摇杆按键','肩键'])check('collapsed output '+category,!!document.querySelector(`[data-choice-group="按键 · ${category}"]`));
 document.querySelector<HTMLButtonElement>('[aria-label="关闭选择"]')!.click();

 root.render(<EntityList hierarchical label="输出列表" value="" items={padTargets('DualShock 4')} onSelect={()=>{}}/>);await wait();
 for(const label of ['面键','十字键','肩键','菜单键','摇杆按键','扳机','额外键'])check('output category '+label,[...element.querySelectorAll('h4')].some(h=>h.textContent===label));
 await request('test.capture',{name:'output-layout-categories'});
 // A native four-button cluster may use the full canvas, including below old y=395.
 const controls=[['Up','↑'],['Right','→'],['Down','↓'],['Left','←']].map(([id,label])=>({id,name:label,label,x:0,y:0}));
 root.render(<ControlLayout asset="dualsense-edge" controls={controls} selected="" mapped={[]} onSelect={()=>{}} label="bounds fixture" className="" layoutKey="input:bounds-fixture"/>);await wait();
 element.querySelector<HTMLButtonElement>('.layout-tools button')!.click();await wait();
 for(let i=0;i<70;i++){element.querySelector('[data-drag-group="dpad"]')!.dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowDown',bubbles:true}));await new Promise(r=>setTimeout(r,3));}
 const svg=element.querySelector<SVGSVGElement>('svg')!,view=svg.viewBox.baseVal;
 const moved=element.querySelector<SVGGElement>('[data-drag-group="dpad"]')!;
 const offset=Number(moved.getAttribute('transform')!.match(/translate\([^ ]+ ([^)]+)/)![1]);
 check('native cluster can move beyond legacy lower bound',offset>183&&Math.abs(offset-(view.height-95-212))<1);
 check('cluster remains inside actual canvas',212+offset+88<view.height);
 await request('test.capture',{name:'layout-bottom-boundary'});
 // Verify actual rendered geometry and dragging across the formerly blank side areas.
 let smallRadius=0;
 for(const width of [600,1000,1600]){
  element.style.width=width+'px';await wait();
  const canvas=element.querySelector<SVGSVGElement>('.control-layout')!,box=canvas.viewBox.baseVal;
  const circle=element.querySelector<SVGCircleElement>('[data-drag-group="dpad"] .control-surface')!.getBoundingClientRect();
  if(width===600)smallRadius=circle.width;
  check('responsive canvas fills width '+width,Math.abs(canvas.getBoundingClientRect().width-width)<3);
  check('controls stay circular '+width,Math.abs(circle.width-circle.height)<1);
  if(width>600)check('wide panel grows controls gently '+width,circle.width>smallRadius&&circle.width<=smallRadius*1.51);
  for(let i=0;i<140;i++){element.querySelector('[data-drag-group="dpad"]')!.dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowRight',bubbles:true}));await new Promise(r=>setTimeout(r,1));}
  const right=element.querySelector<SVGGElement>('[data-drag-group="dpad"]')!;
  const dx=Number(right.getAttribute('transform')!.match(/translate\(([^ ]+)/)![1]);
  check('can drag to actual right edge '+width,Math.abs(110*box.width/600+dx-(box.width-95))<1);
 }
 const storedBefore=localStorage.getItem('mapper-control-layout-v2:input:bounds-fixture');element.style.width='600px';await wait();
 check('resizing preserves saved layout',localStorage.getItem('mapper-control-layout-v2:input:bounds-fixture')===storedBefore);
 element.style.width='1000px';await wait();await request('test.capture',{name:'responsive-full-canvas'});element.style.width='720px';
 const previewShell=document.createElement('div');previewShell.className='revision21';element.replaceWith(previewShell);previewShell.append(element);
 let calibrationRequests=0;
 root.render(<MotionPreview device="dse" calibration={<GyroCalibrationStatus ws={{session:{state:'running',calibration:{status:'UNCALIBRATED'}},recalibrate:async()=>{calibrationRequests++}}}/>}/>);await wait();
 const calibration=element.querySelector('.motion-preview .calibration-status')!;
 check('calibration status is inside orientation preview',!!calibration&&calibration.textContent!.includes('等待静止校准'));
 check('calibration has no separate outer card',getComputedStyle(calibration).borderLeftWidth==='0px'&&getComputedStyle(calibration).borderRadius==='0px');
 calibration.querySelector<HTMLButtonElement>('button')!.click();await wait();
 check('integrated calibration button requests recalibration',calibrationRequests===1);
 element.scrollIntoView({block:'center'});await wait();await request('test.capture',{name:'orientation-integrated-calibration'});
 await request('test.complete',{checks});await request('test.close');
}
void run().catch(async e=>{await request('test.complete',{checks,error:String(e)});await request('test.close');});
