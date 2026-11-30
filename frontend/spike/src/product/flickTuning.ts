export type FlickTuning={snapOnly?:boolean;snap:number;sweep:number;releaseSpeed:number;inner:number;outer:number};
export const defaultFlickTuning=():FlickTuning=>({snap:80,sweep:70,releaseSpeed:2.5,inner:50,outer:90});
export const validFlickTuning=(v:FlickTuning)=>!!v&&(v.snapOnly===undefined||typeof v.snapOnly==='boolean')&&[v.snap,v.sweep,v.releaseSpeed,v.inner,v.outer].every(Number.isFinite)&&v.snap>=0&&v.snap<=100&&v.sweep>=0&&v.sweep<=100&&v.releaseSpeed>=0&&v.releaseSpeed<=100&&v.inner>=0&&v.inner<v.outer&&v.outer<=100;
export const speedFromPercent=(p:number)=>10*(p/100)**2;
export const percentFromSpeed=(s:number)=>Math.min(100,Math.sqrt(s/10)*100);
