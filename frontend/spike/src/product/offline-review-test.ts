import {request} from '../bridge';
const wait=(ms:number)=>new Promise(r=>setTimeout(r,ms));
async function run(){const checks:{name:string;pass:boolean}[]=[];try{
 await wait(1500);
 const devices=await request<unknown[]>('service.devices',{},60000);
 if(devices.length)throw Error('Offline test requires no physical controller; no device was modified');
 const preview=await request<{deviceKey:string|null;state:string}>('service.monitor',{deviceKey:'disconnected-verification-device'},60000);
 checks.push({name:'offline preview is a normal response',pass:preview.deviceKey===null&&preview.state==='idle'});
 await wait(1000);
 checks.push({name:'no-controller message',pass:document.body.textContent!.includes('尚未连接手柄')});
 checks.push({name:'no offline error toast',pass:!document.body.textContent!.includes('DEVICE_OFFLINE')&&!document.body.textContent!.includes('输入监看无法启动')});
 await request('test.capture',{name:'offline-production-service'});
 await request('test.complete',{suite:'offline-production-service',checks});
 }catch(e){await request('test.complete',{suite:'offline-production-service',checks:[...checks,{name:String(e),pass:false}]})}
 await request('test.close');}
void run();
