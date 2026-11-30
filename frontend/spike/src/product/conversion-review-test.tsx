import {createRoot} from 'react-dom/client';
import {ConversionDialog} from './ConversionDialog';
import {initial,type Draft} from './model';
import {removeMapping} from './outputConversion';
import type {Workspace} from './state';
import {request} from '../bridge';
const wait=()=>new Promise(r=>setTimeout(r,240));
export async function runConversionReview(){
 const checks:{name:string;pass:boolean}[]=[],check=(name:string,pass:boolean)=>{checks.push({name:'conversion: '+name,pass});if(!pass)throw Error(name)};
 const area=document.createElement('div');document.body.append(area);const root=createRoot(area);
 let saved:Draft|undefined,closed=false;
 const d=structuredClone(initial);d.output='DualSense Edge';d.buttons={BackL:[{id:'back',type:'press',ms:200,target:'pad:back-left'}]};d.gyroEnabled=true;d.routes.simple=d.routes.quaternion='imu:virtual';d.aim.quaternion.imuMode='直接穿透';
 const ws={draft:d,replace:(n:Draft)=>{saved=n}} as Workspace;
 try{
  check('redundant context row removed',!document.querySelector('.contextbar'));
  const about=document.querySelector('.freeinput-about')!;
  check('three compact bilingual principles',about.querySelectorAll('p>b').length===3&&about.querySelectorAll('p>span').length===3);
  check('principles typography has hierarchy',parseFloat(getComputedStyle(about.querySelector('b')!).fontSize)>parseFloat(getComputedStyle(about.querySelector('span')!).fontSize));
  root.render(<ConversionDialog ws={ws} next="Xbox One" onClose={()=>{closed=true}}/>);await wait();
  const dialog=document.querySelector('[role="dialog"]')!;
  check('internal route names hidden',!dialog.textContent!.includes('route:')&&!dialog.textContent!.includes('quaternion')&&!dialog.textContent!.includes('simple'));
  check('only active gyro and unsupported back button',dialog.querySelectorAll('select').length===2);
  const confirm=Array.from(dialog.querySelectorAll('button')).find(b=>b.textContent==='生成配置副本')!;
  check('unresolved rows block conversion',confirm.disabled);
  for(const s of dialog.querySelectorAll('select')){check('removal choice available',!!s.querySelector(`option[value="${removeMapping}"]`));check('labels show names, not target IDs',!Array.from(s.options).some(o=>/^(pad|key|mouse):/.test(o.text)));s.value=removeMapping;s.dispatchEvent(new Event('change',{bubbles:true}));await wait()}
  check('explicit removal resolves conversion',!confirm.disabled);
  await request('test.capture',{name:'output-conversion-removal'});
  confirm.click();await wait();check('copy removes selected mappings',!!saved&&!saved.gyroEnabled&&saved.buttons.BackL.length===0&&closed);
  check('original profile untouched',d.gyroEnabled&&d.buttons.BackL.length===1);
 }catch(e){checks.push({name:'conversion: '+String(e),pass:false})}finally{root.unmount();area.remove()}
 return checks;
}
