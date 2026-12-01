import {useState} from 'react';
import {Section} from './controls';
export const AUTO_SAVE_KEY='freeinput.settings.auto-save.v1';
export function readAutoSave(storage:Pick<Storage,'getItem'>):boolean {try{return storage.getItem(AUTO_SAVE_KEY)!=='false'}catch{return true}}
export function useAutoSaveSetting(onError:(message:string)=>void){
 const [autoSave,update]=useState(()=>{try{return readAutoSave(localStorage)}catch{return true}});
 function setAutoSave(value:boolean){update(value);try{localStorage.setItem(AUTO_SAVE_KEY,String(value));window.dispatchEvent(new Event('freeinput:preferences-changed'))}catch{onError('设置保存失败：本次会话仍使用所选设置。')}}
 return {autoSave,setAutoSave};
}
export function AutoSaveSettings({ws}:{ws:{autoSave:boolean;setAutoSave:(value:boolean)=>void}}){return <Section eyebrow="PREFERENCES" title="保存设置"><label><input type="checkbox" checked={ws.autoSave} onChange={e=>ws.setAutoSave(e.target.checked)}/> 自动保存并编译配置</label><p className="hint">停止编辑片刻后自动保存。未通过校验的草稿会保留供继续修改；运行中修改配置后，请停止会话再重新启动。</p></Section>}
