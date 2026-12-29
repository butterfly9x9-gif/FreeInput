import {Check,LoaderCircle,Play} from 'lucide-react';
import {Button} from '@/components/ui/button';
import './session-status.css';
export function SessionStartButton({state,outputName,launching=false,disabled=false,onClick}:{state:string;outputName?:string;launching?:boolean;disabled?:boolean;onClick:()=>void}){
 const running=state==='running';
 const starting=launching||!!outputName&&['starting','waiting'].includes(state);
 return <Button className={running?'session-start is-running':'session-start'} disabled={disabled||running||starting} aria-busy={starting} onClick={onClick} title={running?'配置保存后生效，更换输入或输出设备时会先询问。':undefined}>
  {running?<Check data-icon="inline-start"/>:starting?<LoaderCircle className="session-spinner" data-icon="inline-start"/>:<Play data-icon="inline-start"/>}
  {running?'会话运行中':starting?'正在启动会话…':'应用并启动'}
 </Button>;
}
