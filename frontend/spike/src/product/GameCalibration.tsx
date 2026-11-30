import {Button} from '@/components/ui/button';
import type {Workspace} from './state';
export function CalibrationLauncher(){return <section className="game-calibration-panel"><h3>游戏角度校准 <small>实验·未完成</small></h3><p className="hint">暂不开放，不随初版发布。</p><Button variant="outline" disabled>实验·未完成</Button></section>}
export function GameCalibration({ws}:{ws:Workspace}){
 const m=ws.draft.gyro.module,a=ws.draft.aim[m];
 return <section className="game-calibration-panel"><h3>游戏角度校准 <small>实验·未完成</small></h3><Button variant="outline" disabled>校准与导入暂不可用</Button><p className="hint">此功能暂停开放，不随初版发布。</p>{a.useGameCalibration&&<><p role="status">当前配置保留了此前导入的实验模型。</p><Button variant="outline" onClick={()=>ws.edit(d=>{d.aim[m].useGameCalibration=false})}>停用已有实验模型</Button></>}</section>;
}
