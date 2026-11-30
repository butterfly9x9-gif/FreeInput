// Serializes writes; each queued operation obtains the revision at execution time.
export class SaveQueue {
 private tail:Promise<unknown>=Promise.resolve();
 private revisions=new Map<string,string|null>();
 enqueue<T>(operation:()=>Promise<T>):Promise<T>{
  const task=this.tail.catch(()=>{}).then(operation);this.tail=task;return task;
 }
 run<T extends {revision:string}>(key:string,revision:string|null,write:(revision:string|null)=>Promise<T>):Promise<T>{
  return this.enqueue(async()=>{const result=await write(this.revisions.has(key)?this.revisions.get(key)!:revision);this.revisions.set(key,result.revision);return result});
 }
}
export type AutoSaveState='off'|'saved'|'waiting'|'saving'|'invalid'|'offline'|'error'|'paused';

export function debounceSave(save:()=>void,delay=800,schedule=globalThis.setTimeout,cancel=globalThis.clearTimeout){const timer=schedule(save,delay);return()=>cancel(timer)}
