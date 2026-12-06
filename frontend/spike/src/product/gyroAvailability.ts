// UI capability/selection policy. Sensor detection belongs to the input consumer.
export const gyroModes=['关闭','穿透','简单','四元数','姿态'];
export function unavailableGyroModes(state:{gyro:boolean;accelSupported:boolean;accelRejected:boolean;accelVerified:boolean;imuSupported:boolean}):Record<string,string>{
 const reasons:Record<string,string>={};
 for(const mode of gyroModes){
  if(mode==='关闭')continue;
  if(!state.gyro){reasons[mode]='未检测到陀螺仪';continue;}
  if(mode!=='穿透'&&mode!=='四元数')continue;
  if(mode==='穿透'&&!state.imuSupported){reasons[mode]='输出不支持 IMU';continue;}
  if(!state.accelSupported)reasons[mode]='没有加速度计';
  else if(state.accelRejected)reasons[mode]='加速度计异常';
  else if(!state.accelVerified)reasons[mode]='加速度计检查中';
 }
 return reasons;
}
export function gyroOutputIssue(module:string,target:string,passthrough:boolean){
 if(!target)return '请选择陀螺仪的输出目标';
 if(module==='simple'&&target==='imu:virtual'&&!passthrough)return '简单模式不支持虚拟 IMU，请重新选择输出目标';
 return '';
}
