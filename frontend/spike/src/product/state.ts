import {useAutoSaveSetting} from './settings';
import type {AutoSaveState} from './autosave';
import type {Session} from './realWorkspace';
import {realBackend,useRealWorkspace} from './realWorkspace';
import {usePrototypeWorkspace} from '../testing/prototypeWorkspace';
export type {ProfileEntry} from '../testing/prototypeWorkspace';
function useDemoWorkspace(){const ws=usePrototypeWorkspace();const settings=useAutoSaveSetting(ws.setNotice);return {...ws,...settings,autoSaveState:'off' as AutoSaveState,session:{state:'demo',log:[]} as Session,recalibrate:async()=>{ws.setNotice('演示模式无法校准实体手柄。')}}}
export function useWorkspace(){return realBackend?useRealWorkspace():useDemoWorkspace()}
export type Workspace = ReturnType<typeof useWorkspace>;

export {resolveDevice} from '../testing/prototypeWorkspace';
