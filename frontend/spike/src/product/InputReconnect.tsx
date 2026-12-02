import {createContext,useContext} from 'react';
export const InputReconnectContext=createContext<{retry:()=>void;disabled:boolean}|null>(null);
export function InputReconnect(){const action=useContext(InputReconnectContext);return action?<button disabled={action.disabled} onClick={action.retry}>重新连接输入</button>:null;}
