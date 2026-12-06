import {createRequire} from 'node:module';
import assert from 'node:assert/strict';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild');
const result=await build({entryPoints:['frontend/spike/src/product/gyroAvailability.ts'],bundle:true,write:false,format:'esm',platform:'node'});
const {unavailableGyroModes,gyroOutputIssue}=await import('data:text/javascript;base64,'+Buffer.from(result.outputFiles[0].text).toString('base64'));
const state={gyro:true,accelSupported:true,accelRejected:false,accelVerified:false,imuSupported:true};
for(const variant of [state,{...state,accelRejected:true},{...state,accelSupported:false}]){
 const reasons=unavailableGyroModes(variant);
 assert.ok(reasons['四元数']);assert.ok(reasons['穿透']);
 assert.equal(reasons['简单'],undefined);assert.equal(reasons['姿态'],undefined);
}
assert.deepEqual(unavailableGyroModes({...state,accelVerified:true}),{});
assert.equal(unavailableGyroModes({...state,accelVerified:true,imuSupported:false})['穿透'],'输出不支持 IMU');
assert.equal(gyroOutputIssue('simple','mouse:move',false),'');
assert.match(gyroOutputIssue('simple','imu:virtual',false),/重新选择/);
assert.match(gyroOutputIssue('simple','',false),/请选择/);
assert.equal(gyroOutputIssue('simple','imu:virtual',true),'');
console.log('GYRO_AVAILABILITY_PASS: pending/rejected/absent acceleration, usable Simple mode, explicit target validation');
