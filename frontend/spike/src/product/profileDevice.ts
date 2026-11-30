import {devices,inputControls,names,type Draft} from './model';
// Offline presentation only. Discovery replaces this record with actual capabilities.
export function ensureProfileDevice(draft:Draft){
 if(devices.some(d=>d.id===draft.device))return;
 const driver=draft.device.split('|')[1]??'';
 const template=devices.find(d=>d.id===(driver.includes('dualsense-edge')?'dse':driver.startsWith('ps4')?'ds4':driver.startsWith('ps5')?'dualsense':driver.includes('joycon')?'joycon':driver.startsWith('switch')?'switch':driver==='native-state'||driver.startsWith('xbox')?'xbox':'generic'))!;
 const controls=inputControls(template).map(c=>({...c}));
 for(const stored of Object.keys(draft.buttons)){const id=/^(LS|RS)[XY]$/.test(stored)?stored.slice(0,2):stored;if(!controls.some(c=>c.id===id))controls.push({id,label:names[id]??id,kind:['LS','RS'].includes(id)?'stick':['L2','R2'].includes(id)?'trigger':'digital'});}
 devices.push({...template,id:draft.device,name:template.name+' · 离线配置',sub:'配置记录 · 等待原设备连接',gyro:false,accel:false,touch:false,controls});
}
