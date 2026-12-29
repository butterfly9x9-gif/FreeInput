import {NumberField,Choice} from './controls';
export type AxisMapping={curve?:import("./model").Point[];whole?:boolean;domain:'signed'|'unipolar';direction:1|-1;threshold:number;release:number;speed:number;component:'x'|'y';deadzone?:{inner:number;outer:number};range?:{start:number;end:number}};
export const defaultAxisMapping=():AxisMapping=>({domain:'signed',direction:1,threshold:50,release:45,speed:500,component:'x',range:{start:0,end:100}});
export function AxisMappingSettings({value:v,onChange,digital,motion,stick,oneWayOutput}:{value:AxisMapping;onChange:(v:AxisMapping)=>void;digital:boolean;motion:boolean;stick?:boolean;oneWayOutput?:boolean}){
 const range=v.range??{start:v.threshold,end:100};
 const whole=v.domain==='signed'&&(stick||motion)&&v.whole===true;
 return <section className="axis-range-settings">
 {v.domain==='signed'&&(stick||motion)&&<Choice label="映射方式" value={whole?'整个双向轴':'指定范围'} options={['整个双向轴','指定范围']} onChange={m=>onChange({...v,whole:m==='整个双向轴'})}/>}
 {!whole&&<><h3>生效范围</h3>
 <div className="axis-range-fields">
 <NumberField slider={false} label="范围起点" value={range.start} min={v.domain==='unipolar'?0:-100} max={100} unit="%" onChange={start=>{if(start!==range.end)onChange({...v,range:{...range,start}})}}/>
 <NumberField slider={false} label="范围终点" value={range.end} min={v.domain==='unipolar'?0:-100} max={100} unit="%" onChange={end=>{if(end!==range.start)onChange({...v,range:{...range,end}})}}/>
 </div>
 <p className="hint">范围使用死区处理后的数值，起点不触发，终点触发。{v.domain==='unipolar'?'0% 是松开位置，100% 是完全按下。':'0% 是中点，负值与正值代表轴的两个方向。'}{digital?'进入范围时按下，离开时释放。':'从范围起点到终点，输出从零增加至完整行程。'}</p>
 </>}
 {whole?<><Choice label={stick?'摇杆方向':'鼠标方向'} value={v.component==='x'?'水平':'垂直'} options={['水平','垂直']} onChange={c=>onChange({...v,component:c==='水平'?'x':'y'})}/><Choice label="方向" value={v.direction===1?'正常':'反转'} options={['正常','反转']} onChange={d=>onChange({...v,direction:d==='正常'?1:-1})}/></>:stick?<Choice label="摇杆输出方向" value={v.component==='x'?(v.direction===1?'向右':'向左'):(v.direction===1?'向下':'向上')} options={['向左','向右','向上','向下']} onChange={d=>onChange({...v,component:['向左','向右'].includes(d)?'x':'y',direction:['向左','向上'].includes(d)?-1:1})}/>:!digital&&!oneWayOutput&&<Choice label="输出方向" value={v.direction===1?'正向':'反向'} options={['正向','反向']} onChange={direction=>onChange({...v,direction:direction==='正向'?1:-1})}/>}
 {motion&&!whole&&<><Choice label="鼠标方向" value={v.component==='x'?'水平':'垂直'} options={['水平','垂直']} onChange={component=>onChange({...v,component:component==='水平'?'x':'y'})}/><NumberField label="满幅移动速度" value={v.speed} min={1} max={100000} unit="counts/s" onChange={speed=>onChange({...v,speed})}/></>}
 {motion&&whole&&<NumberField label="满幅移动速度" value={v.speed} min={1} max={100000} unit="counts/s" onChange={speed=>onChange({...v,speed})}/>}
 </section>;
}
