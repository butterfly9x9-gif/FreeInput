import {runTouchWindowReview} from './touch-window-review-test';
import {runEnvironmentReview} from './environment-review-test';
import {runTouchTargetReview} from './touch-target-review-test';
import {runConversionReview} from './conversion-review-test';
import {runBrandReview} from './brand-review-test';
import {runInputImuReview} from './input-imu-review-test';
import {runAxisReview} from './axis-review-test';
import {InputSnapshotScope,publishInputSnapshot} from './InputMonitor';
import {runPostureReview} from './posture-review-test';
import {DeviceVisual} from './DeviceVisual';
import {SessionStartButton} from './SessionStartButton';
import {RelationNavigator} from './RelationNavigator';
import {migrateFilterTuning,defaultFilterTuning,families} from './filterModel';
import {createRoot} from 'react-dom/client';
import {request} from '../bridge';
import {OutputPicker} from './OutputPicker';
import {presentOutput,publishOutputSnapshot,type OutputTelemetry} from './OutputMonitor';
import descriptors from '../../../shared/outputDescriptors.json';
import {initial} from './model';
import {GyroAcceleration} from './GyroAcceleration';
import {defaultAim} from './AimSettings';
import {TouchTargetPicker} from './TouchTargetPicker';
const wait=()=>new Promise(r=>setTimeout(r,240));
const checks:{name:string;pass:boolean}[]=[];
const check=(name:string,pass:boolean)=>{checks.push({name,pass});if(!pass)throw Error(name)};
async function run(){try{
 await wait();await request('test.viewport',{width:1440,height:1000,scale:1});
 check('new stick curve has only linear endpoints',JSON.stringify(initial.stick.points)==='[{"x":0,"y":0},{"x":1,"y":1}]');
 check('Home profile actions and branding',!document.body.textContent!.includes('开始你的映射')&&document.body.textContent!.includes('导出配置')&&document.body.textContent!.includes('FreeInput'));
 check('sidebar footer removed',!document.querySelector('.nav-foot small')&&!document.querySelector('.prototype-dot'));
 check('only current filter families',Object.keys(families).join(',')==='window,joint'&&families.joint==='多参数联动');
 const legacy=defaultFilterTuning();legacy.wdp.curveFamily='original';legacy.wdp.values.base_tau=31;const migrated=migrateFilterTuning(legacy,'WDP');check('legacy filter values preserved',migrated.wdp.values.base_tau===31&&migrated.wdp.custom&&migrated.wdp.curveFamily==='window');
 check('About always visible',!document.querySelector('details.freeinput-about'));
 await request('test.capture',{name:'main-home'});
 const area=document.createElement('div');area.style.cssText='position:fixed;inset:0;background:#131b1e;z-index:9999;padding:24px;overflow:auto';document.body.append(area);const root=createRoot(area);
 const catalog=descriptors as Record<string,Record<string,number[]>>;
 const sw2=catalog['Switch 2'];
 root.render(<OutputPicker output="Switch 2" value="pad:back-left" onSelect={()=>{}} inputType="digital"/>);await wait();
 check("Switch 2 Pro presentation keeps compatible Switch 2 identifier",area.textContent!.includes("Switch 2 Pro"));
 for(const [id,semantic] of [['pad:back-left','paddle_p2'],['pad:back-right','paddle_p1'],['pad:c','misc1'],['pad:left','dpad_left'],['pad:south','face_b']]){
  publishOutputSnapshot({fields:[[...sw2[semantic],1]],keys:[],mouse:[],motion:[0,0]},'Switch 2');await wait();
  check('Switch 2 '+id+' actual output highlight',!!area.querySelector(`[data-control="${id}"].physically-down`));
 }
 check('Switch 2 labels remain GL/GR/Home/C',area.textContent!.includes('GL')&&area.textContent!.includes('GR')&&area.textContent!.includes('Home')&&!area.textContent!.includes('PS'));
 await request('test.capture',{name:'switch2-output'});
 for(const output of ['Xbox One','DualSense Edge','DualShock 4','Switch Pro']){
  const c=catalog[output];const u:OutputTelemetry={fields:[...['face_y','left_stick_x','left_trigger'].filter(n=>c[n]).map(n=>[...c[n],n==='face_y'?1:n==='left_stick_x'?16384:32767]),[...c.dpad_hat,8]],keys:Array(256).fill(0),mouse:[0,1,0,0,0,0],motion:[0,0]};u.keys[65]=1;
  const s=presentOutput(u,output);check(output+' output semantic buttons',s.buttons.includes('pad:north')&&!s.buttons.includes('pad:west')&&s.buttons.includes('pad:left'));
  check(output+' actual output axis',Math.abs(s.sticks['pad:left-stick'][0]-.5)<.001);
  root.render(<OutputPicker output={output} value="pad:north" onSelect={()=>{}} inputType="digital"/>);await wait();publishOutputSnapshot(u,output);await wait();
  check(output+' mapped output lit',!!area.querySelector('[data-control="pad:north"].physically-down'));
  if(output!=='Switch Pro')check(output+' trigger lit',!!area.querySelector('[data-control="pad:lt"].physically-down'));
  if(output==='DualSense Edge')await request('test.capture',{name:'main-output-live'});
 }
 const mappedOutput:OutputTelemetry={fields:[[...catalog['DualSense Edge'].face_x,1]],keys:[],mouse:[],motion:[0,0]};
 const physical={device:'dse',origin:'backend' as const,buttons:['BackL'],sticks:{LS:[0,0] as [number,number],RS:[0,0] as [number,number]},triggers:[0,0] as [number,number],gyro:[0,0,0] as [number,number,number]};
 const relations=[{input:'BackL',b:{id:'back-test',type:'press' as const,ms:200,target:'pad:west'}}];
 root.render(<div style={{display:'grid',gridTemplateColumns:'1fr 1fr',gap:24}}><DeviceVisual device="dse" selected="BackL" allowed={['BackL']} mapped={['BackL']} onSelect={()=>{}}/><OutputPicker output="DualSense Edge" value="pad:west" onSelect={()=>{}} inputType="digital"/></div>);await wait();publishInputSnapshot(physical);publishOutputSnapshot(mappedOutput,'DualSense Edge');await wait();
 check('balanced back button and mapped output simultaneously lit',!!area.querySelector('[data-control="BackL"].physically-down')&&!!area.querySelector('[data-control="pad:west"].physically-down'));
 await request('test.capture',{name:'main-balanced-monitor'});
 root.render(<div style={{display:'grid',gridTemplateColumns:'1fr 2fr',gap:24}}><InputSnapshotScope device="dse"><RelationNavigator side="input" input="BackL" target="pad:west" device="dse" output="DualSense Edge" relations={relations} onSelect={()=>{}} onEdit={()=>{}} onRemove={()=>{}} onReplace={()=>{}}/></InputSnapshotScope><OutputPicker output="DualSense Edge" value="pad:west" onSelect={()=>{}} inputType="digital"/></div>);await wait();
 check('collapsed input and expanded output simultaneously lit',!!area.querySelector('[data-endpoint="BackL"].physically-down')&&!!area.querySelector('[data-control="pad:west"].physically-down'));
 await request('test.capture',{name:'main-output-focused-monitor'});
 publishInputSnapshot({...physical,buttons:[]});publishOutputSnapshot({...mappedOutput,fields:[[...catalog['DualSense Edge'].face_x,0]]},'DualSense Edge');await wait();check('both sides release highlight',area.querySelectorAll('.physically-down').length===0);
 root.render(<RelationNavigator side="output" input="BackL" target="pad:west" device="dse" output="DualSense Edge" relations={relations} onSelect={()=>{}} onEdit={()=>{}} onRemove={()=>{}} onReplace={()=>{}}/>);await wait();area.querySelector<HTMLButtonElement>('.new-mapping-trigger')!.click();await wait();
 const camera=document.querySelector('[data-choice-group="视角"]');check('collapsed output groups all four camera actions',!!camera&&['FlickStick','Flick','旋转角度','视角回中'].every(v=>[...camera.querySelectorAll('button')].some(b=>b.textContent!.includes(v)))&&camera.querySelectorAll('button').length===4);
 area.style.zIndex='50';camera!.scrollIntoView({block:'start'});await wait();await request('test.capture',{name:'main-camera-menu'});publishInputSnapshot(null);
 const mouse:OutputTelemetry={fields:[],keys:Array(256).fill(0),mouse:[0,1,0,0,0,0],motion:[0,0]};mouse.keys[65]=1;
 root.render(<OutputPicker output="仅键鼠" value="key:A" onSelect={()=>{}} inputType="digital"/>);await wait();publishOutputSnapshot(mouse,'仅键鼠');await wait();
 check('keyboard actual output lit',!!area.querySelector('[aria-label="键盘 A"].physically-down'));
 root.render(<OutputPicker output="仅键鼠" value="mouse:move" onSelect={()=>{}} inputType="digital"/>);await wait();publishOutputSnapshot({...mouse,motion:[24,0]},'仅键鼠');await wait();
 check('mouse actual button lit',!!area.querySelector('[data-control="mouse:left"].physically-down'));
 check('mouse actual motion lit',!!area.querySelector('[data-control="mouse:move"].physically-down'));
 publishOutputSnapshot();await wait();check('stopped output clears highlight',area.querySelectorAll('.physically-down').length===0);
 root.render(<OutputPicker output="DualSense Edge" value="mouse:angle" onSelect={()=>{}} inputType="digital"/>);await wait();
 for(const label of ['FlickStick','Flick','旋转角度','视角回中'])check('camera output '+label,area.textContent!.includes(label));
 await request('test.capture',{name:'main-camera-targets'});
 root.render(<GyroAcceleration value={{...defaultAim(),curve:'Linear',accelGain:2}} onChange={()=>{}}/>);await wait();check('gyro default endpoint handles',area.querySelectorAll('circle[role="slider"]').length===2);
 await request('test.capture',{name:'main-linear-curve'});
 root.render(<TouchTargetPicker kind="digital" output="DualSense Edge" value="key:A" onSelect={()=>{}}/>);await wait();check('touch capture action',area.textContent!.includes('录入映射目标'));
 let launches=0;
 for(const [state,outputName,launching,label,disabled] of [
  ['preview',undefined,false,'应用并启动',false],['idle',undefined,true,'正在启动会话…',true],
  ['starting','Xbox One',false,'正在启动会话…',true],['waiting','Xbox One',false,'正在启动会话…',true],
  ['running','Xbox One',false,'会话运行中',true],['exited','Xbox One',false,'应用并启动',false]
 ] as const){root.render(<SessionStartButton state={state} outputName={outputName} launching={launching} onClick={()=>launches++}/>);await wait();const b=area.querySelector('button')!;check('session button '+state+': '+label,b.textContent===label&&b.disabled===disabled);if(disabled){b.click();check('disabled session does not launch '+state,launches===0)}}
 root.render(<SessionStartButton state="running" outputName="Xbox One" onClick={()=>launches++}/>);await wait();check('running stays visually prominent',getComputedStyle(area.querySelector('button')!).opacity==='1');
 await request('test.capture',{name:'session-running-button'});
 root.unmount();area.remove();publishOutputSnapshot();
 location.hash='touch';await wait();check('legacy import absent',!document.body.textContent!.includes('导入原左'));
 await request('test.capture',{name:'main-touch'});
 checks.push(...await runTouchWindowReview());
 checks.push(...await runPostureReview());
 checks.push(...await runBrandReview());
 checks.push(...await runAxisReview());
 checks.push(...await runInputImuReview());
 checks.push(...await runConversionReview());
 checks.push(...await runEnvironmentReview());
 checks.push(...await runTouchTargetReview());
 }catch(e){checks.push({name:String(e),pass:false})}
 await request('test.complete',{suite:'main-polish',checks});await request('test.close');
}
void run();
