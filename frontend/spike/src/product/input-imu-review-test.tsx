import {createRoot} from 'react-dom/client';
import {useState} from 'react';
import {TouchEditor} from './TouchEditor';
import {GyroEditor} from './GyroEditor';
import {initial,type Draft} from './model';
import type {Workspace} from './state';
import {applyTheme,type Theme} from './Theme';
import {request} from '../bridge';
const wait=()=>new Promise(r=>setTimeout(r,240));
export async function runInputImuReview(){
 const checks:{name:string;pass:boolean}[]=[],check=(name:string,pass:boolean)=>{checks.push({name:'input/imu: '+name,pass});if(!pass)throw Error(name)};
 const area=document.createElement('div');area.style.cssText='position:fixed;inset:0;overflow:auto;padding:24px;background:var(--background);z-index:80';document.body.append(area);const root=createRoot(area);
 let draft:Draft={...structuredClone(initial),device:'dse',output:'Switch Pro',touch:true,touchRegions:[{id:'a',name:'区域 A',rect:[.1,.1,.2,.2],actions:[]}]};
 draft.gyroEnabled=true;draft.gyro.module='quaternion';draft.routes.quaternion='imu:virtual';draft.aim.quaternion.imuMode='直接穿透';
 function View({gyro=false}:{gyro?:boolean}){const [d,setD]=useState(draft);const ws={draft:d,selectedDevice:'dse',edit:(fn:(d:Draft)=>void)=>setD(old=>{const n=structuredClone(old);fn(n);draft=n;return n}),setNotice:()=>{}} as unknown as Workspace;return gyro?<GyroEditor ws={ws}/>:<TouchEditor ws={ws}/>}
 try{
  root.render(<View/>);await wait();
  check('draw removed; add available',!area.textContent!.includes('绘制区域')&&area.textContent!.includes('添加区域'));
  const svg=area.querySelector<SVGSVGElement>('[aria-label="触摸区域编辑画布"]')!;
  // Synthetic events have no OS pointer; emulate capture ownership only.
  let captured=false;svg.setPointerCapture=()=>{captured=true};svg.hasPointerCapture=()=>captured;svg.releasePointerCapture=()=>{captured=false};
  
  const event=(el:Element,type:string,x:number,y:number)=>{const b=svg.getBoundingClientRect();const e=new PointerEvent(type,{bubbles:true,cancelable:true,pointerId:1,button:0,clientX:b.left+b.width*x,clientY:b.top+b.height*y});el.dispatchEvent(e);return e};
  for(let n=0;n<2;n++){
   const r=draft.touchRegions![0].rect,x=r[0]+.05,y=r[1]+.05;
   const e=event(svg.querySelector('g rect')!,'pointerdown',x,y);await wait();
   check('drag '+n+' prevents selection and captures',e.defaultPrevented&&captured);
   event(svg,'pointermove',x+.05,y+.03);await wait();event(svg,'pointerup',x+.05,y+.03);await wait();
   check('drag '+n+' updates without outside click '+JSON.stringify(draft.touchRegions![0].rect)+' capture='+captured,Math.abs(draft.touchRegions![0].rect[0]-(.15+n*.05))<.001&&!captured);
  }
  const r=draft.touchRegions![0].rect;event(svg.querySelectorAll('g rect')[1],'pointerdown',r[0]+r[2],r[1]+r[3]);await wait();event(svg,'pointermove',r[0]+r[2]+.05,r[1]+r[3]+.04);await wait();event(svg,'pointerup',0,0);await wait();
  check('resize after consecutive drags',Math.abs(draft.touchRegions![0].rect[2]-.25)<.001);
  check('canvas suppresses text selection',getComputedStyle(svg).userSelect==='none');
  await request('test.capture',{name:'input-imu-touch'});
  root.render(<View gyro/>);await wait();check('passthrough hides output selector',!area.querySelector('[aria-label="瞄准输出"]'));
  const select=area.querySelector<HTMLSelectElement>('[aria-label="陀螺仪模式"]')!;select.value='四元数';select.dispatchEvent(new Event('change',{bubbles:true}));await wait();check('mapped mode restores output selector',!!area.querySelector('[aria-label="瞄准输出"]'));
  const panels=document.createElement('div');panels.className='focus-workspace';panels.innerHTML='<div class="mapping-side input-side is-focused"></div><div class="mapping-side output-side is-focused"></div>';area.append(panels);
  for(const theme of ['dark','light','mono'] as Theme[]){applyTheme(theme);await wait();const a=getComputedStyle(panels.children[0]),b=getComputedStyle(panels.children[1]),c=getComputedStyle(area.querySelector('.aim-focus-panel[open]')!);check(theme+' input/output focus identical',a.borderTopColor===b.borderTopColor&&a.boxShadow===b.boxShadow);check(theme+' aim focus matches input',a.borderTopColor===c.borderTopColor);}
 }catch(e){checks.push({name:'input/imu: '+String(e),pass:false})}finally{root.unmount();area.remove();applyTheme('dark')}
 return checks;
}
