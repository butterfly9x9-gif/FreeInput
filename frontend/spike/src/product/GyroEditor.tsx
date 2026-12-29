import {CapabilityNotice} from './CapabilityNotice';
import {PostureEditor} from './PostureEditor';
import {GyroCalibrationStatus} from './GyroCalibrationStatus';
import {defaultPosture} from './postureModel';
import './posture.css';
import {subscribeInput,getInputSnapshot} from './InputMonitor';
import {GyroAcceleration} from './GyroAcceleration';
import {GameCalibration} from './GameCalibration';
import {GyroClutch} from './GyroClutch';
import {useSyncExternalStore,useState} from 'react';
import {realBackend} from './runtimeMode';
import {FilterTuning,independentSummary} from './FilterTuning';
import {Section,Choice,NumberField} from './controls';
import {devices,names} from './model';
import {supportsImu,type AimSettings} from './AimSettings';
import {padTargets} from './capabilities';
import {Calibration360} from './Calibration360';
import {MotionPreview} from './MotionPreview';
import type {Workspace} from './state';
import {gyroModes,unavailableGyroModes,gyroOutputIssue} from './gyroAvailability';
export function GyroEditor({ws}:{ws:Workspace}){
 const [focus,setFocus]=useState<'motion'|'processing'>('motion');
 const g=ws.draft.gyro,m=g.module,a=ws.draft.aim[m],target=ws.draft.routes[m];

 const posture=!!g.postureMode,imu=target==='imu:virtual',passthrough=!posture&&imu&&a.imuMode==='直接穿透';
 const definition=devices.find(d=>d.id===ws.draft.device);
 const capable=!!definition?.gyro;
 const live=useSyncExternalStore(subscribeInput,getInputSnapshot);
 const accelRejected=(live?.device===ws.draft.device&&live.accelRejected)||('session' in ws&&ws.session.deviceKey===ws.draft.device&&ws.session.accelRejected);
 const accelVerified=!realBackend||(live?.device===ws.draft.device&&live.accelVerified)||(ws.session.deviceKey===ws.draft.device&&ws.session.accelVerified);
 const mode=!ws.draft.gyroEnabled?'关闭':posture?'姿态':passthrough?'穿透':m==='simple'?'简单':'四元数';
 const unavailable=unavailableGyroModes({gyro:capable,accelSupported:definition?.accel!==false,accelRejected:!!accelRejected,accelVerified:!!accelVerified,imuSupported:supportsImu(ws.draft.output)});
 const outputIssue=!posture?gyroOutputIssue(m,target,passthrough):'';
 const targets=passthrough?(supportsImu(ws.draft.output)?[{id:'imu:virtual',label:'虚拟 IMU'}]:[]):[{id:'mouse:move',label:'鼠标'},...padTargets(ws.draft.output).filter(t=>t.kind==='stick'),...(m==='quaternion'&&supportsImu(ws.draft.output)?[{id:'imu:virtual',label:'虚拟 IMU'}]:[])];
 const set=(key:keyof AimSettings,value:number|string)=>ws.edit(d=>{Object.assign(d.aim[m],{[key]:value})});
 const number=(key:keyof AimSettings,label:string,min=0,max=2000,unit='°/s',step=1)=><NumberField key={key} label={label} value={a[key] as number} min={min} max={max} unit={unit} step={step} onChange={v=>set(key,v)}/>;
 return <>
 {!devices.find(d=>d.id===ws.draft.device)?.gyro&&<CapabilityNotice>当前来源未声明空间运动能力，配置保留；请选择支持空间运动的来源。</CapabilityNotice>}
 <div className="aim-preview-top"><MotionPreview device={ws.draft.device} calibration={capable&&ws.draft.gyroEnabled?<GyroCalibrationStatus ws={ws} passthrough={passthrough}/>:undefined}/></div>

 <div className="aim-workspace" data-focus={focus}><div className="aim-main"><details className="aim-focus-panel" open={focus==='motion'}><summary onClick={e=>{e.preventDefault();setFocus('motion')}}>运动与输出<span>模式 · {mode}</span>{!posture&&<><span>空间算法 · {g.module==='simple'?'Simple Gyro':g.quaternion.algorithm} → {targets.find(t=>t.id===target)?.label??target}</span></>}<span>启停 · {names[ws.draft.gyroClutch?.input??""]??ws.draft.gyroClutch?.input??'未选择'} · {({none:'关闭',hold_off:'按下关闭',hold_on:'按下打开',toggle:'按下切换'} as Record<string,string>)[ws.draft.gyroClutch?.mode??'none']}</span>{!posture&&<><span>{target==='mouse:move'?`自然灵敏度 ${g[m].sensitivity}× · 垂直 ${a.gainV}×` : imu?'IMU · '+a.imuMode:`角速度 ${a.minSpeed}–${a.maxSpeed}°/s`}</span><span>{target==='mouse:move'?`${ws.draft.counts360} counts / 360°`:imu?(passthrough?'原始传感器直通':`游戏内 · ${a.gameSpace} Space · 单位增益 · 水平${a.responseH<0?'反向':'正向'} / 垂直${a.responseV<0?'反向':'正向'}`):`摇杆半径 ${a.inner}–${a.outer}%`}</span></>}<span className="aim-expand-hint">点击展开并设置 <b aria-hidden="true">⌄</b></span></summary>
 <Section heading={false} title="运动与输出"><Choice label="陀螺仪模式" value={mode} options={gyroModes} unavailable={unavailable} onChange={v=>ws.edit(d=>{d.gyroConfigured=true;d.gyroEnabled=v!=='关闭';d.gyro.postureMode=v==='姿态';if(v==='姿态')d.posture??=defaultPosture();if(v==='简单'||v==='四元数')d.gyro.module=v==='简单'?'simple':'quaternion';const module=d.gyro.module;d.aim[module].imuMode=v==='穿透'?'直接穿透':'匹配游戏空间';if(v==='穿透')d.routes[module]='imu:virtual';})}/>
 {accelRejected&&<p role="alert">加速度计异常：可使用简单或姿态模式，请切换模式后保存。重新连接后可重新检测。</p>}
 {accelRejected&&live?.device===ws.draft.device&&live.accelIssue==='fixed_axis'&&<p role="status">疑似固定轴：某一轴连续三秒数值不变，而另外两轴持续变化。</p>}
 {!accelRejected&&capable&&!accelVerified&&<p role="status">加速度计尚未完成检查：请轻轻倾斜手柄。检查期间可使用简单或姿态模式，四元数和穿透暂不可选。</p>}
 <fieldset disabled={!capable||mode==='关闭'}>
 <GyroClutch ws={ws}/>
 {posture?<PostureEditor ws={ws}/>:<>
 {m==='quaternion'&&!passthrough&&<Choice label="空间算法" disabled={!capable||mode==='关闭'} value={g.quaternion.algorithm} options={['Gravity-Ray','AxisSpace','AxisRay']} onChange={v=>ws.edit(d=>{d.gyro.quaternion.algorithm=v})}/>}
 {!passthrough&&<label className="aim-select">映射到<select aria-label="瞄准输出" value={target} aria-invalid={!!outputIssue} onChange={e=>ws.edit(d=>{d.routes[m]=e.target.value})}>{!targets.some(t=>t.id===target)&&<option value={target}>{!target?'请选择输出目标':target==='imu:virtual'?'虚拟 IMU · 当前模式不可用':'已保存目标不可用 · '+target}</option>}{targets.map(t=><option key={t.id} value={t.id}>{t.label}</option>)}</select></label>}
 {outputIssue?<p className="hint" role="status">{outputIssue}</p>:!targets.some(t=>t.id===target)&&<p role="alert">此输出设备不支持已保存目标，请重新选择；原设置不会被静默替换。</p>}
 {target==='mouse:move'&&<><NumberField label="自然灵敏度" value={g[m].sensitivity} min={0} max={16} step={.1} unit="倍" onChange={v=>ws.edit(d=>{d.gyro[m].sensitivity=v})}/>{number('gainV','垂直灵敏度比例',0,16,'倍',.1)}<Calibration360 ws={ws}/></>}
 {padTargets(ws.draft.output).some(t=>t.id===target&&t.kind==='stick')&&<>
 {target==='pad:right-stick'&&realBackend&&<GameCalibration ws={ws}/>}
 {target==='pad:right-stick'&&a.useGameCalibration?<><NumberField label="自然灵敏度" value={g[m].sensitivity} min={0} max={16} step={.1} unit="倍" onChange={v=>ws.edit(d=>{d.gyro[m].sensitivity=v})}/>{number('gainV','垂直灵敏度比例',0,16,'倍',.1)}</>:<div className="aim-fields">{number('minSpeed','最小灵敏度 · 起始角速度',0,a.maxSpeed-1)}{number('maxSpeed','最大灵敏度 · 满量程角速度',a.minSpeed+1)}{number('inner','摇杆起始输出半径',0,a.outer-1,'%')}{number('outer','摇杆满量程半径',a.inner+1,100,'%')}<p className="hint">以角速度定义输出区间。满量程角速度越低，越容易达到最大摇杆输出。</p></div>}
 </>}
 {imu&&<>{!passthrough&&<><Choice label="游戏内空间算法" disabled={!capable||mode==='关闭'} value={a.gameSpace} options={['Local Yaw','Local Roll','World','Player']} onChange={v=>set('gameSpace',v)}/><Choice label="水平方向" value={a.responseH<0?'反向':'正向'} options={['正向','反向']} onChange={v=>set('responseH',v==='反向'?-1:1)}/><Choice label="垂直方向" value={a.responseV<0?'反向':'正向'} options={['正向','反向']} onChange={v=>set('responseV',v==='反向'?-1:1)}/><p className="hint">freeinput 基础增益固定为 1，最终灵敏度在游戏内调整。滤波、死区、缩减及已启用的加速仍会处理运动；游戏内空间算法须与实际设置一致。</p></>}<p className="hint">{passthrough?'直接传递运动传感器，不进行二维瞄准映射；右侧处理不参与此模式。':'虚拟 Gyro 与 Accel 必须来自同一虚拟姿态。'} {realBackend?"由正式 Profile 编译器验证。":"此处仅保存原型设置。"}</p></>}
 </>}
 </fieldset></Section></details></div>
 <aside className="aim-processing"><details className="aim-focus-panel" open={focus==='processing'}><summary onClick={e=>{e.preventDefault();setFocus('processing')}}>二维响应与滤波<span>二维整形方式 · {a.shape}</span><span>水平死区 · {a.deadH}°/s · 垂直死区 · {a.deadV}°/s</span><span>水平缩减 · {a.endH}°/s · 垂直缩减 · {a.endV}°/s</span><span>加速 {a.curve==='Off'||a.accelGain===1?'关闭':`${a.accelMin}–${a.accelMax}°/s · ${a.accelGain}×`}</span><span>滤波 · {independentSummary(ws.draft.filterTuning,g.filter)}</span><span className="aim-expand-hint">点击展开并设置 <b aria-hidden="true">⌄</b></span></summary><Section heading={false} title="二维响应与滤波" description="调整死区与缩减形状、加速手感及滤波。">
 {posture&&<p className="hint">姿态模式使用角度触发，以下二维响应与滤波不参与输出。</p>}
 {passthrough&&<p className="hint">直接穿透中：保留以下设置，但不应用。</p>}
 <fieldset disabled={posture||passthrough||!capable||mode==='关闭'}>
 <h3>二维整形</h3><Choice label="二维整形方式" disabled={posture||passthrough||!capable||mode==='关闭'} value={a.shape} options={['Circular','Elliptical','Per Axis']} onChange={v=>set('shape',v)}/>
 <p className="hint">整形方式决定下方死区与缩减的形状。</p>
 {a.shape==='Circular'?<><NumberField label="圆形死区" value={a.deadH} min={0} max={2000} unit="°/s" onChange={v=>ws.edit(d=>{d.aim[m].deadH=v;d.aim[m].deadV=v})}/><NumberField label="缩减结束角速度" value={a.endH} min={0} max={2000} unit="°/s" onChange={v=>ws.edit(d=>{d.aim[m].endH=v;d.aim[m].endV=v})}/></>:<div className="aim-fields">{number('deadH','水平死区')}{number('deadV','垂直死区')}{number('endH','水平缩减结束')}{number('endV','垂直缩减结束')}</div>}
 <p className="hint">缩减结束为0表示关闭，否则必须高于死区。Elliptical 的两轴缩减需同时开启或关闭。</p>
 <h3>加速</h3><label className="acceleration-toggle"><input type="checkbox" aria-label="启用陀螺仪加速" checked={a.curve!=='Off'} onChange={e=>ws.edit(d=>{d.aim[m].curve=e.target.checked?'Linear':'Off';if(e.target.checked){if(d.aim[m].accelGain===1)d.aim[m].accelGain=2}})}/>启用加速</label>{a.curve!=='Off'&&<><GyroAcceleration value={a} onChange={v=>ws.edit(d=>{d.aim[m]=v})}/>{number('accelMin','加速起始角速度',0,a.accelMax-1)}{number('accelMax','加速结束角速度',a.accelMin+1)}{number('accelGain','最大加速倍率',1,16,'倍',.1)}</>}
 <h3>滤波</h3><FilterTuning ws={ws} disabled={posture||passthrough||!capable||mode==='关闭'}/>
 </fieldset><p className="hint">{realBackend?"当前参数保存到正式 Profile；不改变 Core 默认值。":"数值仅存入原型 Profile，生产滤波默认参数不变。"}</p>
 </Section></details></aside></div></>;
}

