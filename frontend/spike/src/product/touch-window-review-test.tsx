import {createRoot} from 'react-dom/client';
import {DeviceVisual} from './DeviceVisual';
import {InputMonitor,publishInputSnapshot,getInputSnapshot,type InputSnapshot} from './InputMonitor';
import {MotionPreview} from './MotionPreview';
import {TouchEditor} from './TouchEditor';
import {GyroCalibrationStatus} from './GyroCalibrationStatus';
import {devices,initial,parseDraft} from './model';
import {VisualModeProvider} from './VisualMode';
import type {Workspace} from './state';
import {request} from '../bridge';
import {applyTheme,type Theme} from './Theme';
const wait=()=>new Promise(r=>setTimeout(r,180));
export async function runTouchWindowReview(){
 const checks:{name:string;pass:boolean}[]=[],check=(name:string,pass:boolean)=>{checks.push({name:'touch/window: '+name,pass});if(!pass)throw Error(name)};
 const area=document.createElement('div');area.style.cssText='position:fixed;inset:48px 0 0;overflow:auto;padding:24px;background:var(--background);z-index:80';document.body.append(area);const root=createRoot(area);
 const device={...devices.find(d=>d.id==='dse')!,id:'touch-live-review',controls:[{id:'Cross',label:'×',kind:'digital',index:0}]};devices.push(device);
 const live:InputSnapshot={device:device.id,origin:'backend',buttons:[],sticks:{},triggers:[0,0],gyro:[Math.PI/2,-Math.PI,0],accel:[0,9.8,0],orientation:[1,0,0,0],touches:[{pad:'Touch',contact:0,x:.2,y:.3},{pad:'Touch',contact:1,x:.8,y:.7}]};
 const draft={...structuredClone(initial),device:device.id,touch:true,touchRegions:[{id:'test',name:'区域',rect:[.1,.1,.4,.4] as [number,number,number,number],actions:[]}]};
 const ws={draft,selectedDevice:device.id,edit:()=>{},setNotice:()=>{}} as unknown as Workspace;
 try{
  publishInputSnapshot(live);
  root.render(<VisualModeProvider><DeviceVisual device={device.id} showMotion/><InputMonitor device={device}/><MotionPreview device={device.id}/></VisualModeProvider>);await wait();
  check('live capability adds surface missing from button catalog',!!area.querySelector('[data-control="Touch"]'));
  check('controller shows both contacts',area.querySelectorAll('[data-touch-contact]').length===2);
  check('monitor converts radians to degrees',area.textContent!.includes('90.00')&&area.textContent!.includes('-180.00')&&!area.textContent!.includes('rad/s'));
  check('spatial preview degrees',area.querySelector('.motion-values')!.textContent!.includes('90.00 °/s'));
  check('presentation leaves raw SI untouched',getInputSnapshot()!.gyro[0]===Math.PI/2);
  await request('test.capture',{name:'touch-workbench-live'});
  root.render(<TouchEditor ws={ws}/>);await wait();
  const dots=area.querySelectorAll('[data-touch-contact]');check('region canvas shows both contacts',dots.length===2);
  check('region coordinates use whole pad',dots[0].getAttribute('transform')==='translate(120 90)'&&dots[1].getAttribute('transform')==='translate(480 210)');
  check('contacts never intercept dragging',area.querySelector('.live-touch-contacts')!.getAttribute('pointer-events')==='none');
  await request('test.capture',{name:'touch-region-live'});
  publishInputSnapshot({...live,touches:[]});await wait();check('release clears contacts',area.querySelectorAll('[data-touch-contact]').length===0);
  publishInputSnapshot({...live,device:'other'});await wait();check('other device does not leak contacts',area.querySelectorAll('[data-touch-contact]').length===0);
  const legacy={...structuredClone(draft),touchRegions:[{...draft.touchRegions[0],actions:[{id:'stick-test',mode:'stick',target:'pad:left-stick',gain:1000,radius:.15,minimumSpeed:1,swipeDistance:.12,outside:'continue' as const}]}]};
  const normalized=parseDraft(JSON.stringify({schema:'mapper-ux-demo/2.1',draft:legacy}));check('legacy stick follow becomes hold',normalized.touchRegions![0].actions[0].outside==='hold');
  root.render(<TouchEditor ws={{...ws,draft:legacy}}/>);await wait();
  (Array.from(area.querySelectorAll('button')).find(b=>b.textContent?.includes('区域 · 1'))!).click();await wait();
  (area.querySelector('.touch-action-chip') as HTMLButtonElement).click();await wait();
  const outside=area.querySelector<HTMLSelectElement>('[aria-label="区域外行为"]')!;
  check('stick only offers hold and stop',outside.options.length===2&&!Array.from(outside.options).some(o=>o.value==='continue'));
  check('legacy stick selection displays hold',outside.value==='hold');
  root.render(<GyroCalibrationStatus passthrough ws={{session:{state:'running'},recalibrate:async()=>{throw Error('must not request')}}}/>);await wait();check('raw mode explains calibration without dead button',area.textContent!.includes('不使用 FreeInput 静止校准')&&!area.querySelector('button'));
  root.render(<GyroCalibrationStatus ws={{session:{state:'running',calibration:{status:'COLLECTING'}},recalibrate:async()=>{}}}/>);await wait();check('processed modes retain recalibration',!area.querySelector<HTMLButtonElement>('button')!.disabled);
  root.unmount();area.remove();
  check('sidebar begins at top',document.querySelector('.navigation')!.getBoundingClientRect().top===0);
  check('caption buttons are page controls',document.querySelectorAll('.window-controls button').length===3);
  check('native drag region supported',getComputedStyle(document.querySelector('.window-drag-region')!).getPropertyValue('-webkit-app-region')==='drag');
  const before=await request<{maximized:boolean}>('window.state'),after=await request<{maximized:boolean}>('window.toggleMaximize');check('native maximize toggles',before.maximized!==after.maximized);const restored=await request<{maximized:boolean}>('window.toggleMaximize');check('native restore toggles back',restored.maximized===before.maximized);
  for(const theme of ['dark','light','mono'] as Theme[]){applyTheme(theme);await wait();await request('test.capture',{name:'integrated-window-'+theme});}
 }catch(e){checks.push({name:'touch/window: '+String(e),pass:false})}finally{if(area.isConnected){root.unmount();area.remove();}devices.splice(devices.indexOf(device),1);publishInputSnapshot(null);applyTheme('dark')}
 return checks;
}
