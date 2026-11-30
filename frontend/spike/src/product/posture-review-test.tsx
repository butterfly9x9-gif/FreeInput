import {createRoot} from 'react-dom/client';
import {request} from '../bridge';
import {GyroEditor} from './GyroEditor';
import {DeviceVisual} from './DeviceVisual';
import {CameraIcon} from './CameraIcon';
import {initial,type Draft} from './model';
import {postureDirections,postureTargets,type PostureDirection} from './postureModel';
import type {Workspace} from './state';

const wait=()=>new Promise<void>(resolve=>setTimeout(resolve,120));
export type PostureReviewCheck={name:string;pass:boolean};

/** Host integration: checks.push(...await runPostureReview()). No auto-run/complete/close. */
export async function runPostureReview():Promise<PostureReviewCheck[]>{
 const checks:PostureReviewCheck[]=[];
 const check=(name:string,pass:boolean)=>{checks.push({name:'posture: '+name,pass});};
 const originalInitial=JSON.stringify(initial),previousFocus=document.activeElement;
 const area=document.createElement('div');
 area.dataset.review='posture';
 area.style.cssText='position:fixed;inset:0;background:var(--background);color:var(--foreground);z-index:50;padding:24px;overflow:auto';
 document.body.append(area);
 const root=createRoot(area);
 let draft:Draft=structuredClone(initial);
 draft.device='ds4';draft.output='DualShock 4';draft.gyroEnabled=true;
 draft.gyro.module='quaternion';draft.gyro.postureMode=false;
 draft.routes.quaternion='pad:right-stick';
 draft.aim.quaternion.curve='Linear';draft.aim.quaternion.accelGain=2;
 draft.aim.quaternion.accelPoint=[.4,.6];draft.aim.quaternion.accelBends=[20,-30];
 // A complete, isolated demo Workspace. Never invoke the storage/service workspace hooks.
 const forbidden=()=>{throw Error('Review must not save, apply, or access a real workspace');};
 const ws:Workspace={
  draft,edit:fn=>{const next=structuredClone(draft);fn(next);update(next)},
  setDraft:value=>update(typeof value==='function'?value(draft):value),
  save:forbidden,replace:forbidden,library:[],id:'posture-review',selectProfile:forbidden,deleteProfile:forbidden,
  selectedDevice:draft.device,selectDevice:forbidden,online:[draft.device],simulateDevices:forbidden,
  available:true,setAvailable:forbidden,dirty:false,applied:false,apply:forbidden,
  notice:'',setNotice:()=>{},errors:[],autoSave:false,setAutoSave:forbidden,autoSaveState:'off',
  session:{state:'demo',log:[]},recalibrate:forbidden,
 };
 function update(next:Draft){draft=next;ws.draft=next;render();}
 function render(){root.render(<GyroEditor ws={ws}/>);}
 function find<T extends Element>(selector:string,scope:ParentNode=area):T{
  const node=scope.querySelector<T>(selector);if(!node)throw Error('Missing '+selector);return node;
 }
 async function select(selector:string,value:string,scope:ParentNode=area){
  const control=find<HTMLSelectElement>(selector,scope);control.value=value;
  control.dispatchEvent(new Event('change',{bubbles:true}));await wait();
 }
 async function number(label:string,value:number){
  const control=find<HTMLInputElement>(`input[aria-label="${label}"]`);
  Object.getOwnPropertyDescriptor(HTMLInputElement.prototype,'value')!.set!.call(control,String(value));
  control.dispatchEvent(new Event('input',{bubbles:true}));await wait();
 }
 const row=(id:PostureDirection)=>[...area.querySelectorAll('.posture-row')].find(r=>r.querySelector('strong')?.textContent===postureDirections[id])!;
 async function target(id:PostureDirection,value:string){
  const existing=new Set(document.querySelectorAll('.mapping-choice-popover'));
  find<HTMLButtonElement>('[aria-label="姿态输出目标"]',row(id)).click();await wait();
  const menu=[...document.querySelectorAll('.mapping-choice-popover')].find(e=>!existing.has(e));
  if(!menu)throw Error('Posture target popover did not open');
  const label=value?postureTargets(draft.output).find(t=>t.id===value)?.label:'无';
  const button=[...menu.querySelectorAll<HTMLButtonElement>('section button')].find(b=>(b.querySelector('span')?.textContent??b.textContent)===label);
  if(!button)throw Error('Missing target '+value);button.click();await wait();
  check(id+' target persists: '+value,draft.posture!.bindings[id].target===value);
  check('target menu closes after selection',!menu.isConnected);
 }
 try{
  await request('test.viewport',{width:1440,height:1100,scale:1});render();await wait();
  check('quaternion starts with algorithm picker',!!area.querySelector('.aim-main [role="combobox"]'));
  const savedProcessing=JSON.stringify({aim:draft.aim,filter:draft.filterTuning,routes:draft.routes});
  await select('[aria-label="陀螺仪模式"]','姿态');
  check('mode initializes posture and enables gyro',Boolean(draft.gyro.postureMode)&&draft.gyroEnabled===true&&!!draft.posture);
  check('algorithm and aiming target hidden',!area.querySelector('.aim-main [role="combobox"]')&&!area.querySelector('[aria-label="瞄准输出"]')&&!find('summary').textContent!.includes('空间算法'));
  check('processing values preserved on entry',savedProcessing===JSON.stringify({aim:draft.aim,filter:draft.filterTuning,routes:draft.routes}));
  check('processing disabled with explanation',find<HTMLFieldSetElement>('.aim-processing fieldset').disabled&&area.textContent!.includes('以下二维响应与滤波不参与输出'));
  check('six independent direction rows',area.querySelectorAll('.posture-row').length===6);
  for(const [key,label] of Object.entries(postureDirections)){
   const id=key as PostureDirection,r=row(id);
   check(label+' defaults none without enable checkbox',!draft.posture!.bindings[id].enabled&&find('[aria-label="姿态输出目标"]',r).textContent!.includes('无')&&!r.querySelector(`[aria-label="启用${label}"]`));
   await target(id,'key:Q');
   check(label+' output selection enables mapping',draft.posture!.bindings[id].enabled);
   find<HTMLInputElement>(`[aria-label="${label}保持"]`,row(id)).click();await wait();
   check(label+' pulse persists',!draft.posture!.bindings[id].hold);
   find<HTMLInputElement>(`[aria-label="${label}保持"]`,row(id)).click();await wait();
   check(label+' hold restores',draft.posture!.bindings[id].hold);
  }
  find<HTMLElement>('.posture-editor').scrollIntoView({block:'start'});await wait();await request('test.capture',{name:'posture-main'});
  await target('pitch_up','pad:left-stick');
  await select('[aria-label="俯仰上输出轴方向"]','y-1');await number('俯仰上输出幅度',37);
  check('signed stick axis and magnitude persist',draft.posture!.bindings.pitch_up.axis==='y'&&draft.posture!.bindings.pitch_up.direction===-1&&draft.posture!.bindings.pitch_up.amount===37);
  await target('roll_left','pad:lt');await number('侧偏左输出幅度',62);
  check('trigger has magnitude without signed-axis selector',!!row('roll_left').querySelector('[aria-label="侧偏左输出幅度"]')&&!row('roll_left').querySelector('select')&&draft.posture!.bindings.roll_left.amount===62);
  await target('yaw_left','mouse:left');await target('yaw_right','key:Space');
  check('digital targets hide axis controls',!row('yaw_left').querySelector('.posture-axis')&&!row('yaw_right').querySelector('.posture-axis'));
  await number('姿态触发角度',5);
  check('reverse release independent of threshold',draft.posture!.threshold===5&&draft.posture!.hysteresis===20);
  await number('姿态检测时间',4);check('detection window persists',draft.posture!.windowSeconds===4);
  await number('姿态触发角度',20);await number('反向回位角度',5);
  row('pitch_up').scrollIntoView({block:'start'});await wait();await request('test.capture',{name:'posture-axis'});
  find<HTMLElement>('.aim-processing summary').click();await wait();
  const originalAim=structuredClone(draft.aim),disabledBefore=JSON.stringify(draft.aim);
  find<HTMLInputElement>('[aria-label="启用陀螺仪加速"]').click();await wait();
  check('disabled acceleration checkbox cannot edit',JSON.stringify(draft.aim)===disabledBefore);
  // Fieldsets alone do not disable custom role=slider spans or SVG handles.
  const sliders=[...area.querySelectorAll<HTMLElement>('.aim-processing [role="slider"]')];
  check('processing includes custom controls to exercise',sliders.length>0);
  for(const slider of sliders){
   const before=JSON.stringify(draft.aim);
   slider.dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowRight',bubbles:true}));await wait();
   if(JSON.stringify(draft.aim)!==before)check('disabled control accepts ArrowRight: '+slider.getAttribute('aria-label'),false);
  }
  check('disabled processing sliders cannot edit by keyboard',JSON.stringify(draft.aim)===disabledBefore);
  ws.edit(d=>{d.aim=originalAim});await wait();
  const savedPosture=JSON.stringify(draft.posture);
  await select('[aria-label="陀螺仪模式"]','四元数');
  check('leaving posture restores algorithm and processing',!!area.querySelector('.aim-main [role="combobox"]')&&!find<HTMLFieldSetElement>('.aim-processing fieldset').disabled&&!area.querySelector('.posture-editor'));
  await select('[aria-label="陀螺仪模式"]','姿态');
  check('returning to posture preserves all six bindings',JSON.stringify(draft.posture)===savedPosture);
  ws.session.accelRejected=true;ws.session.deviceKey=draft.device;render();await wait();
  const modeSelect=find<HTMLSelectElement>('[aria-label="陀螺仪模式"]');
  check('gyro-only gesture ignores accelerometer rejection',![...modeSelect.options].find(o=>o.value==='姿态')?.disabled&&![...modeSelect.options].find(o=>o.value==='简单')?.disabled&&area.textContent!.includes('加速度计异常'));
  ws.session.accelRejected=false;
  for(const key of Object.keys(postureDirections))await target(key as PostureDirection,'');
  check('none clears all bindings',Object.values(draft.posture!.bindings).every(b=>!b.enabled&&!b.target));
  check('no release angle without held outputs',!area.querySelector('[aria-label="反向回位角度"]'));
  ws.edit(d=>{d.device='xbox'});await wait();
  check('non-gyro source disables posture and motion controls',[...find<HTMLSelectElement>('[aria-label="陀螺仪模式"]').options].filter(o=>o.value!=='关闭').every(o=>o.disabled)&&find<HTMLFieldSetElement>('.aim-main fieldset').disabled);
  ws.edit(d=>{d.device='ds4'});await wait();
  await select('[aria-label="陀螺仪模式"]','关闭');
  check('off disables motion and processing',!draft.gyroEnabled&&find<HTMLFieldSetElement>('.aim-main fieldset').disabled&&find<HTMLFieldSetElement>('.aim-processing fieldset').disabled);
  // Independently render the real layout and icons, never publish shared telemetry.
  root.render(<><DeviceVisual device="ds4" selected="" mapped={[]} onSelect={()=>{}}/><div data-icon="flick"><CameraIcon target="mouse:snap"/></div><div data-icon="flickstick"><CameraIcon target="mouse:flick"/></div></>);await wait();
  check('control layout rendered without removed caption',!!area.querySelector('.layout-caption')&&!area.textContent!.includes('独立控件 · 无外壳遮挡'));
  check('Flick uses straight arrow only',!!area.querySelector('[data-icon="flick"] .lucide-arrow-up-right')&&!area.querySelector('[data-icon="flick"] .lucide-rotate-cw'));
  check('FlickStick combines rotation and straight arrow',!!area.querySelector('[data-icon="flickstick"] .lucide-arrow-up-right')&&!!area.querySelector('[data-icon="flickstick"] .lucide-rotate-cw')&&!area.querySelector('.lucide-corner-up-right'));
 }catch(error){checks.push({name:'posture: '+String(error),pass:false});}
 finally{root.unmount();area.remove();if(previousFocus instanceof HTMLElement&&previousFocus.isConnected)previousFocus.focus({preventScroll:true});}
 check('shared initial state untouched',JSON.stringify(initial)===originalInitial);
 check('owned root removed',!area.isConnected);
 return checks;
}
