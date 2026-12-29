import {resolvePair,migrateLegacyInputDraft} from './controlLayouts';
import {MonitorRecovery} from './monitorRecovery';
import {inputControls} from './model';
import {inputConversionRows} from './inputConversion';
import {SaveQueue,debounceSave,type AutoSaveState} from './autosave';
import {useAutoSaveSetting} from './settings';
import {readRecovery,writeRecovery} from './draftRecovery';
import {type CalibrationStatus} from './GyroCalibrationStatus';
import {publishOutputSnapshot} from './OutputMonitor';
import {ensureProfileDevice} from './profileDevice';
import {presentInput,type InputControl,type Telemetry} from './inputPresentation';
import {publishInputSnapshot} from './InputMonitor';
import {useEffect,useRef,useState} from 'react';
import {request} from '../bridge';
import {devices,initial,parseDraft,validate,type Draft} from './model';
export {realBackend} from './runtimeMode';
type Device={ClutchControls?:{id:string;label:string;kind:string;unipolar:boolean}[];Key:string;Id:string;Driver:string;Raw:string;PhysicalId:string;Fields:unknown[];Controls:InputControl[]};
type Entry={id:string;revision:string;document:{draft:Draft;deviceKey:string;profilePath:string}};
export type Session={sessionId?:string;lastError?:string;calibration?:CalibrationStatus;outputName?:string;accelRejected?:boolean;accelVerified?:boolean;deviceKey?:string;input?:Telemetry;state:string;appliedRevision?:string;log:string[];exitCode?:number};
export function useRealWorkspace(){
 const [recovery]=useState(()=>{try{return readRecovery(localStorage)}catch{return null}});
 const [draft,setDraft]=useState<Draft>(()=>recovery?.draft??({...structuredClone(initial),buttons:{},gyroEnabled:false,routes:{...structuredClone(initial.routes),touch:{}},name:'新配置'}));
 const [inputCatalog,setInputCatalog]=useState('');
 const [library,setLibrary]=useState<Entry[]>([]),[online,setOnline]=useState<string[]>([]),[selectedDevice,setSelectedDevice]=useState<string|null>(null);
 const [id,setId]=useState<string>(()=>recovery?.id??crypto.randomUUID()),[revision,setRevision]=useState<string|null>(recovery?.revision??null),[saved,setSaved]=useState(()=>recovery?.saved??JSON.stringify(draft));
 const [feedback,setFeedback]=useState(false);
 const [autoSavePaused,setAutoSavePaused]=useState(recovery?.autoSavePaused===true);
 const autoSavePausedRef=useRef(autoSavePaused);autoSavePausedRef.current=autoSavePaused;
 const deleting=useRef(new Map<string,{revision:string}>()),deleted=useRef(new Set<string>());
 const [available,setAvailable]=useState(false),[notice,setNotice]=useState('正在连接 FreeInput 应用服务…'),[busy,setBusy]=useState(false),[session,setSession]=useState<Session>({state:'idle',log:[]});
 const sessionRef=useRef(session);sessionRef.current=session;
 const [launching,setLaunching]=useState(false);const launchingRef=useRef(false);
 const {autoSave,setAutoSave}=useAutoSaveSetting(setNotice);
 const [autoSaveState,setAutoSaveState]=useState<AutoSaveState>('saved');
 const epoch=useRef(0),queue=useRef(new SaveQueue()),mounted=useRef(true),saveCount=useRef(0);
 const latest=useRef({id,revision,draft,selectedDevice,saved,epoch:epoch.current});latest.current={id,revision,draft,selectedDevice,saved,epoch:epoch.current};
 useEffect(()=>{mounted.current=true;return()=>{mounted.current=false}},[]);
 const failedSave=useRef<string|null>(null),invalidNotice=useRef<string|null>(null);
 const recoveryFailure=useRef(false);
 useEffect(()=>{try{writeRecovery(localStorage,{id,revision,draft,saved,autoSavePaused});recoveryFailure.current=false}catch{if(!recoveryFailure.current){setNotice('草稿恢复副本保存失败，请手动保存配置。');recoveryFailure.current=true}}},[id,revision,draft,saved,autoSavePaused]);
 const busyRef=useRef(busy);busyRef.current=busy||launching;
 const savedRef=useRef(saved);savedRef.current=saved;
 const observedCapabilities=useRef(new Map<string,{gyro:boolean;accel:boolean;touch:boolean}>());
 const preferredSource=useRef<string|null>(recovery?.draft.device??null);
 const selected=useRef<string|null>(null);selected.current=selectedDevice;
 const monitorRecovery=useRef(new MonitorRecovery());
 const loadProfiles=async()=>{const rows=(await request<Entry[]>('service.profiles',{},60000)).filter(row=>!deleted.current.has(row.id));for(const row of rows)ensureProfileDevice(row.document.draft);setLibrary(rows);return rows};
 useEffect(()=>{let live=true,active=false;let inspectingInput:string|null=null;
 const inspectInput=(event:Event)=>{inspectingInput=(event as CustomEvent<string|null>).detail};window.addEventListener('mapper:inspect-input',inspectInput);
 const controller=new AbortController();
 const tick=async()=>{if(active)return;active=true;try{
 const rows=await request<Device[]>('service.devices',{},60000,controller.signal);if(!live)return;
 for(const key of observedCapabilities.current.keys())if(!rows.some(d=>d.Key===key))observedCapabilities.current.delete(key);
 for(const d of rows){const observed=observedCapabilities.current.get(d.Key);const sony=d.Driver.startsWith('ps'),sw=d.Driver.startsWith('switch')||d.Driver==='joycon-pair',xbox=d.Driver==='native-state'||d.Driver.startsWith('xbox');const definition={clutchControls:d.ClutchControls,controls:d.Controls,id:d.Key,name:d.Driver.includes('dualsense-edge')?'DualSense Edge':d.Driver==='native-state'?'Xbox Controller':d.Driver==='ps4-hid'?'DualShock 4':d.Driver==='switch-joycon-left-bt'?'Joy-Con (L)':d.Driver==='switch-joycon-right-bt'?'Joy-Con (R)':d.Driver,sub:`${/bus=(\S+)/.exec(d.Raw)?.[1]??'未知连接'} · ${d.Id}`,layout:sony?'sony':sw?'switch':xbox?'xbox':'generic',family:sony?'sony':sw?'switch':xbox?'xbox':'generic',visualModel:d.Driver.includes('dualsense-edge')?'dualsense-edge':d.Driver.startsWith('ps4')?'dualshock-4':d.Driver.startsWith('ps5')?'dualsense':d.Driver.includes('joycon')?'joy-con':xbox?'xbox-one':'',gyro:observed?.gyro??/ gyro=1 /.test(d.Raw),accel:observed?.accel??/ accel=1 /.test(d.Raw),touch:observed?.touch??/ touch_contacts=[1-9]/.test(d.Raw),back:d.Driver.includes('dualsense-edge')};const i=devices.findIndex(x=>x.id===d.Key);if(i<0)devices.push(definition);else devices[i]=definition;}
 setInputCatalog(rows.map(d=>d.Key+':'+JSON.stringify(d.Controls)).join('|'));
 setOnline(rows.map(d=>d.Key));const current=rows.some(d=>d.Key===selected.current)?selected.current:preferredSource.current?rows.find(d=>d.Key===preferredSource.current)?.Key??null:rows.length===1?rows[0].Key:null;
 const previousDevice=selected.current;selected.current=current;setSelectedDevice(current);if(current!==previousDevice){publishInputSnapshot(null);publishOutputSnapshot();if(current)setNotice("已连接实体手柄，正在更新输入监看。")}if(!current){publishInputSnapshot(null);publishOutputSnapshot();setNotice(rows.length?'请选择实体手柄。':'尚未连接手柄；仍可编辑配置。')}if(current)setDraft(d=>{if(d.device===current){const device=devices.find(v=>v.id===current);return device?migrateLegacyInputDraft(d,device):d;}const next={...d,device:current};if(JSON.stringify(d)===savedRef.current)setSaved(JSON.stringify(next));return next});
 setAvailable(true);
 }catch(e){if(live){setAvailable(false);setNotice(String(e));}}finally{active=false}};
 request('service.capabilities',{},60000,controller.signal).then(()=>loadProfiles()).then(()=>{if(live){setNotice('真实应用服务已连接；选择来源后可保存、编译和启动');void tick();}}).catch(e=>live&&setNotice(String(e)));
 let monitorPending=false,monitorFailureReported=false,recoveryStoppedReported=false;const automaticMonitor=!new URLSearchParams(location.search).has("live-test");
 let statusPending=false;const statusTimer=setInterval(async()=>{if(statusPending)return;statusPending=true;try{const st=await request<Session>('service.status',{},4000,controller.signal);if(!live)return;
 const monitorTarget=inspectingInput??selected.current;
 if(automaticMonitor&&!busyRef.current&&!monitorPending&&monitorRecovery.current.shouldStart(monitorTarget,st,Date.now())&&monitorTarget){
 const monitorDevice=monitorTarget;monitorPending=true;void request<Session>('service.monitor',{deviceKey:monitorDevice},60000,controller.signal).then(result=>{if(live&&selected.current===monitorDevice&&!result.deviceKey){selected.current=null;setSelectedDevice(null);publishInputSnapshot(null);publishOutputSnapshot();setNotice('尚未连接手柄；仍可编辑配置。')}}).catch(e=>{monitorRecovery.current.failure(Date.now());if(live&&selected.current)setNotice('输入监看无法启动：'+String(e)+(monitorRecovery.current.blocked?'；自动重试已停止，请查看诊断后点击重新连接输入。':''))}).finally(()=>{monitorPending=false});
 }
 if(st.state==='exited'&&(st.exitCode??0)!==0&&!monitorFailureReported){monitorFailureReported=true;setNotice((st.outputName?'映射会话':'输入监看')+'已停止（退出码 '+st.exitCode+'）。'+(st.lastError??'请查看诊断。'))}if(st.state==='preview'||st.state==='running')monitorFailureReported=false;
 if(!monitorRecovery.current.blocked)recoveryStoppedReported=false;
 if(st.state==='exited'&&!st.outputName&&monitorRecovery.current.count>=MonitorRecovery.limit&&!recoveryStoppedReported){recoveryStoppedReported=true;setNotice('输入初始化连续失败，已停止自动重试。请查看诊断，处理后点击“重新连接输入”。')}
 setSession(previous=>previous.state===st.state&&previous.sessionId===st.sessionId&&previous.appliedRevision===st.appliedRevision&&previous.deviceKey===st.deviceKey&&previous.exitCode===st.exitCode&&previous.lastError===st.lastError&&previous.accelRejected===st.accelRejected&&previous.accelVerified===st.accelVerified&&JSON.stringify(previous.calibration)===JSON.stringify(st.calibration)?previous:st);publishOutputSnapshot(st.state==='running'?st.input?.output:undefined,st.outputName);const u=st.input,dev=devices.find(x=>x.id===st.deviceKey);
 if(u&&dev&&st.deviceKey===selected.current){
 if(u.gyroSupported!==undefined){const caps={gyro:u.gyroSupported,accel:!!u.accelSupported,touch:u.touches.length>0};observedCapabilities.current.set(dev.id,caps);Object.assign(dev,caps);}
 const display=[...inputControls(dev)];for(const key of new Set([...Object.keys(latest.current.draft.buttons),...Object.keys(latest.current.draft.stickDirections??{}),...Object.keys(latest.current.draft.stickRings??{})]))if(!display.some(c=>c.id===key)){const pair=resolvePair(key,dev.controls??[]);if(pair)display.push(pair)}
 publishInputSnapshot(presentInput(st.deviceKey!,display,{...u,accelRejected:st.accelRejected||u.accelRejected,accelVerified:st.accelVerified||u.accelVerified}));
 }else {publishInputSnapshot(null);publishOutputSnapshot();}
 }catch(e){if(live){publishInputSnapshot(null);publishOutputSnapshot();setNotice('输入状态更新失败：'+String(e));}}finally{statusPending=false}},50);
 const refresh=()=>{void loadProfiles()};window.addEventListener('mapper:profiles-changed',refresh);
 const timer=setInterval(tick,5000);return()=>{window.removeEventListener('mapper:inspect-input',inspectInput);window.removeEventListener('mapper:profiles-changed',refresh);clearInterval(statusTimer);publishInputSnapshot(null);publishOutputSnapshot();live=false;controller.abort();clearInterval(timer)};
 },[]);
 function updateDraft(value:Draft|((d:Draft)=>Draft)){setDraft(d=>{const next=typeof value==='function'?value(d):value;if(JSON.stringify(next)!==JSON.stringify(d)){autoSavePausedRef.current=false;setAutoSavePaused(false)}return next})}
 function edit(fn:(d:Draft)=>void){updateDraft(d=>{const n=structuredClone(d);fn(n);return n})}
 async function save(automatic=false){
 const snapshot=latest.current;
 if(deleting.current.has(snapshot.id)||deleted.current.has(snapshot.id)||automatic&&autoSavePausedRef.current)return false;
 const version=snapshot.epoch,key=snapshot.id+':'+version;
 const isCurrent=()=>mounted.current&&epoch.current===version&&latest.current.id===snapshot.id&&!deleting.current.has(snapshot.id)&&!deleted.current.has(snapshot.id);
 if(!snapshot.selectedDevice){if(!automatic)setNotice('保存配置需要选择在线来源，以核验真实输入字段。');return false;}
 const inputDevice=devices.find(d=>d.id===snapshot.selectedDevice);
 if(inputDevice?.controls?.length===0){setAutoSaveState('waiting');if(!automatic)setNotice('正在读取设备控件，请等待输入监看就绪。');return false;}
 if(inputDevice&&inputConversionRows(snapshot.draft,inputDevice).length){setAutoSaveState('invalid');if(!automatic)setNotice('当前设备缺少配置中的输入，请在工作台点击“处理不兼容输入”选择替换或删除。');return false;}
 const errors=validate(snapshot.draft);if(errors.length){setAutoSaveState('invalid');if(!automatic)setNotice('请先补全配置：'+errors.join('；'));return false;}
 if(!automatic){autoSavePausedRef.current=false;setAutoSavePaused(false)}
 saveCount.current++;setBusy(true);setAutoSaveState('saving');
 try {
 const result=await queue.current.run(key,snapshot.revision,async revision=>{
 if(!isCurrent())throw new Error('SAVE_SUPERSEDED');
 const result=await request<Entry>('service.save',{id:snapshot.id,revision,draft:snapshot.draft,deviceKey:snapshot.selectedDevice},60000);
 const deletion=deleting.current.get(snapshot.id);if(deletion)deletion.revision=result.revision;
 return result;
 });
 if(mounted.current&&!deleted.current.has(result.id)&&!deleting.current.has(result.id))setLibrary(rows=>[...rows.filter(x=>x.id!==result.id),result]);
 if(isCurrent()){
 failedSave.current=null;setRevision(result.revision);setSaved(JSON.stringify(snapshot.draft));
 latest.current={...latest.current,revision:result.revision,saved:JSON.stringify(snapshot.draft)};
 setAutoSaveState('saved');
 if(sessionRef.current.state==='running'&&!launchingRef.current&&JSON.stringify(latest.current.draft)===JSON.stringify(snapshot.draft)){
 const applied=await request<Session&{cancelled?:boolean;draft?:Draft;feedback?:boolean}>('service.apply',{id:result.id,revision:result.revision,feedback},60000);
 if(applied.cancelled){if(isCurrent()&&applied.draft){const prior=applied.draft;selected.current=applied.deviceKey??null;setSelectedDevice(applied.deviceKey??null);setFeedback(applied.feedback??false);updateDraft(prior)}setNotice('已取消更换，原映射继续运行');}
 else{setSession(applied);setNotice(applied.state==='running'?'修改已生效':'正在准备新映射…');}
 }else if(!automatic)setNotice('配置已保存并编译通过');
 }
 return isCurrent()?result:false;
 }catch(e){if(isCurrent()){failedSave.current=JSON.stringify(snapshot);setNotice((latest.current.saved===JSON.stringify(snapshot.draft)?'配置已保存，但应用失败：':'保存失败：')+String(e));setAutoSaveState('error')}return false}
 finally{saveCount.current--;if(mounted.current)setBusy(saveCount.current>0)}
 }
 const draftText=JSON.stringify(draft);
 useEffect(()=>{
 if(!autoSave){failedSave.current=null;setAutoSaveState('off');return}
 if(autoSavePaused){setAutoSaveState('paused');return}
 if(deleting.current.has(id)||deleted.current.has(id))return;
 if(draftText===saved){setAutoSaveState('saved');return}
 const errors=validate(draft);
 if(errors.length){setAutoSaveState('invalid');if(sessionRef.current.state!=='running')return;return debounceSave(()=>{if(invalidNotice.current!==draftText){invalidNotice.current=draftText;setNotice('原映射继续运行，补全后自动替换：'+errors.join('；'))}})}
 invalidNotice.current=null;
 if(!available||!selectedDevice){failedSave.current=null;setAutoSaveState('offline');return}
 const currentInput=devices.find(d=>d.id===selectedDevice);
 if(currentInput?.controls?.length===0){failedSave.current=null;setAutoSaveState('waiting');return}
 if(currentInput&&inputConversionRows(draft,currentInput).length){setAutoSaveState('invalid');return}
 if(busy||launching)return;
 if(failedSave.current===JSON.stringify(latest.current)){setAutoSaveState('error');return}
 setAutoSaveState('waiting');return debounceSave(()=>{void save(true)});
 // Failed writes retry only after an edit, reconnect, setting change, or explicit save.
 },[autoSave,autoSavePaused,id,draftText,saved,available,selectedDevice,busy,launching,inputCatalog]);
 function replace(next:Draft,name=next.name){if(JSON.stringify(draft)!==saved&&!confirm('放弃未保存修改并创建新草稿？'))return false;epoch.current++;setAutoSavePaused(false);ensureProfileDevice(next);setDraft({...structuredClone(next),name});setId(crypto.randomUUID());setRevision(null);setSaved('');return true}
 function selectProfile(key:string){if(deleting.current.has(key)||deleted.current.has(key))return;const p=library.find(x=>x.id===key);if(!p)return;if(JSON.stringify(draft)!==saved&&!confirm('放弃未保存修改并加载所选配置？'))return;try{const next=parseDraft(JSON.stringify({schema:'mapper-ux-demo/2.1',draft:p.document.draft}));epoch.current++;setAutoSavePaused(false);ensureProfileDevice(next);preferredSource.current=p.document.deviceKey;selected.current=online.includes(p.document.deviceKey)?p.document.deviceKey:null;setSelectedDevice(selected.current);publishInputSnapshot(null);publishOutputSnapshot();setDraft(next);setId(p.id);setRevision(p.revision);setSaved(JSON.stringify(next));setNotice('已打开配置“'+next.name+'”'+(selected.current?'':'；原设备离线，配置可继续编辑。'));}catch(e){setNotice('打开配置失败：'+String(e))}}

 async function deleteProfile(key:string){
 const p=library.find(x=>x.id===key);
 if(!p||deleting.current.has(key)||deleted.current.has(key)||!confirm('删除配置“'+p.document.draft.name+'”？当前运行快照不会改变。'))return;
 // Invalidate synchronously: queued writes must not reach Host after this intent.
 const deletion={revision:latest.current.id===key?latest.current.revision??p.revision:p.revision};deleting.current.set(key,deletion);
 if(latest.current.id===key)epoch.current++;
 saveCount.current++;setBusy(true);
 try{
 await queue.current.enqueue(()=>request('service.delete',{id:key,revision:deletion.revision},60000));
 deleted.current.add(key);
 if(mounted.current){
 setLibrary(rows=>rows.filter(row=>row.id!==key));
 const retainedCurrent=latest.current.id===key;let recoveryWarning='';
 if(retainedCurrent){
 const nextId=crypto.randomUUID();epoch.current++;
 latest.current={...latest.current,id:nextId,revision:null,saved:'',epoch:epoch.current};
 autoSavePausedRef.current=true;setId(nextId);setRevision(null);setSaved('');setAutoSavePaused(true);setAutoSaveState('paused');
 // Preserve the explicit-delete pause across a page reload, too.
 try{writeRecovery(localStorage,{id:nextId,revision:null,saved:'',draft:latest.current.draft,autoSavePaused:true})}catch{recoveryWarning=' 草稿恢复副本保存失败，请手动保存配置。'}
 }
 setNotice((retainedCurrent?'配置已删除；草稿尚未保存。编辑草稿或点击保存后才会创建新配置。':'配置已删除；当前打开的配置和运行快照保持不变。')+recoveryWarning);
 }
 try{await loadProfiles()}catch(e){if(mounted.current)setNotice('配置已删除，但配置库刷新失败：'+String(e))}
 }catch(e){if(mounted.current){
 // An already-dispatched save may have finished before the failed delete.
 if(latest.current.id===key){setRevision(deletion.revision);latest.current={...latest.current,revision:deletion.revision}}
 setNotice('删除失败：'+String(e));
 }}finally{deleting.current.delete(key);saveCount.current--;if(mounted.current)setBusy(saveCount.current>0)}
 }

 return {autoSave,setAutoSave,autoSaveState,recalibrate:async()=>{try{setSession(await request<Session>('service.session.recalibrate',{},10000));setNotice('已请求重新校准，请将手柄放稳并保持静止。')}catch(e){setNotice('重新校准失败：'+String(e))}},deleteProfile,feedback,setFeedback,draft,setDraft:updateDraft,edit,save:()=>save(),replace,library:library.map(x=>({id:x.id,draft:x.document.draft})),id,selectProfile,selectedDevice,selectDevice:(key:string)=>{if(online.includes(key)){preferredSource.current=key;publishInputSnapshot(null);publishOutputSnapshot();selected.current=key;setSelectedDevice(key);edit(d=>{d.device=key})}},online,simulateDevices:()=>{},available,setAvailable,dirty:JSON.stringify(draft)!==saved,applied:session.state==='running'&&session.appliedRevision===revision&&JSON.stringify(draft)===saved,notice,setNotice,errors:validate(draft),busy,session,
 preview:async()=>{if(!selectedDevice)return;try{setSession(await request<Session>('service.preview',{deviceKey:selectedDevice},60000));setNotice('已开始真实输入监看；此会话不创建任何输出。')}catch(e){setNotice(String(e))}},
 retryMonitor:async()=>{setBusy(true);try{await request("service.reconnect",{deviceKey:selectedDevice},30000);monitorRecovery.current.reset();setNotice("正在重新连接输入…")}catch(e){setNotice(String(e))}finally{setBusy(false)}},stop:async()=>{monitorRecovery.current.reset();setBusy(true);try{setSession(await request<Session>('service.stop',{},30000));setNotice('映射已停止，输入监看继续')}catch(e){setNotice(String(e))}finally{setBusy(false)}},
 launching,
 apply:async()=>{
  if(launchingRef.current||session.state==='running')return;
  launchingRef.current=true;busyRef.current=true;setLaunching(true);
  const applyEpoch=epoch.current,snapshot=latest.current,body=JSON.stringify(snapshot.draft);
  try{
   // Reuse only the exact saved source/profile revision. Host still validates
   // profile hashes, environment and integration files on every actual launch.
   const cached=body===snapshot.saved&&library.find(p=>p.id===snapshot.id&&p.revision===snapshot.revision&&p.document.deviceKey===snapshot.selectedDevice&&JSON.stringify(p.document.draft)===body);
   const result=cached||await save();
   if(!result)return;
   if(epoch.current!==applyEpoch||JSON.stringify(latest.current.draft)!==body){setNotice('配置已更改，请确认当前配置后重新应用。');return}
     const started=await request<Session&{cancelled?:boolean;draft?:Draft;feedback?:boolean}>('service.start',{id:result.id,revision:result.revision,feedback},300000);
     if(started.cancelled){if(started.draft){selected.current=started.deviceKey??null;setSelectedDevice(started.deviceKey??null);setFeedback(started.feedback??false);updateDraft(started.draft)}setNotice('已取消更换，保留原来的选择');return;}
     setSession(started);
   setNotice(result.document.draft.gyroEnabled?'已提交启动请求；可直接使用手柄，如需改善漂移，请将手柄放稳或重新静止校准。':'已提交启动请求，正在等待映射就绪。');
  }catch(e){setNotice(String(e).includes('USER_CANCELLED')?'已取消启动。':String(e))}
  finally{launchingRef.current=false;setLaunching(false)}
 }};
}

