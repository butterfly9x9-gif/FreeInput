import {useEffect,useState} from 'react';
import type {Workspace} from './state';
export function Calibration360({ws}:{ws:Workspace}){
 const [text,setText]=useState(String(ws.draft.counts360||''));
 useEffect(()=>setText(String(ws.draft.counts360||'')),[ws.draft.counts360]);
 const value=Number(text),valid=text.trim()!==''&&Number.isFinite(value)&&value>0&&value<=10000000;
 return <div className="calibration360"><label>360° Counts<input aria-label="360° Counts" type="number" min="1" max="10000000" value={text} placeholder="填写游戏内转一圈所需 Counts" onChange={e=>setText(e.target.value)}/></label><button disabled={!valid} onClick={()=>{ws.edit(d=>{d.counts360=value});ws.setNotice('已确认共享360°标定，视角动作、触摸板与陀螺仪同步')}}>确认标定</button><p className="hint">{ws.draft.counts360?`已确认 ${ws.draft.counts360} Counts / 360°`:'尚未标定'} · 同一 Profile 的 视角动作、触摸板与陀螺仪共享；修改游戏内灵敏度后请重新标定。</p></div>;
}
