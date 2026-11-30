import {createRoot} from 'react-dom/client';
import {useState} from 'react';
import {request} from '../bridge';
import {Brand} from './Brand';
import {ThemeSettings,useTheme,applyTheme,type Theme} from './Theme';
import {StickEditor} from './StickEditor';
import {GyroAcceleration} from './GyroAcceleration';
import {defaultAim,type AimSettings} from './AimSettings';
import {defaultPosture} from './postureModel';
import type {StickSettings} from './model';
const wait=()=>new Promise(r=>setTimeout(r,150));
export async function runBrandReview(){
 const checks:{name:string;pass:boolean}[]=[],check=(name:string,pass:boolean)=>checks.push({name:'brand/curve: '+name,pass});
 const area=document.createElement('div');area.style.cssText='position:fixed;inset:0;overflow:auto;padding:30px;background:var(--background);color:var(--foreground);z-index:60';document.body.append(area);const root=createRoot(area);
 let stick:StickSettings={inner:5,outer:95,points:[{x:0,y:0},{x:.4,y:.2},{x:1,y:1}]};let aim:AimSettings={...defaultAim(),curve:'Linear',accelGain:3};
 function View(){const theme=useTheme(),[s,setS]=useState(stick),[a,setA]=useState(aim);return <><Brand/><ThemeSettings {...theme}/><StickEditor value={s} onChange={v=>{stick=v;setS(v)}}/><GyroAcceleration value={a} onChange={v=>{aim=v as typeof aim;setA(v as typeof aim)}}/></>}
 try{
 root.render(<View/>);await wait();
 const defaults=defaultPosture();check('new gesture defaults 40/20/3',defaults.threshold===40&&defaults.hysteresis===20&&defaults.windowSeconds===3);
 check('gyro smooth action visible without a middle node',!aim.accelPoint&&[...area.querySelectorAll('button')].filter(b=>b.textContent?.includes('自动平滑相接')).length===2);
 const buttons=()=>[...area.querySelectorAll<HTMLButtonElement>('button')].filter(b=>b.textContent?.includes('平滑相接'));
 buttons()[0].click();await wait();check('stick middle-node smooth flag',!!stick.points[1].smooth);
 buttons()[1].click();await wait();check('gyro S-curve without adding middle node',!!aim.accelBoundarySmooth&&!aim.accelPoint);
 const reset=[...area.querySelectorAll<HTMLButtonElement>('button')].find(b=>b.textContent?.includes('还原线性'))!;reset.click();await wait();check('gyro linear reset clears smoothing and middle node',!aim.accelSmooth&&!aim.accelBoundarySmooth&&!aim.accelPoint);buttons()[1].click();await wait();
 area.querySelector('.gyro-curve-editor')!.scrollIntoView({block:'start'});await wait();await request('test.capture',{name:'gyro-scurve'});
 const add=[...area.querySelectorAll<HTMLButtonElement>('button')].find(b=>b.textContent==='添加中间节点')!;add.click();await wait();
 check('adding middle node retains smooth plateau joins',!!aim.accelBoundarySmooth&&!!aim.accelSmooth&&aim.accelPoint?.[0]===.5&&aim.accelPoint?.[1]===.5);
 const gyroButton=()=>area.querySelector<HTMLButtonElement>('.gyro-curve-editor .curve-smooth-action button')!;
 gyroButton().click();await wait();check('cancel keeps middle node and clears both smooth flags',!aim.accelSmooth&&!aim.accelBoundarySmooth&&aim.accelPoint?.[0]===.5);gyroButton().click();await wait();
 check('smooth existing middle node without moving it',!!aim.accelSmooth&&!!aim.accelBoundarySmooth&&aim.accelPoint?.[0]===.5&&aim.accelPoint?.[1]===.5);
 for(const theme of ['dark','light','mono'] as Theme[]){const select=area.querySelector<HTMLSelectElement>('[aria-label="显示模式"]')!;select.value=theme;select.dispatchEvent(new Event('change',{bubbles:true}));await wait();check(theme+' applies and persists',document.documentElement.dataset.theme===theme&&localStorage.getItem('freeinput.settings.theme.v1')===theme);check(theme+' wordmark spelling',area.querySelector('.brand-wordmark')?.textContent==='FreeInput');const style=getComputedStyle(area);check(theme+' foreground differs from background',style.color!==style.backgroundColor);area.scrollTop=0;await request('test.capture',{name:'brand-'+theme});}
 }catch(e){check(String(e),false)}finally{root.unmount();area.remove();localStorage.setItem('freeinput.settings.theme.v1','dark');applyTheme('dark')}
 location.hash='home';await wait();
 for(const theme of ['dark','light','mono'] as Theme[]){applyTheme(theme);await wait();const brand=document.querySelector('.navigation .brand-wordmark'),nav=document.querySelector('.navigation');check(theme+' sidebar logo fits',!!brand&&!!nav&&brand.getBoundingClientRect().right<=nav.getBoundingClientRect().right);await request('test.capture',{name:'shell-'+theme})}
 applyTheme('dark');return checks;
}
