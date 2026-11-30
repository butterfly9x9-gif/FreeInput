import {useState} from 'react';
import {NumberField} from './controls';
import './curve-bend.css';
export function CurveBend({labels,bends,onChange}:{labels:string[];bends:(number|undefined)[];onChange:(start:number,end:number,value:number)=>void}){
 const [range,setRange]=useState<[number,number]>([0,labels.length-1]);
 const start=Math.min(range[0],labels.length-2),end=Math.max(start+1,Math.min(range[1],labels.length-1));
 const value=bends[start]??0,mixed=bends.slice(start,end).some(b=>(b??0)!==value);
 return <div className="curve-bend">
 <div className="bend-endpoints"><label>区间起点<select aria-label="弯曲区间起点" value={start} onChange={e=>setRange([+e.target.value,Math.max(end,+e.target.value+1)])}>{labels.slice(0,-1).map((label,i)=><option value={i} key={i}>{label}</option>)}</select></label>
 <label>区间终点<select aria-label="弯曲区间终点" value={end} onChange={e=>setRange([start,+e.target.value])}>{labels.map((label,i)=>i>start&&<option value={i} key={i}>{label}</option>)}</select></label></div>
 <NumberField label={mixed?'弯曲程度（混合）':'弯曲程度'} value={value} min={-100} max={100} step={1} onChange={v=>onChange(start,end,v)}/>
 <div className="bend-scale"><span>更早上升</span><button type="button" onClick={()=>onChange(start,end,0)}>0 · 直线</button><span>更晚上升</span></div>
 <p className="hint">{mixed?'各段弯曲值不同，当前显示首段值；修改后统一应用。':''}所选区间内各段分别应用弯曲，保留全部控制点及区间外曲线。0 将区间内各段还原为直线。</p></div>;
}
