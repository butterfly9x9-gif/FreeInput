import {defaultFlickTuning,type FlickTuning} from './flickTuning';
import './flick-settings.css';
export function FlickSettings({value,onChange,speedOnly=false}:{value?:FlickTuning;onChange:(v:FlickTuning)=>void;speedOnly?:boolean}){
 const v=value??defaultFlickTuning();
 const field=(key:Exclude<keyof FlickTuning,'snapOnly'>,label:string,min:number,max:number,unit:string,help:string)=><label className="flick-setting" key={key}><span>{label}<output>{v[key]}{unit}</output></span><input type="range" aria-label={label} min={min} max={max} step={key==='releaseSpeed'?.1:1} value={v[key]} onChange={e=>onChange({...v,[key]:Number(e.target.value)})}/><small>{help}</small></label>;
 return <div className="flick-settings"><h3>{speedOnly||v.snapOnly?'单 Flick 设置':'FlickStick 设置'}</h3>
 <details><summary>平滑</summary>{field('snap','快速转向紧凑度',0,100,'%','越高越迅速；100% 立即转向。总转向角不变。')}
 {!speedOnly&&!v.snapOnly&&<>{field('sweep','扫动紧实度',0,100,'%','控制沿外圈改变方向的响应。')}{field('releaseSpeed','释放抑制速度',0,10,' u/s','回中越快越抑制意外扫动；0 关闭。')}</>}</details>
 {!speedOnly&&<details><summary>转向范围</summary>{field('inner','内部死区',0,v.outer-1,'%','离开此范围触发转向，回到此范围后重新触发。')}{field('outer','外部死区',v.inner+1,100,'%','达到此范围使用最大转向响应速度。')}</details>}
 </div>;
}
