import {useEffect,useState} from 'react';
import type {Workspace} from './state';

export function Calibration360({ws}:{ws:Workspace}){
 const counts=ws.draft.counts360;
 const [text,setText]=useState(String(counts||''));
 useEffect(()=>setText(String(counts||'')),[counts]);
 return <div className="calibration360"><label>360° Counts<input aria-label="360° Counts" type="number" min="1" max="10000000" value={text} placeholder="填写游戏内转一圈所需 Counts"
   onChange={e=>{
     const input=e.currentTarget;setText(input.value);
     if(input.validity.valid&&Number.isFinite(input.valueAsNumber)){
       const value=input.valueAsNumber;ws.edit(d=>{d.counts360=value});
     }
   }}
   onBlur={()=>setText(String(counts||''))}/></label>
   <p className="hint">同一 Profile 的视角动作、触摸板与陀螺仪共享此标定。</p></div>;
}
