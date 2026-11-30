import {padTargets,mouseTargets,type Target} from './capabilities';
export const postureDirections={pitch_up:'俯仰上',pitch_down:'俯仰下',roll_left:'侧偏左',roll_right:'侧偏右',yaw_left:'偏航左',yaw_right:'偏航右'} as const;
export type PostureDirection=keyof typeof postureDirections;
export type PostureBinding={enabled:boolean;target:string;hold:boolean;amount:number;axis:'x'|'y';direction:1|-1};
export type PostureSettings={threshold:number;hysteresis:number;windowSeconds?:number;bindings:Record<PostureDirection,PostureBinding>};
export const postureKeys=['Space','Enter','Escape','Tab','Shift','Ctrl','Alt','ArrowUp','ArrowDown','ArrowLeft','ArrowRight','Backspace',...'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789',...Array.from({length:24},(_,i)=>'F'+(i+1))];
export function postureTargets(output:string):Target[]{return [...padTargets(output),...mouseTargets.filter(t=>['mouse:left','mouse:right','mouse:middle','mouse:x1','mouse:x2'].includes(t.id)),...postureKeys.map(k=>({id:'key:'+k,label:k,kind:'digital' as const}))]}
export function defaultPosture():PostureSettings{return {threshold:40,hysteresis:20,windowSeconds:3,bindings:Object.fromEntries(Object.keys(postureDirections).map(id=>[id,{enabled:false,target:'',hold:true,amount:100,axis:'x',direction:1}])) as Record<PostureDirection,PostureBinding>}}
export function validatePosture(p:PostureSettings|undefined,output:string){
 if(!p)return [];
 if(!Number.isFinite(p.threshold)||p.threshold<5||p.threshold>85||!Number.isFinite(p.hysteresis)||p.hysteresis<1||p.hysteresis>90)return ['姿态触发角度须为5–85°，反向回位角度须为1–90°'];
 if(!Number.isFinite(p.windowSeconds??2)||(p.windowSeconds??2)<1||(p.windowSeconds??2)>5)return ['姿态检测时间须为1–5秒'];
 const choices=postureTargets(output);
 if(!p.bindings||Object.keys(p.bindings).length!==6||Object.keys(postureDirections).some(k=>{const b=p.bindings[k as PostureDirection];return !b||typeof b.enabled!=='boolean'||typeof b.hold!=='boolean'||typeof b.target!=='string'||!['x','y'].includes(b.axis)||![1,-1].includes(b.direction)||!Number.isFinite(b.amount)||b.amount<1||b.amount>100||(b.enabled&&!choices.some(t=>t.id===b.target))}))return ['姿态映射目标或幅度无效，请选择当前输出支持的目标'];
 return [];
}
