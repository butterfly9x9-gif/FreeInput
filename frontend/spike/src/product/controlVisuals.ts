import {controlSlot,type GamepadAsset} from './deviceAssets';
import type {ArtControl} from './ControllerArt';
export const stickClickTarget=(id:string)=>({LS:'L3',RS:'R3','pad:left-stick':'pad:ls','pad:right-stick':'pad:rs'} as Record<string,string>)[id];
// Presentation only: callers retain control over available capabilities.
export function controlPositions(asset:GamepadAsset):Record<string,[number,number]> {
 const sony=asset.startsWith('dual');
 const slots:Record<string,[number,number]>={lt:[110,30],rt:[490,30],lb:[110,78],rb:[490,78],view:[255,212],menu:[345,212],touch:[300,77],"left-stick":[sony?205:110,sony?338:212],"right-stick":[395,338],BackL:[90,480],BackR:[510,480],Gyro:[300,480],SL:[75,420],SR:[525,420],Home:[300,320],Capture:[300,368],Guide:[300,320],L3:[sony?205:110,sony?338:212],R3:[395,338],PS:[300,asset==='switch-pro'?278:320],capture:[255,420],c:[345,420],Mute:[300,368],FnL:[205,480],FnR:[395,480]};
 const dpad=[sony?110:205,sony?212:338];
 Object.entries({up:[0,-36],down:[0,36],left:[-36,0],right:[36,0]}).forEach(([id,[x,y]])=>slots[id]=[dpad[0]+x,dpad[1]+y]);
 Object.entries({north:[0,-36],south:[0,36],west:[-36,0],east:[36,0]}).forEach(([id,[x,y]])=>slots[id]=[490+x,212+y]);
 return slots;
}
export function controlVisual(c:ArtControl,asset:GamepadAsset):ArtControl {
 const slot=controlSlot(c.id),position=controlPositions(asset)[slot];
 if(!position)return c;
 const sony=asset.startsWith('dual'),sw=asset==='switch-pro'||asset.includes('joy-con');
 const labels:Record<string,string>={south:sony?'×':sw?'B':'A',east:sony?'○':sw?'A':'B',west:sony?'□':sw?'Y':'X',north:sony?'△':sw?'X':'Y',up:'↑',down:'↓',left:'←',right:'→',lb:sony?'L1':sw?'L':'LB',rb:sony?'R1':sw?'R':'RB',lt:sony?'L2':sw?'ZL':'LT',rt:sony?'R2':sw?'ZR':'RT',view:sony?'Share':sw?'−':'View',menu:sony?'Options':sw?'+':'Menu','left-stick':'L','right-stick':'R',L3:sony?'L3':'LS',R3:sony?'R3':'RS',BackL:'左背键',BackR:'右背键',FnL:'左 Fn',FnR:'右 Fn',PS:'PS',Mute:'静音',touch:'触摸板',Gyro:'陀螺仪',SL:'SL',SR:'SR',Home:'Home',Capture:'截图',Guide:'Xbox'};
 const shape:ArtControl['shape']=(slot.endsWith('-stick')||slot==='L3'||slot==='R3')?'stick':['lt','rt'].includes(slot)?'trigger':['lb','rb'].includes(slot)?'shoulder':['BackL','BackR'].includes(slot)?'back':slot==='touch'?'touch':['up','down','left','right'].includes(slot)?'dpad':['view','menu','FnL','FnR','Mute','Gyro','capture','c'].includes(slot)?'small':undefined;
 return {...c,x:position[0],y:position[1],label:(asset==='switch-pro'&&['pad:system','pad:back-left','pad:back-right'].includes(c.id))?c.label:labels[slot]??c.label,shape:(asset==='switch-pro'&&c.id==='pad:system')?'small':shape};
}
