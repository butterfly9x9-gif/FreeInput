import React from 'react';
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
   target.scrollIntoView({block:'center'});await wait();const b=target.getBoundingClientRect();
   const hit=document.elementFromPoint(b.x+b.width/2,b.y+b.height/2)!;
   picked='';hit.dispatchEvent(new MouseEvent('click',{bubbles:true}));await wait();
   check(output+': '+side+' center click '+onlyButtons,picked===id);
  }
  const l=element.querySelector('[data-control="pad:ls"]')!.getBoundingClientRect(),r=element.querySelector('[data-control="pad:rs"]')!.getBoundingClientRect();
  check(output+': left/right geometry '+onlyButtons,l.x<r.x);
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

 root.render(<RelationNavigator device={d.id} side="input" input="" target="" output="DualShock 4" relations={[]} onSelect={()=>{}} onEdit={()=>{}} onRemove={()=>{}}/>);await wait();
 element.querySelector<HTMLButtonElement>('.new-mapping-trigger')!.click();await wait();
 check('collapsed input uses custom categories',!!document.querySelector('[data-choice-group="按键 · 背键"]'));
 document.querySelector<HTMLButtonElement>('[aria-label="关闭选择"]')!.click();
 root.render(<RelationNavigator device={d.id} side="output" input="" target="" output="DualShock 4" relations={[]} onSelect={()=>{}} onEdit={()=>{}} onRemove={()=>{}}/>);await wait();element.querySelector<HTMLButtonElement>('.new-mapping-trigger')!.click();await wait();
 for(const category of ['菜单键','摇杆按键','肩键'])check('collapsed output '+category,!!document.querySelector(`[data-choice-group="按键 · ${category}"]`));
 document.querySelector<HTMLButtonElement>('[aria-label="关闭选择"]')!.click();

 root.render(<EntityList hierarchical label="输出列表" value="" items={padTargets('DualShock 4')} onSelect={()=>{}}/>);await wait();
 for(const label of ['面键','十字键','肩键','菜单键','摇杆按键','扳机','额外键'])check('output category '+label,[...element.querySelectorAll('h4')].some(h=>h.textContent===label));
 await request('test.capture',{name:'output-layout-categories'});
 await request('test.complete',{checks});await request('test.close');
}
void run().catch(async e=>{await request('test.complete',{checks,error:String(e)});await request('test.close');});
