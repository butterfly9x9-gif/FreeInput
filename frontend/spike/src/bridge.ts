type Status = {state:string;detail:string;appSha256:string;probeMs:number;hardwareAccess:false;liveSessionStatus:false};
type Methods = {'app.status':Status;'bridge.ping':{monotonicMs:number;protocol:number};'status.subscribe':{intervalMs:number;source:string};'status.unsubscribe':{unsubscribed:boolean};'ui.ready':{ready:boolean}};
type WebView={postMessage:(data:unknown)=>void;addEventListener:(name:'message',fn:(e:MessageEvent)=>void)=>void};
declare global {interface Window {chrome?:{webview?:WebView}}}
const transport=window.chrome?.webview;
const pending=new Map<string,{resolve:(x:unknown)=>void;reject:(e:Error)=>void;cleanup:()=>void}>();
const listeners=new Set<(data:unknown)=>void>();
transport?.addEventListener('message',({data})=>{
 if(data?.v!==1)return;
 if(data.kind==='event'&&data.name==='host.status'){listeners.forEach(fn=>fn(data.data));return;}
 if(typeof data.id!=='string'||typeof data.ok!=='boolean')return;
 const request=pending.get(data.id);if(!request)return;pending.delete(data.id);request.cleanup();
 if(data.ok)request.resolve(data.result);else request.reject(new Error(data.error?.message??'原生请求失败'));
});
export function request<T>(method:string,params:Record<string,unknown>={},timeout=6000,signal?:AbortSignal):Promise<T>{
 return new Promise((resolve,reject)=>{
  if(!transport){reject(new Error('请通过独立桌面入口打开；浏览器没有原生通信能力。'));return;}
  const id=crypto.randomUUID();
  const cancel=()=>{pending.delete(id);cleanup();transport.postMessage({v:1,id:crypto.randomUUID(),method:'cancel',params:{id}});reject(new Error(signal?.aborted?'CANCELLED':'TIMEOUT'));};
  const timer=setTimeout(cancel,timeout);const cleanup=()=>{clearTimeout(timer);signal?.removeEventListener('abort',cancel);};
  pending.set(id,{resolve:x=>resolve(x as T),reject,cleanup});signal?.addEventListener('abort',cancel,{once:true});
  if(signal?.aborted){cancel();return;}
  transport.postMessage({v:1,id,method,params});
 });
}
export const call=<M extends keyof Methods>(method:M,signal?:AbortSignal)=>request<Methods[M]>(method,{},6000,signal);
export function subscribe(fn:(data:unknown)=>void){listeners.add(fn);return()=>{listeners.delete(fn);};}
window.addEventListener('pagehide',()=>{for(const p of pending.values()){p.cleanup();p.reject(new Error('PAGE_CLOSED'));}pending.clear();});
