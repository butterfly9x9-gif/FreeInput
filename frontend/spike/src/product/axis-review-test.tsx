import {createRoot} from 'react-dom/client';
import {useState} from 'react';
import {MappingEditor} from './MappingEditor';
import {devices,initial,inputControls,mappingInputControls,parseDraft,type Draft} from './model';
import {mappingPadTargets,mappingSupport} from './capabilities';
import {ensureProfileDevice} from './profileDevice';
import type {Workspace} from './state';
const wait=()=>new Promise(r=>setTimeout(r,240));
export async function runAxisReview(){
 const checks:{name:string;pass:boolean}[]=[],check=(name:string,pass:boolean)=>{checks.push({name:'stick axes: '+name,pass});if(!pass)throw Error(name)};
 const area=document.createElement('div');area.style.cssText='position:fixed;inset:0;overflow:auto;padding:24px;background:var(--background);z-index:70';document.body.append(area);const root=createRoot(area);
 let draft:Draft={...structuredClone(initial),device:'dse',output:'DualSense Edge',buttons:{},gyroEnabled:false};
 function View(){const [d,setD]=useState(draft);return <MappingEditor ws={{draft:d,edit:(fn:(d:Draft)=>void)=>setD(old=>{const n=structuredClone(old);fn(n);draft=n;return n}),setNotice:()=>{}} as unknown as Workspace}/>}
 try{
  const def=devices.find(d=>d.id==='dse')!;
  check('four input components only in list',mappingInputControls(def).filter(c=>c.kind==='axis').length===4&&!inputControls(def).some(c=>/^(LS|RS)[XY]$/.test(c.id)));
  for(const out of ['Xbox One','DualSense Edge','DualShock 4','Switch Pro']){
   check(out+' four output components',mappingPadTargets(out).filter(t=>t.kind==='axis').length===4);
   check(out+' XY to scalar allowed',mappingSupport('LS','pad:right-stick-y',out,'dse').level==='direct');
   check(out+' X to Y allowed',mappingSupport('LSX','pad:right-stick-y',out,'dse').level==='direct');
   check(out+' scalar to XY or key blocked',['pad:right-stick','key:A'].every(t=>mappingSupport('LSX',t,out,'dse').level==='blocked'));
  }
  root.render(<View/>);await wait();
  const entity=(id:string)=>area.querySelector<HTMLButtonElement>(`[data-entity="${id}"]`)!;
  check('both lists expose components',!!entity('LSX')&&!!entity('pad:right-stick-y'));
  entity('LSX').click();await wait();
  // Keep both lists open while selecting the second endpoint.
  [...area.querySelectorAll<HTMLButtonElement>('button')].find(b=>b.textContent==='均衡')!.click();await wait();
  entity('pad:right-stick-y').click();await wait();
  check('composer names and scalar curve',area.textContent!.includes('左摇杆 X')&&area.textContent!.includes('右摇杆 Y')&&!!area.querySelector('.stick-output-editor'));
  area.querySelector<HTMLButtonElement>('.mapping-composer .toolbar button')!.click();await wait();
  check('created scalar relation preserves processing',draft.buttons.LSX?.[0]?.target==='pad:right-stick-y'&&!!draft.buttons.LSX[0].stickOutput);
  const loaded=parseDraft(JSON.stringify({schema:'mapper-ux-demo/2.1',draft}));check('profile roundtrip retains scalar selectors and curve',JSON.stringify(loaded.buttons.LSX)===JSON.stringify(draft.buttons.LSX));
  const offline={...loaded,device:'axis-test|ps5-wired-dualsense-edge|offline'};ensureProfileDevice(offline);
  const od=devices.find(d=>d.id===offline.device)!;check('offline reload keeps one XY visual and scalar list',!inputControls(od).some(c=>c.id==='LSX')&&mappingInputControls(od).some(c=>c.id==='LSX'));
  devices.splice(devices.indexOf(od),1);
  [...area.querySelectorAll<HTMLButtonElement>('button')].find(b=>b.textContent==='均衡')!.click();await wait();
  area.querySelector<HTMLElement>('[data-control="LS"]')!.dispatchEvent(new MouseEvent('click',{bubbles:true}));await wait();
  check('visual stick selection remains XY',!!area.querySelector('[data-entity="LS"][aria-pressed="true"]'));
 }catch(e){checks.push({name:'stick axes: '+String(e),pass:false})}finally{root.unmount();area.remove()}
 return checks;
}
