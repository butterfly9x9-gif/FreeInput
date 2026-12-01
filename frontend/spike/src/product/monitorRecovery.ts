// One bounded recovery budget per selected source. UI polling cannot create
// additional attempts; a healthy sustained stream or explicit retry can reset it.
export type MonitorState={state:string;deviceKey?:string;sessionId?:string;exitCode?:number;input?:unknown;outputName?:string};
export class MonitorRecovery {
 private target:string|null=null;private attempts=0;private next=0;private paused=false;private healthySince:number|null=null;private terminal='';
 static readonly limit=3;
 select(key:string|null){if(key!==this.target){this.target=key;this.reset()}}
 reset(){this.attempts=0;this.next=0;this.paused=false;this.healthySince=null;this.terminal=''}
 stop(){this.paused=true}
 get blocked(){return this.paused||this.attempts>=MonitorRecovery.limit}
 get count(){return this.attempts}
 failure(now:number){this.next=now+Math.min(15000,2000*2**Math.max(0,this.attempts-1));this.healthySince=null}
 shouldStart(key:string|null,state:MonitorState,now:number){
  this.select(key);if(!key||this.paused)return false;
  if(state.state==='preview'&&state.deviceKey===key&&state.input){
   this.healthySince??=now;
   if(now-this.healthySince>=10000){this.attempts=0;this.next=0}
   return false;
  }
  if(state.state!=='preview')this.healthySince=null;
  if(state.state==='running'||state.state==='starting'||(state.state==='waiting'&&state.outputName))return false;
  if(state.state==='waiting'&&state.deviceKey===key)return false;
  if(state.state==='exited'){
   const terminal=state.sessionId??`${state.deviceKey}:${state.exitCode}`;
   if(this.terminal!==terminal){this.terminal=terminal;this.failure(now)}
  }
  const eligible=state.state==='idle'||state.state==='exited'||((state.state==='preview'||state.state==='waiting')&&state.deviceKey!==key);
  if(!eligible||this.attempts>=MonitorRecovery.limit||now<this.next)return false;
  this.attempts++;return true;
 }
}
