import {validate,type Draft} from './model';
import {repairLegacyConversions} from './legacyConversion';
export const RECOVERY_KEY='freeinput.workspace.recovery.v1';
export type Recovery={id:string;revision:string|null;draft:Draft;saved:string;autoSavePaused?:boolean};
// Preserve semantic validation errors so an unfinished edit can be repaired after restart.
// Structurally unreadable data is kept separately before the next recovery checkpoint.
export function readRecovery(storage:Pick<Storage,'getItem'>&Partial<Pick<Storage,'setItem'>>):Recovery|null {
 let raw:string|null=null;
 try {
 raw=storage.getItem(RECOVERY_KEY);if(!raw)return null;const x=JSON.parse(raw);
 if(!x||typeof x.id!=='string'||typeof x.saved!=='string'||(x.revision!==null&&typeof x.revision!=='string'))throw Error('Invalid recovery metadata');
 const d=x.draft;if(!d||typeof d.name!=='string'||typeof d.device!=='string'||!d.buttons||!d.routes||!d.gyro?.simple||!d.gyro?.quaternion||!d.aim?.simple||!d.aim?.quaternion||!d.exclusive)throw Error('Invalid recovery structure');
 repairLegacyConversions(d);
 validate(d); // Throws only for unreadable structure; ordinary validation errors remain editable.
 return x;
 }catch{if(raw)try{storage.setItem?.(RECOVERY_KEY+'.unreadable',raw)}catch{}return null}
}
export function writeRecovery(storage:Pick<Storage,'setItem'>,value:Recovery){storage.setItem(RECOVERY_KEY,JSON.stringify(value));if(typeof window!=='undefined')window.dispatchEvent(new Event('freeinput:preferences-changed'))}
