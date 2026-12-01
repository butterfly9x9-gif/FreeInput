export type EnvironmentItem={state:string;detail:string;path?:string;version?:string;usbip?:string;restartPending?:boolean};
export type EnvironmentReport={canStartMapping:boolean;administrator:boolean;hidHide:EnvironmentItem;virtualOutput:EnvironmentItem;recovery:EnvironmentItem;restartPending:boolean;checkedAt:string};
export type BrowserReport={browser:string|null;bundled:boolean;dotnet:string};
export type Tone='good'|'warning'|'bad'|'neutral';
export function statusTone(state:string):Tone{return ['ready','clear','active','busy','passed'].includes(state)?'good':['error','inverse','unsupported','failed'].includes(state)?'bad':['registered','newer','unverified','unknown'].includes(state)?'neutral':'warning'}
export const environmentLabels:Record<string,string>={ready:'已就绪',missing:'未安装',error:'检测异常',inverse:'需要调整',busy:'使用中',registered:'已安装',unverified:'未自检',pending:'需要恢复',clear:'正常',active:'使用中',partial:'安装不完整',older:'需要更新',newer:'已安装',restart:'需要重启',unsupported:'不支持',passed:'自检通过',failed:'自检失败',unknown:'未检测'};
// Only the current Switch 2 composite persona uses USB/IP. Other shipped
// personas use the base HID/XInput paths; do not demand unnecessary drivers.
export function outputRequirements(output:string){const required=!!output&&!['无','仅键鼠'].includes(output);return {required,usb:output==='Switch 2'||output==='Switch 2 Pro'}}
export function environmentSummary(s:EnvironmentReport,output:string){
 const requirement=outputRequirements(output),v=s.virtualOutput;
 const restart=s.restartPending||(requirement.required&&!!v.restartPending);
 const busy=s.hidHide.state==='busy'||s.recovery.state==='active';
 const missing:string[]=[];
 if(!s.administrator)missing.push('管理员权限');
 if(!['ready','busy'].includes(s.hidHide.state))missing.push('HidHide');
 if(!['clear','active'].includes(s.recovery.state))missing.push('恢复设备状态');
 if(requirement.required&&!['registered','newer','ready'].includes(v.state))missing.push('基础输出驱动');
 if(requirement.usb&&(!v.usbip||['未找到','unknown'].includes(v.usbip)))missing.push('复合输出组件');
 const fatal=['error','inverse','unsupported'].includes(s.hidHide.state)||(requirement.required&&['error','unsupported'].includes(v.state));
 return {needsAttention:!busy&&(restart||missing.length>0),tone:(busy?'neutral':restart?'warning':fatal?'bad':missing.length?'warning':'good') as Tone,
  title:busy?'映射会话正在使用环境':restart?'需要重启电脑':missing.length?'还需完成环境准备':'环境已就绪',missing,requirements:requirement};
}
