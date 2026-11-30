import {runRingReview} from './ring-review-test';
import {request} from '../bridge';
import {devices} from './model';
import {publishInputSnapshot} from './InputMonitor';
import {presentInput,type InputControl,type Telemetry} from './inputPresentation';
const wait=()=>new Promise(r=>setTimeout(r,180));
const checks:{name:string;pass:boolean}[]=[];
const check=(name:string,pass:boolean)=>checks.push({name,pass});
async function select(id:string){const el=document.querySelector<HTMLSelectElement>('#asset-demo-device')!;el.value=id;el.dispatchEvent(new Event('change',{bubbles:true}));await wait()}
async function run(){
 await wait();await request('test.viewport',{width:1500,height:1000,scale:1});
 const fixtureUrl='/input-contract.js';
 const fixtures=(await import(/* @vite-ignore */ fixtureUrl)).default as {driver:string;controls:InputControl[]}[];
 const def=devices.find(d=>d.id==='dse')!;
 for(const f of fixtures){
  location.hash='home';await wait();await select('xbox');
  const sony=f.driver.startsWith('ps'),sw=f.driver.startsWith('switch')||f.driver==='joycon-pair';
  Object.assign(def,{name:f.driver,controls:f.controls,layout:sony?'sony':sw?'switch':'xbox',family:sony?'sony':sw?'switch':'xbox',visualModel:sony?(f.driver.startsWith('ps4')?'dualshock-4':f.driver.includes('edge')?'dualsense-edge':'dualsense'):sw?(f.driver.includes('joycon')?'joy-con':'switch-pro'):'xbox-one',gyro:sony||sw,accel:sony||sw,touch:sony});
  await select('dse');
  const root=document.querySelector('.device-stage')!;
  check(f.driver+': all input controls visible',f.controls.every(c=>!!root.querySelector(`[data-control="${c.id}"]`)));
  const surface=[...root.querySelectorAll<SVGGraphicsElement>('.control-surface')].map(e=>({box:e.getBoundingClientRect(),circle:e.tagName==='circle'}));
  const overlaps=(a:typeof surface[number],b:typeof surface[number])=>{const x=a.box,y=b.box;
   if(a.circle&&b.circle)return Math.hypot(x.x+x.width/2-y.x-y.width/2,x.y+x.height/2-y.y-y.height/2)<(x.width+y.width)/2-1;
   if(a.circle||b.circle){const c=a.circle?x:y,r=a.circle?y:x,cx=c.x+c.width/2,cy=c.y+c.height/2;return Math.hypot(cx-Math.max(r.left,Math.min(r.right,cx)),cy-Math.max(r.top,Math.min(r.bottom,cy)))<c.width/2-1}
   return Math.min(x.right,y.right)-Math.max(x.left,y.left)>1&&Math.min(x.bottom,y.bottom)-Math.max(x.top,y.top)>1};
  check(f.driver+': no overlapping control surfaces',surface.every((a,i)=>surface.every((b,j)=>i===j||!overlaps(a,b))));
  const u:Telemetry={instance:1,buttons:[],presses:[],axes:[],hats:[],gyro:[.2,.1,.3],accel:[0,9.8,0],touches:[]};
  for(const c of f.controls){if(c.source==='button'){u.buttons[c.channel!]=1;u.presses[c.channel!]=1}if(c.source==='hat')u.hats[c.channel!]=(u.hats[c.channel!]??0)|(c.mask??0);if(c.kind==='trigger')u.axes[c.channel!]=32767;if(c.kind==='stick'){u.axes[c.channel!]=16384;u.axes[c.channelY!]=-16384}}
  publishInputSnapshot(presentInput('dse',f.controls,u));await wait();
  check(f.driver+': monitor shows each digital label',f.controls.filter(c=>c.kind==='digital').every(c=>root.querySelector('.pressed-values')!.textContent!.includes(c.label)));
  check(f.driver+': button visual responds',f.controls.filter(c=>c.kind==='digital'&&!['L3','R3'].includes(c.id)).every(c=>root.querySelector(`[data-control="${c.id}"]`)?.classList.contains('physically-down')));
  check(f.driver+': stick cap moves',f.controls.filter(c=>c.kind==='stick').every(c=>{const g=root.querySelector(`[data-control="${c.id}"]`)!;return Number(g.querySelector('.stick-cap')?.getAttribute('cx'))>Number(g.querySelector('.stick-track')?.getAttribute('cx'))}));
  check(f.driver+': trigger visual responds',f.controls.filter(c=>c.kind==='trigger').every(c=>root.querySelector(`[data-control="${c.id}"]`)?.classList.contains('physically-down')));
  const rest={...u,axes:u.axes.map(()=>0),buttons:[],hats:[]};for(const c of f.controls)if(c.kind==='trigger')rest.axes[c.channel!]=-32768;
  publishInputSnapshot(presentInput('dse',f.controls,rest));await wait();
  check(f.driver+': stick returns to center',f.controls.filter(c=>c.kind==='stick').every(c=>{const g=root.querySelector(`[data-control="${c.id}"]`)!;return g.querySelector('.stick-cap')?.getAttribute('cx')===g.querySelector('.stick-track')?.getAttribute('cx')}));
  check(f.driver+': trigger releases',f.controls.filter(c=>c.kind==='trigger').every(c=>!root.querySelector(`[data-control="${c.id}"]`)?.classList.contains('physically-down')));
  if(['native-state','switch-joycon-left-bt','ps4-hid'].includes(f.driver)){await request('test.capture',{name:'input-'+f.driver});root.querySelector('.input-monitor')!.scrollIntoView({block:'center'});await wait();await request('test.capture',{name:'monitor-'+f.driver});document.querySelector('main')!.scrollTop=0;}
 }
 location.hash='gyro';publishInputSnapshot({...presentInput('dse',def.controls!,{instance:1,buttons:[],presses:[],axes:[],hats:[],gyro:[0,0,0],accel:[0,9.8,0],touches:[]}),accelRejected:true});await wait();
 const mode=document.querySelector<HTMLSelectElement>('[aria-label="陀螺仪模式"]')!;
 check('bad accelerometer blocks quaternion',Array.from(mode.options).find(o=>o.text==='四元数')!.disabled);
 check('bad accelerometer blocks passthrough',Array.from(mode.options).find(o=>o.text==='穿透')!.disabled);
 check('simple gyro remains selectable',!Array.from(mode.options).find(o=>o.text==='简单')!.disabled);
 check('bad accelerometer warning visible',document.body.textContent!.includes('加速度计异常'));
 await request('test.capture',{name:'input-health-gate'});
 location.hash='home';await wait();await select('xbox');location.hash='touch';await wait();
 check('no touch capability blocks region mapping',!!document.querySelector<HTMLButtonElement>('[aria-label="触摸板模式"] button:last-child')?.disabled);
 location.hash='mapping';await wait();
 const press=(text:string)=>[...document.querySelectorAll<HTMLButtonElement>('button')].find(b=>b.textContent?.trim()===text)!.click();
 press('均衡');await wait();
 document.querySelector('.input-side [data-control="LS"]')!.dispatchEvent(new MouseEvent('click',{bubbles:true}));await wait();
 document.querySelector('.output-side [data-control="pad:left-stick"]')!.dispatchEvent(new MouseEvent('click',{bubbles:true}));await wait();
 check('stick editor shows two selected summaries',document.querySelectorAll('.mapping-selection-summary').length===2);
 check('selected output remains visible',document.querySelector('.output-side .mapping-selection-summary')?.textContent?.includes('左摇杆')===true);
 await request('test.capture',{name:'stick-selection-summary-balanced'});
 press('输入优先');await wait();
 check('input priority summary keeps width ratio',document.querySelector('.input-side')!.getBoundingClientRect().width>document.querySelector('.output-side')!.getBoundingClientRect().width);
 const existing=document.querySelector<HTMLElement>('.input-side .selection-existing')!;
 check('wide summary shows existing mappings area '+[existing,existing.parentElement!,existing.parentElement!.parentElement!,existing.parentElement!.parentElement!.parentElement!].map(e=>JSON.stringify({h:e.getBoundingClientRect().height,p:getComputedStyle(e).padding,display:getComputedStyle(e).display})).join(';'),existing.getBoundingClientRect().height>20);
 await request('test.capture',{name:'stick-selection-summary-input'});
 press('输出优先');await wait();
 check('output priority summary keeps width ratio',document.querySelector('.output-side')!.getBoundingClientRect().width>document.querySelector('.input-side')!.getBoundingClientRect().width);
 await request('test.capture',{name:'stick-selection-summary-output'});
 await runRingReview(check);
 location.hash='profiles';await wait();
 const button=(text:string)=>[...document.querySelectorAll<HTMLButtonElement>('button')].find(b=>b.textContent===text)!;
 button('复制配置').click();await wait();
 const count=document.querySelectorAll('.library-list .profile-library-row').length;
 check('library exposes delete action',count>0&&!!button('删除配置'));
 const originalConfirm=window.confirm;window.confirm=()=>true;
 button('删除配置').click();await wait();window.confirm=originalConfirm;
 check('delete removes the selected library entry',document.querySelectorAll('.library-list .profile-library-row').length===count-1);
 await request('test.complete',{suite:'production-descriptor-input-ui',hardware:false,checks});await request('test.close');
}
run().catch(async e=>{await request('test.complete',{suite:'production-descriptor-input-ui',checks:[...checks,{name:String(e),pass:false}],stack:e?.stack});await request('test.close')});
